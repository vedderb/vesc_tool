/*
    Copyright 2026 Lukas Hrazky

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

#include "qmlbundle.h"
#include "vbytearray.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>
#include <QUrl>
#include <algorithm>
#include <tuple>

#include <QtQml/private/qqmldirparser_p.h>
#include <QtQml/private/qqmljsast_p.h>
#include <QtQml/private/qqmljsastvisitor_p.h>
#include <QtQml/private/qqmljsengine_p.h>
#include <QtQml/private/qqmljslexer_p.h>
#include <QtQml/private/qqmljsparser_p.h>
#include <QtQml/private/qv4compileddata_p.h>

const QString QmlBundle::mainFile = "main.qml";

namespace {

const quint8 versionMajor = 1;
const quint8 versionMinor = 0;
const QByteArray magic = "VQML";
const int magicOffset = 2;
const int headerSize = magicOffset + 4;
const int entryHeaderSize = 6;

// qUncompress() allocates the size a bundle declares up front, so this limits
// what a corrupt one can make it allocate. It doesn't limit the actual size.
const quint32 maxTableSize = 16 * 1024 * 1024;

// In UTF-8 bytes. Keeps every path component within the 255 limit of the
// common file systems and the whole path well within the total path limits.
const int maxPathSize = 255;

// Lists the files in dirPath and its subdirectories, relative to root, without
// hidden ones. Symbolic links are followed, so a file is listed under every
// path it is reachable by. A link to a directory being listed is a loop. Loops,
// unreadable directories and anything but files and directories, such as broken
// links, are an error.
bool listFiles(const QDir &root, const QString &dirPath, QStringList &paths,
               QString &error, QStringList listing = QStringList())
{
    auto canonicalPath = QFileInfo(dirPath).canonicalFilePath();
    if (listing.contains(canonicalPath)) {
        error = QString("Symbolic link loop: %1").arg(root.relativeFilePath(dirPath));
        return false;
    }

    listing.append(canonicalPath);

    if (!QFileInfo(dirPath).isReadable()) {
        error = QString("Could not read directory %1").arg(dirPath);
        return false;
    }

    // Without System, broken links would be left out
    auto entries = QDir(dirPath).entryInfoList(QDir::Files | QDir::Dirs | QDir::System |
                                               QDir::NoDotAndDotDot);
    for (const auto &entry: entries) {
        if (entry.fileName().startsWith('.')) {
            continue;
        }

        if (entry.isFile()) {
            paths.append(root.relativeFilePath(entry.filePath()));
        } else if (!entry.isDir()) {
            error = QString("Not a file, or a broken symbolic link: %1")
                    .arg(root.relativeFilePath(entry.filePath()));
            return false;
        } else if (!listFiles(root, entry.filePath(), paths, error, listing)) {
            return false;
        }
    }

    return true;
}

// Bundles are extracted to the file system, so this has to make sure that
// a bundle cannot write outside of its directory, and that its files can be
// created on all platforms.
bool isValidPath(const QString &path)
{
    if (path.isEmpty() || path.toUtf8().size() > maxPathSize) {
        return false;
    }

    for (const auto &c: path) {
        // HFS+ ignores invisible formatting characters when comparing names
        if (c.unicode() < 0x20 || QStringLiteral("\\:*?\"<>|").contains(c) ||
                c.category() == QChar::Other_Format) {
            return false;
        }
    }

    // Windows strips trailing dots and spaces, so two names could end up as
    // the same file, and reserves device names, also with an extension
    static const QRegularExpression windowsDevice("^(con|prn|aux|nul|(com|lpt)[0-9\u00b9\u00b2\u00b3])(\\..*)?$",
                                                  QRegularExpression::CaseInsensitiveOption);

    for (const auto &part: path.split('/')) {
        if (part.isEmpty() || part.startsWith('.') || part.endsWith('.') || part.endsWith(' ') ||
                windowsDevice.match(part).hasMatch()) {
            return false;
        }
    }

    return true;
}

// Equal for names that are the same file on some file system. Windows
// upper-cases names to compare them, others fold their case, which differs for
// some letters: on Windows, qmldır with a dotless i is the same file as qmldir.
// APFS also ignores whether accented letters are composed.
QString nameKey(const QString &name)
{
    return name.normalized(QString::NormalizationForm_C).toUpper().toCaseFolded();
}

// Finds paths that would end up as the same file or directory when the bundle
// is extracted, see nameKey(), and files that are also a directory. Returns the
// first such pair found, or an empty string.
QString findNameConflict(const QStringList &paths)
{
    QHash<QString, QString> seen;

    for (const auto &path: paths) {
        auto parts = path.split('/');
        for (int i = 1; i <= parts.size(); i++) {
            auto prefix = parts.mid(0, i).join('/');
            auto key = nameKey(prefix);
            if (i < parts.size()) {
                prefix += '/';
            }
            auto it = seen.constFind(key);

            if (it == seen.constEnd()) {
                seen.insert(key, prefix);
            } else if (it.value() != prefix) {
                return QString("%1 and %2").arg(it.value(), prefix);
            }
        }
    }

    return QString();
}

// Resolves a URL or path, written in a file in dir, to a path in the bundle.
// Returns an empty string for those that never refer to one.
QString resolvePath(const QString &dir, const QString &url)
{
    static const QRegularExpression scheme("^[a-z][a-z0-9+.-]*:", QRegularExpression::CaseInsensitiveOption);

    // Encoded dots and slashes, which the QML engine decodes before or after
    // resolving the path, depending on the kind of import
    static const QRegularExpression encoded("%2[ef]", QRegularExpression::CaseInsensitiveOption);

    // A # starts the fragment, in a file name it has to be encoded
    if (url.isEmpty() || scheme.match(url).hasMatch() || encoded.match(url).hasMatch() || url.startsWith('/') ||
            url.contains('#')) {
        return QString();
    }

    return QDir::cleanPath(dir + "/" + QUrl::fromPercentEncoding(url.toUtf8()));
}

// Whether any of the files are in dir or its subdirectories
bool hasDirectory(const QStringList &paths, const QString &dir)
{
    return dir == "." || std::any_of(paths.begin(), paths.end(), [&](const QString &path) {
        return path.startsWith(dir + "/");
    });
}

struct Import
{
    QString url;
    int line;
    bool isDirectory;
};

// Collects the URLs a file imports
struct ImportCollector: QQmlJS::Directives, QQmlJS::AST::Visitor
{
    QList<Import> imports;

    // QML, which imports anything but scripts as a directory
    bool visit(QQmlJS::AST::UiImport *import) override
    {
        // Modules are imported by URI, not by file name
        if (!import->importUri) {
            bool isScript = import->fileName.endsWith(u".js") || import->fileName.endsWith(u".mjs");
            imports.append({import->fileName.toString(), int(import->fileNameToken.startLine), !isScript});
        }
        return false;
    }

    // .import in scripts
    void importFile(const QString &file, const QString &, int line, int) override
    {
        imports.append({file, line, false});
    }

    // import "url", and from "url" of import and export, in ECMAScript modules
    bool visit(QQmlJS::AST::ImportDeclaration *import) override
    {
        // Otherwise the URL is in the from clause
        if (!import->fromClause) {
            imports.append({import->moduleSpecifier.toString(), int(import->moduleSpecifierToken.startLine), false});
        }
        return true;
    }

    bool visit(QQmlJS::AST::FromClause *from) override
    {
        imports.append({from->moduleSpecifier.toString(), int(from->moduleSpecifierToken.startLine), false});
        return false;
    }

    void throwRecursionDepthError() override {}
};

enum class CodeType {
    Qml,
    Script,
    Module
};

bool parse(const QByteArray &data, CodeType type, ImportCollector &collector,
           QQmlJS::DiagnosticMessage &error)
{
    QQmlJS::Engine engine;
    engine.setDirectives(&collector);
    QQmlJS::Lexer lexer(&engine);
    lexer.setCode(QString::fromUtf8(data), 1, type == CodeType::Qml);
    QQmlJS::Parser parser(&engine);

    bool ok = type == CodeType::Qml ? parser.parse() :
              type == CodeType::Script ? parser.parseScript() : parser.parseModule();
    if (!ok) {
        error = parser.diagnosticMessage();
        return false;
    }

    QQmlJS::AST::Node::accept(parser.rootNode(), &collector);
    return true;
}

QString parseErrorText(const QDir &root, const QString &path, const QQmlJS::DiagnosticMessage &e)
{
    return QString("%1:%2: %3").arg(root.filePath(path)).arg(e.loc.startLine).arg(e.message);
}

// The QML engine loads a .js file as a module when a module imports it,
// otherwise as a script. Checks that the file parses as what it is used as, and
// that it isn't used as both, which crashes the engine (Qt 6.12, with the disk
// cache). usedAs holds the uses found so far.
bool checkUsedAs(const QDir &root, const QString &path, CodeType type,
                 QHash<QString, CodeType> &usedAs, QString &error)
{
    if (!path.endsWith(".js")) {
        return true;
    }

    if (usedAs.value(path, type) != type) {
        error = QString("%1 is imported both as a script and as a module").arg(root.filePath(path));
        return false;
    }
    usedAs.insert(path, type);

    QFile f(root.filePath(path));
    if (!f.open(QIODevice::ReadOnly)) {
        error = QString("Could not open %1 for reading").arg(f.fileName());
        return false;
    }

    ImportCollector collector;
    QQmlJS::DiagnosticMessage e;
    if (!parse(f.readAll(), type, collector, e)) {
        error = parseErrorText(root, path, e);
        return false;
    }

    return true;
}

// A bundle can only import modules and its own files. VESC Tool's files (qrc:)
// are not an interface, its widgets are in the Vedder.vesc.widgets module, and
// other files are not on the devices the UI runs on.
bool checkImports(const QDir &root, const QStringList &paths, const QString &path,
                  const QByteArray &data, QHash<QString, CodeType> &usedAs, QString &error)
{
    // A .js file can be either, see checkUsedAs()
    QList<CodeType> types = {CodeType::Script, CodeType::Module};
    if (path.endsWith(".qml")) {
        types = {CodeType::Qml};
    } else if (path.endsWith(".mjs")) {
        types = {CodeType::Module};
    }

    QQmlJS::DiagnosticMessage parseError;

    for (auto type: types) {
        ImportCollector collector;
        QQmlJS::DiagnosticMessage e;

        if (!parse(data, type, collector, e)) {
            // The parse that got further is the one that fits the file. Errors
            // in .import and .pragma lines have no offset to compare.
            if (std::tie(e.loc.startLine, e.loc.startColumn) >
                    std::tie(parseError.loc.startLine, parseError.loc.startColumn)) {
                parseError = e;
            }
            continue;
        }

        for (const auto &import: collector.imports) {
            auto target = resolvePath(QFileInfo(path).path(), import.url);
            if (!(import.isDirectory ? hasDirectory(paths, target) : paths.contains(target))) {
                error = QString("%1:%2: Unsupported import \"%3\", which is neither a module nor a %4 in the bundle")
                        .arg(root.filePath(path)).arg(import.line)
                        .arg(import.url, import.isDirectory ? "directory" : "file");
                return false;
            }

            if (!checkUsedAs(root, target, type == CodeType::Module ? type : CodeType::Script,
                             usedAs, error)) {
                return false;
            }
        }

        return true;
    }

    error = parseErrorText(root, path, parseError);
    return false;
}

// The QML engine runs <name>c as the compiled form of any <name> it loads, even
// when there is no <name>, but only with this magic. Like native plugins, it is
// refused when unpacking too.
bool checkNotCompiled(const QString &file, const QByteArray &data, QString &error)
{
    if (data.startsWith(QV4::CompiledData::magic_str)) {
        error = QString("%1: QML bundles cannot contain compiled QML or JS").arg(file);
        return false;
    }

    return true;
}

// Case-insensitive file systems open QMLDIR as qmldir too
bool isQmldir(const QString &path)
{
    return nameKey(QFileInfo(path).fileName()) == "qmldir";
}

// A plugin declared in a qmldir is a native library, which the QML engine
// loads for imports of the directory. As bundles come from devices, this is
// checked when unpacking them, not only when packing.
bool readQmldir(const QString &file, const QByteArray &data, QQmlDirParser &qmldir, QString &error)
{
    qmldir.parse(QString::fromUtf8(data));

    if (qmldir.hasError()) {
        auto e = qmldir.errors(QString()).first();
        error = QString("%1:%2: %3").arg(file).arg(e.loc.startLine).arg(e.message);
        return false;
    }

    if (!qmldir.plugins().isEmpty()) {
        error = QString("%1: QML bundles cannot load native plugins").arg(file);
        return false;
    }

    return true;
}

// The files a qmldir refers to have to be in the bundle too, and prefer would
// load them from elsewhere
bool checkQmldirFiles(const QDir &root, const QStringList &paths, const QString &path,
                      const QQmlDirParser &qmldir, QHash<QString, CodeType> &usedAs, QString &error)
{
    if (!qmldir.preferredPath().isEmpty()) {
        error = QString("%1: prefer is not supported in a bundle").arg(root.filePath(path));
        return false;
    }

    QStringList files;
    for (const auto &component: qmldir.components()) {
        files.append(component.fileName);
    }
    for (const auto &script: qmldir.scripts()) {
        files.append(script.fileName);
    }

    for (const auto &file: files) {
        if (!paths.contains(resolvePath(QFileInfo(path).path(), file))) {
            error = QString("%1: Unsupported file %2, which is not in the bundle")
                    .arg(root.filePath(path), file);
            return false;
        }
    }

    for (const auto &script: qmldir.scripts()) {
        if (!checkUsedAs(root, resolvePath(QFileInfo(path).path(), script.fileName),
                         CodeType::Script, usedAs, error)) {
            return false;
        }
    }

    return true;
}

}

/**
 * @brief QmlBundle::isBundle
 * Checks whether QMLUI data, as stored in a package or on the VESC, is a
 * bundle. Otherwise it is the compressed QML of a single-file UI.
 */
bool QmlBundle::isBundle(const QByteArray &data)
{
    return data.size() >= headerSize && data.mid(magicOffset, magic.size()) == magic;
}

/**
 * @brief QmlBundle::pack
 * Packs all files in a directory and its subdirectories into a bundle. Hidden
 * files and directories are skipped, symbolic links are followed. Imports of
 * anything but modules and files in the bundle are an error, so are files that
 * don't parse, .js files imported both as a script and as a module, compiled
 * QML and JS, and qmldir files that refer to other files or declare native
 * plugins.
 *
 * @param dirPath
 * The directory to pack. It has to contain main.qml, which is the UI that
 * gets loaded.
 *
 * @param error
 * Set to the reason of the failure, if any.
 *
 * @return
 * The bundle, or an empty array on failure.
 */
QByteArray QmlBundle::pack(const QString &dirPath, QString *error)
{
    auto fail = [error](const QString &msg) {
        if (error) {
            *error = msg;
        }
        return QByteArray();
    };

    QDir dir(dirPath);

    QStringList paths;
    QString listError;
    if (!listFiles(dir, dir.absolutePath(), paths, listError)) {
        return fail(listError);
    }

    for (const auto &path: paths) {
        if (!isValidPath(path)) {
            return fail(QString("Unsupported file name: %1").arg(path));
        }
    }

    // Not checked with QFileInfo, which finds Main.qml on case-insensitive
    // file systems
    if (!paths.contains(mainFile)) {
        return fail(QString("%1 not found in %2").arg(mainFile, dirPath));
    }

    // Keeps the output identical for identical input
    paths.sort();

    auto conflict = findNameConflict(paths);
    if (!conflict.isEmpty()) {
        return fail(QString("File names that are the same on some systems are not supported: %1")
                    .arg(conflict));
    }

    VByteArray table;
    QHash<QString, CodeType> usedAs;

    for (const auto &path: paths) {
        QFile f(dir.filePath(path));
        if (!f.open(QIODevice::ReadOnly)) {
            return fail(QString("Could not open %1 for reading").arg(f.fileName()));
        }

        auto data = f.readAll();
        f.close();

        QString checkError;
        if (!checkNotCompiled(dir.filePath(path), data, checkError)) {
            return fail(checkError);
        }

        if ((path.endsWith(".qml") || path.endsWith(".js") || path.endsWith(".mjs")) &&
                !checkImports(dir, paths, path, data, usedAs, checkError)) {
            return fail(checkError);
        }

        if (path.endsWith(".qml") && data.contains("ApplicationWindow.overlay")) {
            qWarning().noquote() << dir.filePath(path) + ": ApplicationWindow.overlay is deprecated, "
                                    "use Overlay.overlay instead";
        }

        QQmlDirParser qmldir;
        if (isQmldir(path) && (!readQmldir(dir.filePath(path), data, qmldir, checkError) ||
                               !checkQmldirFiles(dir, paths, path, qmldir, usedAs, checkError))) {
            return fail(checkError);
        }

        auto pathUtf8 = path.toUtf8();
        if (quint64(table.size()) + entryHeaderSize + pathUtf8.size() + data.size() > maxTableSize) {
            return fail(QString("The files are too large, at most %1 bytes are supported")
                        .arg(maxTableSize));
        }

        table.vbAppendUint16(pathUtf8.size());
        table.vbAppendUint32(data.size());
        table.append(pathUtf8);
        table.append(data);

        qDebug().noquote() << QString("QML bundle: %1 (%2 bytes)").arg(path).arg(data.size());
    }

    VByteArray res;
    res.vbAppendUint8(versionMajor);
    res.vbAppendUint8(versionMinor);
    res.append(magic);
    res.append(qCompress(table, 9));

    return res;
}

/**
 * @brief QmlBundle::unpack
 * Unpacks the files from a bundle. Bundles with compiled QML or JS, or whose
 * qmldir files declare native plugins, are refused, the QML engine would load
 * them.
 *
 * @param data
 * The bundle.
 *
 * @param files
 * Filled with the paths and contents of the files.
 *
 * @param error
 * Set to the reason of the failure, if any.
 *
 * @return
 * True on success.
 */
bool QmlBundle::unpack(const QByteArray &data, FileList &files, QString *error)
{
    auto fail = [error](const QString &msg) {
        if (error) {
            *error = msg;
        }
        return false;
    };

    files.clear();

    if (!isBundle(data)) {
        return fail("Not a QML bundle");
    }

    auto major = quint8(data.at(0));
    auto minor = quint8(data.at(1));
    if (major != versionMajor) {
        return fail(QString("UI format version %1.%2 is not supported, please update VESC Tool")
                    .arg(major).arg(minor));
    }

    auto compressed = data.mid(headerSize);
    if (compressed.size() < 4) {
        return fail("Truncated QML bundle");
    }

    auto tableSize = qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(compressed.constData()));
    if (tableSize > maxTableSize) {
        return fail("QML bundle too large");
    }

    auto table = qUncompress(compressed);
    if (quint32(table.size()) != tableSize) {
        return fail("Corrupt QML bundle");
    }

    QSet<QString> paths;
    qsizetype pos = 0;

    while (pos < table.size()) {
        if (table.size() - pos < entryHeaderSize) {
            return fail("Truncated QML bundle");
        }

        auto header = reinterpret_cast<const uchar*>(table.constData()) + pos;
        auto pathLen = qFromBigEndian<quint16>(header);
        auto dataLen = qFromBigEndian<quint32>(header + 2);
        pos += entryHeaderSize;

        if (quint64(table.size() - pos) < quint64(pathLen) + dataLen) {
            return fail("Truncated QML bundle");
        }

        auto pathUtf8 = table.mid(pos, pathLen);
        auto path = QString::fromUtf8(pathUtf8);
        if (path.toUtf8() != pathUtf8 || !isValidPath(path)) {
            return fail(QString("Invalid path in QML bundle: %1").arg(path));
        }

        if (paths.contains(path)) {
            return fail(QString("Duplicate path in QML bundle: %1").arg(path));
        }

        auto fileData = table.mid(pos + pathLen, dataLen);
        QQmlDirParser qmldir;
        QString checkError;
        if (!checkNotCompiled(path, fileData, checkError) ||
                (isQmldir(path) && !readQmldir(path, fileData, qmldir, checkError))) {
            return fail(checkError);
        }

        paths.insert(path);
        files.append(qMakePair(path, fileData));
        pos += pathLen + dataLen;
    }

    if (!paths.contains(mainFile)) {
        return fail(QString("%1 missing in QML bundle").arg(mainFile));
    }

    auto conflict = findNameConflict(paths.values());
    if (!conflict.isEmpty()) {
        return fail(QString("Conflicting paths in QML bundle: %1").arg(conflict));
    }

    return true;
}
