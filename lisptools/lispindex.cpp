/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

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

#include "lispindex.h"
#include "codeloader.h"
#include "utility.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLanguage>
#include <QLispCompleter>
#include <QMultiHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTextDocumentFragment>
#include <QVector>
#include <algorithm>
#include <cmath>

static void initQCodeEditorResources()
{
    Q_INIT_RESOURCE(qcodeeditor_resources);
}

LispIndex &LispIndex::instance()
{
    static LispIndex index;
    index.update();
    return index;
}

int LispIndex::compareVersions(const QString &a, const QString &b)
{
    auto pa = QString(a).remove('+').split('.');
    auto pb = QString(b).remove('+').split('.');
    for (int i = 0; i < 2; i++) {
        int va = pa.value(i, "0").toInt();
        int vb = pb.value(i, "0").toInt();
        if (va != vb) {
            return va < vb ? -1 : 1;
        }
    }
    return 0;
}

// Lowercase words without the common ones, with a light stemming so that plotting finds plot and filters filter
QStringList LispIndex::words(const QString &text)
{
    static const QSet<QString> stop = {
        "of", "to", "in", "is", "on", "or", "an", "be", "by", "it", "as", "at", "if", "no", "so", "do", "we", "up",
        "my", "me", "the", "and", "for", "with", "that", "this", "are", "from", "you", "your", "not", "but", "have",
        "has", "will", "when", "what", "how", "which", "use", "used", "using", "into", "does", "its", "than", "then",
        "also", "more", "only", "all", "any", "one", "should", "would", "could", "there", "these", "those",
        "some", "such", "other", "make", "like", "want", "need", "write", "code", "lisp", "lispbm", "example",
        "every", "here", "about", "after", "before", "while", "just", "them", "they", "it's",
        "function", "functions", "value", "values", "get", "set"
    };
    static const QRegularExpression rx("[a-z0-9]+");

    QStringList res;
    auto it = rx.globalMatch(text.toLower());
    while (it.hasNext()) {
        QString w = it.next().captured();
        if (w.size() < 2 || stop.contains(w)) {
            continue;
        }

        if (w.size() > 5 && w.endsWith("ing")) {
            w.chop(3);
            if (w.size() > 3 && w.at(w.size() - 1) == w.at(w.size() - 2)) {
                w.chop(1);
            }
        } else if (w.size() > 4 && w.endsWith("ed")) {
            w.chop(2);
        } else if (w.size() > 3 && w.endsWith('s') && !w.endsWith("ss")) {
            w.chop(1);
        }

        res.append(w);
    }
    return res;
}

// The symbols of code without its comments and strings, each once and in order
QStringList LispIndex::symbols(const QString &code)
{
    static const QRegularExpression comments("\"(\\\\.|[^\"\\\\])*\"|;[^\n]*");
    static const QRegularExpression symbol("[^\\s()\\[\\]{}\"'`,;]+");
    static const QRegularExpression number("^[-+]?\\.?[0-9]");

    QString stripped = QString(code).replace(comments, " ");
    QStringList res;
    QSet<QString> seen;
    auto it = symbol.globalMatch(stripped);
    while (it.hasNext()) {
        QString s = it.next().captured().toLower();
        if (!seen.contains(s) && !number.match(s).hasMatch()) {
            seen.insert(s);
            res.append(s);
        }
    }
    return res;
}

// Markdown of the docs with less to read: the platform table as a line, no HTML, links, images or rulers
static const QRegularExpression &htmlTags()
{
    // Not from a < to a > of code, as in (if (< a 0) 'neg (> a 10))
    static const QRegularExpression tags("</?[a-zA-Z][^<>\\n]*>");
    return tags;
}

static QString condense(QString md)
{
    static const QRegularExpression images("!\\[[^\\]]*\\]\\([^)]*\\)");
    static const QRegularExpression links("\\[([^\\]]+)\\]\\([^)]*\\)");
    static const QRegularExpression exampleWords("(?m)^\\s*(Example|Result)\\s*(Result)?\\s*$");
    static const QRegularExpression rulers("(?m)^\\s*-{3,}\\s*$");
    static const QRegularExpression spaceLines("(?m)^[ \\t]+$");
    static const QRegularExpression blank("\\n{3,}");

    md.replace(htmlTags(), "");
    md.replace(images, "");
    md.replace(links, "\\1");
    md.replace(exampleWords, "");
    md.replace(rulers, "");
    md.replace(spaceLines, "");
    md.replace(blank, "\n\n");
    md.replace("&gt;", ">").replace("&lt;", "<").replace("&amp;", "&");
    return md.trimmed();
}

void LispIndex::update()
{
    QStringList docPaths = CodeLoader::lispDocPaths();
    QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString key;
    for (const auto &path: docPaths + QStringList({appData + "/vesc_pkg_all.rcc", "faq:data.json"})) {
        key += path + QFileInfo(path).lastModified().toString(Qt::ISODateWithMs) + "\n";
    }
    // The archive can be replaced on disk before VESC Tool loads the new one
    key += QString::number(CodeLoader::packageArchiveLoads());

    if (key == mKey) {
        return;
    }

    mKey = key;
    mChunks.clear();
    mFunctions.clear();
    mOtherEntries.clear();
    mKeywords.clear();
    mDocFreq.clear();
    mHardwareKeywords.clear();
    // Pins that the firmware has for some controllers, and the documentation does not
    mPins = {"pin-hw-1", "pin-hw-2"};

    initQCodeEditorResources();
    QFile fl(":/languages/lisp.xml");
    if (fl.open(QIODevice::ReadOnly)) {
        QLanguage language(&fl);
        if (language.isLoaded()) {
            for (const auto &key: language.keys()) {
                for (const auto &name: language.names(key)) {
                    mKeywords.insert(name.toLower());
                }
            }
        }
    }

    mHasDocs = QFileInfo::exists(docPaths.first());
    readDocs(docPaths);
    readKnowledgeBase();
    readExamples();
    readLibraries();

    qint64 total = 0;
    for (int i = 0; i < mChunks.size(); i++) {
        total += mChunks.at(i).length;
        for (auto it = mChunks.at(i).terms.constBegin(); it != mChunks.at(i).terms.constEnd(); ++it) {
            mDocFreq[it.key()]++;
        }
        if (mChunks.at(i).kind == Function) {
            const QString name = mChunks.at(i).name.toLower();
            if (mFunctions.contains(name)) {
                mOtherEntries.insert(name, i);
            } else {
                mFunctions.insert(name, i);
            }
        }
    }
    mAvgLength = mChunks.isEmpty() ? 1.0 : double(total) / mChunks.size();

    static const QRegularExpression symbolRx("'\\(?([a-z][a-z0-9-]*)");
    mSymbols.clear();
    for (const auto &c: std::as_const(mChunks)) {
        auto it = symbolRx.globalMatch(c.text);
        while (it.hasNext()) {
            mSymbols.insert(it.next().captured(1));
        }
    }

    // Examples run where all the functions that they use are
    for (auto &c: mChunks) {
        if (c.kind != Example) {
            continue;
        }
        bool esc = true;
        bool express = true;
        for (const auto &name: symbols(c.text)) {
            auto f = function(name);
            if (!f) {
                continue;
            }
            if (!f->platforms.isEmpty()) {
                esc = esc && f->platforms.contains("ESC");
                express = express && f->platforms.contains("Express");
            }
            if (!f->firmware.isEmpty() && (c.firmware.isEmpty() || compareVersions(f->firmware, c.firmware) > 0)) {
                c.firmware = f->firmware;
            }
            // And on the controller that has them, when the others do not
            if (!f->hardware.isEmpty()) {
                c.hardware = f->hardware;
            }
        }
        if (esc != express) {
            c.platforms = esc ? "ESC" : "Express";
        }
    }
}

const LispIndex::Chunk *LispIndex::section(const QString &name, const QString &platform) const
{
    for (const auto &c: mChunks) {
        if (c.kind == Section && c.name == name && isAvailable(c, platform, QString())) {
            return &c;
        }
    }
    return nullptr;
}

bool LispIndex::isAvailable(const Chunk &chunk, const QString &platform, const QString &firmware)
{
    // The documentation does not have the BMS as a platform
    if (!platform.isEmpty() && platform != "BMS" && !chunk.platforms.isEmpty() &&
            !chunk.platforms.contains(platform)) {
        return false;
    }
    return firmware.isEmpty() || chunk.firmware.isEmpty() || compareVersions(firmware, chunk.firmware) >= 0;
}

void LispIndex::add(Chunk c)
{
    auto addWords = [&c](const QString &text, int weight) {
        for (const auto &w: words(text)) {
            c.terms[w] += weight;
            c.length += weight;
        }
    };

    if (c.kind == Function) {
        // Function names are also searched as a whole, as in set-handbrake
        c.terms[c.name.toLower()] += 3;
        addWords(QString(c.name).replace('-', ' '), 3);
    } else if (c.kind != Example) {
        addWords(c.name, 2);
    }
    if (c.kind == Function || c.kind == Section) {
        for (const auto &w: words(QString(c.name).replace('-', ' '))) {
            c.nameTerms.insert(w);
        }
    }
    addWords(c.text, 1);

    if (c.length > 0) {
        mChunks.append(c);
    }
}

void LispIndex::readDocs(const QStringList &paths)
{
    // A page about a controller also has the words that people search for what it has, such as lamp. Those that the
    // other pages use often, such as load, say nothing about the controller and are left out below.
    static const QRegularExpression hardwareRx("^---\\n(?:[^\\n]+\\n)*?hardware: *([^\\n]+)");
    static const QRegularExpression keywordsRx("^---\\n(?:[^\\n]+\\n)*?keywords: *([^\\n]+)");
    QHash<QString, QString> hardware;
    for (const auto &path: paths) {
        QFile f(path);
        if (path.startsWith("documentation:controllers/") && f.open(QIODevice::ReadOnly)) {
            const QString page = QString::fromUtf8(f.readAll());
            hardware[path] = hardwareRx.match(page).captured(1).trimmed();
            if (!hardware[path].isEmpty()) {
                for (const auto &k: keywordsRx.match(page).captured(1).split(',', Qt::SkipEmptyParts)) {
                    mHardwareKeywords[hardware[path]].append(k.trimmed().toLower());
                }
            }
        }
    }

    static const QRegularExpression platformRx("\\|\\s*Platforms\\s*\\|\\s*Firmware\\s*\\|\\s*\\n\\|[-|\\s]*\\|\\s*\\n"
                                               "\\|([^|\\n]*)\\|([^|\\n]*)\\|");
    static const QRegularExpression codeRx("```[A-Za-z]*\\n(.*?)```", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression headingRx("^(#{1,4})\\s+(.+?)\\s*$", QRegularExpression::MultilineOption);

    // A function that differs between the platforms, as uart-start, has an entry for each of them, and the list of
    // the entries only has the first. These are the others that have a table of platforms, by the page and the name.
    QMultiHash<QString, QString> otherEntries;
    for (const auto &path: paths) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }

        const QString page = QString::fromUtf8(f.readAll());
        QSet<QString> seen;
        auto heads = headingRx.globalMatch(page);
        auto head = heads.hasNext() ? heads.next() : QRegularExpressionMatch();
        while (head.hasMatch()) {
            const auto next = heads.hasNext() ? heads.next() : QRegularExpressionMatch();
            const QString entry = page.mid(head.capturedStart(), (next.hasMatch() ? next.capturedStart() : page.size()) -
                                           head.capturedStart()).section("\n---", 0, 0);
            if (seen.contains(head.captured(2)) && platformRx.match(entry).hasMatch()) {
                otherEntries.insert(path + "\n" + head.captured(2), entry);
            }
            seen.insert(head.captured(2));
            head = next;
        }
    }

    // The pages have a table of platforms for each function of the firmware. One without it is from a library.
    auto isLibrary = [&](const QString &path, const QString &entry) {
        return path.startsWith("documentation:controllers/") && !platformRx.match(entry).hasMatch();
    };

    auto addEntry = [&](const QString &name, const QString &path, QString doc) {
        Chunk c;
        c.kind = Function;
        c.name = name;
        c.source = QFileInfo(path).fileName();
        c.hardware = hardware.value(path);
        c.library = isLibrary(path, doc);

        doc.replace(QRegularExpression("^#{1,4}\\s+[^\\n]*"), "### " + name);
        // Arguments that can be left out, where the form does not show it
        doc.replace("\n(str-merge str1 str2 ...)", "\n(str-merge str1 ...)");
        doc.replace("\n(conf-dc-cal calUndriven)", "\n(conf-dc-cal optCalUndriven)");
        auto m = platformRx.match(doc);
        if (m.hasMatch()) {
            c.platforms = m.captured(1).trimmed();
            c.firmware = m.captured(2).trimmed();
            doc.replace(m.capturedStart(), m.capturedLength(),
                        "Platforms: " + c.platforms + ". Firmware: " + c.firmware + ".\n");

            // The signature of a function of VESC is the code block after the table, where it has one line
            auto code = codeRx.match(doc, m.capturedStart());
            if (code.hasMatch()) {
                QStringList forms;
                for (const auto &line: code.captured(1).split('\n')) {
                    if (line.trimmed().startsWith("(" + name + " ") || line.trimmed() == "(" + name + ")") {
                        forms.append(line.trimmed());
                    }
                }
                if (forms.size() == 1) {
                    c.signature = forms.first();
                }
            }
        }

        // The documents of VESC Express have no platform tables, as all of them are for it
        if (c.platforms.isEmpty() && c.source.startsWith("express_")) {
            c.platforms = "Express";
        }

        // The form in the display reference leaves out the text
        doc.replace("`(img-text image x1 y1 fg bg font)`", "`(img-text image x1 y1 fg bg font text)`");
        c.text = condense(doc);

        // What an entry leaves out and models then guess, such as 5 V for the whole range of an ADC pin
        static const QHash<QString, QString> notes = {
            {"get-adc", "The result is a float in V: 0.0 to 3.3 over the whole range of the pin."},
            {"canget-speed", "On VESC Express the result is the ERPM of the motor and not the speed, as it does not "
                             "have the motor and wheel settings of the motor controller."},
            {"canget-dist", "On VESC Express the result is the tachometer value and not meters, as it does not have "
                            "the motor and wheel settings of the motor controller."}};
        c.note = notes.value(name);
        add(c);
    };

    for (const auto &e: QLispCompleter::readDoc(paths)) {
        addEntry(e.name, e.path, e.doc);
        for (const auto &other: otherEntries.values(e.path + "\n" + e.name)) {
            addEntry(e.name, e.path, other);
        }
    }

    // The text of chapters before their first heading, such as the introduction to plotting with an example.
    // Headings that are a single lowercase symbol are the functions above.
    QString general;
    for (const auto &path: paths) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }

        QString text = QString::fromUtf8(f.readAll());
        if (hardware.value(path).isEmpty()) {
            general += text + "\n";
        }
        static const QRegularExpression pinRx("'(pin-(?!mode-)[a-z0-9-]+)");
        auto pins = pinRx.globalMatch(text);
        while (pins.hasNext()) {
            mPins.insert(pins.next().captured(1));
        }

        QList<QRegularExpressionMatch> heads;
        auto it = headingRx.globalMatch(text);
        while (it.hasNext()) {
            heads.append(it.next());
        }

        for (int i = 0; i < heads.size(); i++) {
            int start = heads[i].capturedEnd();
            int end = i + 1 < heads.size() ? heads[i + 1].capturedStart() : text.size();
            QString body = text.mid(start, end - start);

            QString name = heads[i].captured(2).remove('`').remove(htmlTags()).trimmed();
            if (!name.contains(' ') && name.toLower() == name) {
                // Entries that the completer leaves out, such as the operators, are still known names
                if (!name.isEmpty() && !name.contains('\\') && !isLibrary(path, body)) {
                    mKeywords.insert(name);
                }
                continue;
            }

            Chunk c;
            auto m = platformRx.match(body);
            if (m.hasMatch()) {
                c.platforms = m.captured(1).trimmed();
                c.firmware = m.captured(2).trimmed();
                body.replace(m.capturedStart(), m.capturedLength(), "");
            } else if (QFileInfo(path).fileName().startsWith("express_")) {
                c.platforms = "Express";
            }

            body = condense(body);
            if (body.size() < 200) {
                continue;
            }

            c.kind = Section;
            c.name = name;
            c.source = QFileInfo(path).fileName();
            c.hardware = hardware.value(path);
            c.text = body;
            add(c);
        }
    }

    for (auto it = mHardwareKeywords.begin(); it != mHardwareKeywords.end(); ++it) {
        QStringList own;
        for (const auto &k: it.value()) {
            auto uses = QRegularExpression("\\b" + QRegularExpression::escape(k) + "s?\\b",
                                           QRegularExpression::CaseInsensitiveOption).globalMatch(general);
            int num = 0;
            for (; uses.hasNext() && num < 10; num++) {
                uses.next();
            }
            if (num < 10) {
                own.append(k);
            }
        }
        it.value() = own;
    }
}

void LispIndex::readKnowledgeBase()
{
    // The glossary of the documentation
    static const QRegularExpression rxFront("^---\\ntitle: (.*?)\\n.*?---\\n", QRegularExpression::DotMatchesEverythingOption);
    for (const auto &name: QDir("glossary:").entryList({"*.md"}, QDir::Files, QDir::Name)) {
        const QString md = QString::fromUtf8(Utility::readAllFromFile("glossary:" + name)).remove('\r');
        const auto front = rxFront.match(md);
        Chunk c;
        c.kind = Glossary;
        c.name = front.captured(1);
        c.source = "Glossary";
        c.text = QTextDocumentFragment::fromHtml(Utility::md2html(md.mid(front.capturedLength()))).toPlainText().trimmed();
        if (!c.name.isEmpty() && !c.text.isEmpty()) {
            add(c);
        }
    }

    QFile f("faq:data.json");
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }

    auto rendered = [](const QJsonValue &v) {
        QString html = v.isObject() ? v.toObject().value("rendered").toString() : v.toString();
        return QTextDocumentFragment::fromHtml(html).toPlainText().trimmed();
    };

    for (const auto &v: QJsonDocument::fromJson(f.readAll()).object().value("vesc_faq").toArray()) {
        Chunk c;
        c.kind = Glossary;
        c.name = rendered(v.toObject().value("title"));
        c.source = "VESC Labs FAQ";
        c.text = rendered(v.toObject().value("content"));
        if (!c.name.isEmpty() && !c.text.isEmpty()) {
            add(c);
        }
    }
}

void LispIndex::readExamples()
{
    QFileInfoList files;
    QDirIterator it("documentation:examples/lispbm", QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        files.append(it.fileInfo());
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.fileName() < b.fileName();
    });
    for (const auto &fi: files) {
        // The 3D demos are long, and their math came up for requests about something else
        if (fi.fileName().contains("_3d_")) {
            continue;
        }
        QFile f(fi.absoluteFilePath());
        if (f.open(QIODevice::ReadOnly)) {
            addCode(QString::fromUtf8(f.readAll()), "example " + fi.fileName());
        }
    }

    CodeLoader loader;
    for (const auto &v: loader.reloadPackageArchive()) {
        auto pkg = v.value<VescPackage>();
        if (pkg.lispData.isEmpty()) {
            continue;
        }

        auto unpacked = loader.lispUnpackImports(pkg.lispData);
        addCode(unpacked.first, "package " + pkg.name);
        for (const auto &i: unpacked.second) {
            // Only the imports that are code, not images, fonts or native libraries
            QByteArray data = i.second;
            while (data.endsWith('\0')) {
                data.chop(1);
            }
            if (data.contains('\0') || !data.contains('(') || i.first.startsWith("lbmc")) {
                continue;
            }
            QString code = QString::fromUtf8(data);
            if (code.contains(QChar::ReplacementCharacter)) {
                continue;
            }
            addCode(code, "package " + pkg.name + " (" + i.first + ")");
        }
    }
}

// The README of each library, which says what it is for, how it is imported and what its functions take
void LispIndex::readLibraries()
{
    static const QRegularExpression headingRx("^#{1,4}\\s+(.+?)\\s*$", QRegularExpression::MultilineOption);
    static const QRegularExpression defunRx("\\(\\s*(?:defun|defunret|defmacro)\\s+([^\\s()]+)");
    // The import of the package and the line after it, which loads what was imported
    static const QRegularExpression importRx("\\(import\\s+\"pkg@[^\"\\n]*\"\\s+'([\\w-]+)\\)[ \\t]*\\n"
                                             "[ \\t]*\\([^\\n]*\\b\\1\\b[^\\n]*\\)");

    mLibraries.clear();
    CodeLoader loader;
    for (const auto &dir: QDir("://vesc_packages").entryInfoList({"lib_*"}, QDir::Dirs, QDir::Name)) {
        for (const auto &fi: QDir(dir.absoluteFilePath()).entryInfoList({"*.vescpkg"}, QDir::Files, QDir::Name)) {
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            auto pkg = loader.unpackVescPackage(f.readAll());
            const QString text = pkg.description_md;

            Library lib;
            lib.name = dir.fileName().mid(4);
            lib.import = importRx.match(text).captured();

            QList<QRegularExpressionMatch> heads;
            auto it = headingRx.globalMatch(text);
            while (it.hasNext()) {
                heads.append(it.next());
            }
            for (int i = 0; i < heads.size(); i++) {
                const int end = i + 1 < heads.size() ? heads[i + 1].capturedStart() : text.size();
                Chunk c;
                c.kind = Section;
                c.name = heads[i].captured(1).remove('`').trimmed();
                c.source = "package " + dir.fileName();
                c.text = condense(text.mid(heads[i].capturedEnd(), end - heads[i].capturedEnd()));
                // Headings that are a symbol are the functions that the library gives
                if (!c.name.contains(' ') && c.name.toLower() == c.name && c.name.contains('-')) {
                    lib.functions.append(c.name);
                }
                c.name = "Library " + lib.name + ": " + c.name;
                if (!c.text.isEmpty()) {
                    lib.parts.append(c);
                }
            }

            // And what its code defines with the name of the library in it, such as tca9535-init, as code that
            // has nothing to do with the library can have an event-handler too
            const QString code = loader.lispUnpackImports(pkg.lispData).first;
            auto defs = defunRx.globalMatch(code);
            while (defs.hasNext()) {
                const QString name = defs.next().captured(1).toLower();
                if (name.contains(QString(lib.name).replace('_', '-')) && !lib.functions.contains(name)) {
                    lib.functions.append(name);
                }
            }

            if (!lib.parts.isEmpty()) {
                mLibraries.append(lib);
            }
        }
    }
}

QVector<const LispIndex::Chunk*> LispIndex::libraryParts(const QString &request) const
{
    static const QRegularExpression libraryRx("\\b(lib|library|libraries|package|packages|driver|import)\\b",
                                              QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression digitRx("[0-9]");
    const QStringList named = symbols(request);
    const QStringList asked = words(request);

    QVector<const Chunk*> res;
    int libraries = 0;
    for (const auto &lib: mLibraries) {
        // A name with a number in it, such as ws2812, says which library it is. One such as files or midi is a
        // common word, so the request has to be about a library too.
        const QString name = QRegularExpression::escape(lib.name).replace("_", "[ _-]?");
        bool wanted = (lib.name.contains(digitRx) || libraryRx.match(request).hasMatch()) &&
                QRegularExpression("(?<![A-Za-z0-9])" + name + "(?![A-Za-z0-9])",
                                   QRegularExpression::CaseInsensitiveOption).match(request).hasMatch();
        for (const auto &f: lib.functions) {
            wanted = wanted || (named.contains(f) && !isKnown(f));
        }
        if (!wanted || libraries >= 2) {
            continue;
        }
        libraries++;

        // After the first part its init function, which every use of the library needs, and the two that have the
        // most of the request, or the next one when none has any
        QVector<QPair<int, const Chunk*>> scored;
        for (int i = 1; i < lib.parts.size(); i++) {
            const Chunk &c = lib.parts.at(i);
            int score = 0;
            for (const auto &w: asked) {
                score += c.name.contains(w, Qt::CaseInsensitive) || c.text.contains(w, Qt::CaseInsensitive);
            }
            for (const auto &n: named) {
                score += c.name.endsWith(": " + n) ? 3 : 0;
            }
            if (score > 0 || i == 1) {
                scored.append({score, &c});
            }
        }
        std::stable_sort(scored.begin(), scored.end(), [](const QPair<int, const Chunk*> &a,
                         const QPair<int, const Chunk*> &b) { return a.first > b.first; });
        res.append(&lib.parts.first());
        for (const auto &c: lib.parts) {
            if (c.name.endsWith("-init")) {
                res.append(&c);
                break;
            }
        }
        for (const auto &s: scored.mid(0, 2)) {
            if (!res.contains(s.second)) {
                res.append(s.second);
            }
        }
    }
    return res;
}

QString LispIndex::libraryImports(const QString &code) const
{
    QString res;
    const QStringList used = symbols(code);
    for (const auto &lib: mLibraries) {
        if (lib.import.isEmpty() || code.contains("vesc_packages/lib_" + lib.name + "/")) {
            continue;
        }
        for (const auto &f: lib.functions) {
            // Not a function with that name that the code has itself
            if (used.contains(f) && !isKnown(f) &&
                    !code.contains(QRegularExpression("\\(\\s*def\\w*\\s+" + QRegularExpression::escape(f) + "[\\s)]"))) {
                res += lib.import + "\n";
                break;
            }
        }
    }
    return res;
}

QString LispIndex::libraryInit(const QString &code, const QString &context) const
{
    auto calls = [](const QString &text, const QString &name) {
        return text.contains(QRegularExpression("\\(\\s*" + QRegularExpression::escape(name) + "[\\s)]"));
    };
    for (const auto &lib: mLibraries) {
        if (!code.contains("vesc_packages/lib_" + lib.name + "/")) {
            continue;
        }
        QString init;
        bool used = false;
        for (const auto &f: lib.functions) {
            if (f.endsWith("-init")) {
                init = f;
            } else {
                used = used || calls(code, f);
            }
        }
        if (used && !init.isEmpty() && !calls(code, init) && !calls(context, init)) {
            return init;
        }
    }
    return QString();
}

// Code in pieces of whole top-level forms with the comments right before them
void LispIndex::addCode(const QString &code, const QString &source)
{
    QStringList forms;
    QString cur;
    bool hasCode = false;
    bool inString = false;
    int depth = 0;

    for (const auto &line: code.split('\n')) {
        if (depth == 0 && !hasCode && !inString && line.trimmed().isEmpty()) {
            cur.clear();
            continue;
        }

        cur += line + "\n";
        for (int i = 0; i < line.size(); i++) {
            QChar ch = line.at(i);
            if (inString) {
                if (ch == '\\') {
                    i++;
                } else if (ch == '"') {
                    inString = false;
                }
                continue;
            }

            if (ch == ';') {
                break;
            } else if (ch == '"') {
                inString = true;
            } else if (ch == '\\' && i + 1 < line.size() && line.at(i + 1) == '#') {
                i += 2;
            } else if (ch == '(' || ch == '[' || ch == '{') {
                depth++;
            } else if (ch == ')' || ch == ']' || ch == '}') {
                depth = qMax(0, depth - 1);
            }

            if (!ch.isSpace()) {
                hasCode = true;
            }
        }

        if (depth == 0 && hasCode && !inString) {
            forms.append(cur);
            cur.clear();
            hasCode = false;
        }
    }

    static const QRegularExpression defRx("\\((?:defun|defunret|def|define|defmacro)\\s+([^\\s()]+)");
    auto flush = [&](const QString &text) {
        if (text.trimmed().size() < 40) {
            return;
        }
        Chunk c;
        c.kind = Example;
        auto m = defRx.match(text);
        c.name = m.hasMatch() ? m.captured(1) : QString("code");
        c.source = source;
        c.text = text.trimmed();
        add(c);
    };

    QString chunk;
    for (auto f: forms) {
        if (f.size() > 2400) {
            f = f.left(2000);
            f = f.left(f.lastIndexOf('\n')) + "\n    ; ... (rest left out)\n";
        }
        if (!chunk.isEmpty() && chunk.size() + f.size() > 1500) {
            flush(chunk);
            chunk.clear();
        }
        chunk += f;
    }
    flush(chunk);
}

const LispIndex::Chunk *LispIndex::function(const QString &name, const QString &platform) const
{
    auto it = mFunctions.constFind(name.toLower());
    if (it == mFunctions.constEnd()) {
        return nullptr;
    }

    const Chunk *res = &mChunks.at(it.value());
    for (int other: mOtherEntries.values(name.toLower())) {
        if (!platform.isEmpty() && !res->platforms.contains(platform) &&
                mChunks.at(other).platforms.contains(platform)) {
            res = &mChunks.at(other);
        }
    }
    return res;
}

bool LispIndex::isKnown(const QString &name) const
{
    static const QRegularExpression bufRx("^buf(get|set)-(bits-)?[iuf](8|16|24|32|64)?$");
    QString n = name.toLower();
    auto f = mFunctions.constFind(n);
    return (f != mFunctions.constEnd() && !mChunks.at(f.value()).library) || mKeywords.contains(n) ||
            bufRx.match(n).hasMatch();
}

QStringList LispIndex::names() const
{
    static const QRegularExpression bracketRx("[(){}\\[\\],]");
    QStringList res = mFunctions.keys();
    for (const auto &k: mKeywords) {
        if (!mFunctions.contains(k) && !k.contains(bracketRx)) {
            res.append(k);
        }
    }
    res.sort();
    return res;
}

int LispIndex::editDistance(const QString &a, const QString &b)
{
    QVector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (int j = 0; j <= b.size(); j++) {
        prev[j] = j;
    }
    for (int i = 1; i <= a.size(); i++) {
        cur[0] = i;
        for (int j = 1; j <= b.size(); j++) {
            cur[j] = qMin(qMin(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + (a.at(i - 1) == b.at(j - 1) ? 0 : 1));
        }
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

QString LispIndex::misspelled(const QString &name, const QSet<QString> &others) const
{
    // A letter that is wrong, missing or too many, or two letters that are swapped. In long names two of these, but not
    // the first letter, as names of a group such as bms- and can- are different functions.
    auto letters = [](QString s) {
        std::sort(s.begin(), s.end());
        return s;
    };
    QString res;
    int best = name.size() < 4 ? 0 : (name.size() < 9 ? 1 : 2);
    auto compare = [&](const QString &other) {
        if (qAbs(other.size() - name.size()) > 2 || other.size() < 3) {
            return;
        }
        int dist = editDistance(name, other);
        if (dist == 2 && letters(name) == letters(other)) {
            dist = 1;
        } else if (dist == 2 && name.at(0) != other.at(0)) {
            return;
        }
        // The names are in a different order each time, so of those that are as close the first one in the alphabet is used,
        // and those in others go before the functions
        const bool first = res.isEmpty() || (other < res && others.contains(other) == others.contains(res));
        if (dist > 0 && (dist < best || (dist == best && first))) {
            best = dist;
            res = other;
        }
    };
    for (const auto &o: others) {
        compare(o);
    }
    for (auto it = mFunctions.constBegin(); it != mFunctions.constEnd(); ++it) {
        compare(it.key());
    }
    return res;
}

// The function that a name is one letter from, when there is exactly one, as that is a slip and no other function
QString LispIndex::oneLetterFrom(const QString &name, const QString &platform, const QString &firmware) const
{
    QString res;
    for (auto it = mFunctions.constBegin(); it != mFunctions.constEnd(); ++it) {
        const Chunk &chunk = mChunks.at(it.value());
        if (qAbs(it.key().size() - name.size()) > 1 || !chunk.hardware.isEmpty() ||
                !isAvailable(chunk, platform, firmware) || editDistance(name, it.key()) != 1) {
            continue;
        }
        if (!res.isEmpty()) {
            return QString();
        }
        res = it.key();
    }
    return res;
}

// Documented names that are close to a name that is not, by spelling or by the parts between the dashes
QStringList LispIndex::similar(const QString &name, int num, const QString &platform, const QString &firmware) const
{
    QString n = name.toLower();
    QSet<QString> parts;
    for (const auto &p: n.split('-')) {
        if (!p.isEmpty()) {
            parts.insert(p);
        }
    }

    QVector<QPair<double, QString>> scores;
    for (auto it = mFunctions.constBegin(); it != mFunctions.constEnd(); ++it) {
        const QString &cand = it.key();
        const Chunk &chunk = mChunks.at(it.value());
        if (!chunk.hardware.isEmpty() || !isAvailable(chunk, platform, firmware)) {
            continue;
        }
        int shared = 0;
        for (const auto &p: cand.split('-')) {
            if (parts.contains(p) && p != "get" && p != "set") {
                shared++;
            }
        }
        int dist = editDistance(n, cand);
        // Short names are only a few letters from many others
        if (shared == 0 && dist > (n.size() < 6 ? 1 : qMax(2, n.size() / 3))) {
            continue;
        }
        scores.append({dist - 3.0 * shared, cand});
    }

    std::sort(scores.begin(), scores.end(), [](const auto &a, const auto &b) {
        return a.first < b.first || (a.first == b.first && a.second < b.second);
    });

    QStringList res;
    for (const auto &s: scores) {
        if (res.size() >= num) {
            break;
        }
        res.append(s.second);
    }
    return res;
}

// The names of the controllers that a page is about, which commas separate
static QStringList hardwareNames(const QString &hardware)
{
    QStringList res;
    for (const auto &name: hardware.split(',', Qt::SkipEmptyParts)) {
        res.append(name.trimmed());
    }
    return res;
}

// If the text has the name of one of the controllers as a word, or there is no name. An underscore can follow, as
// in Maxim_120, which is how the firmware names the hardware.
static bool isNamed(const QString &hardware, const QString &text)
{
    for (const auto &name: hardwareNames(hardware)) {
        if (QRegularExpression("(?<![A-Za-z0-9])" + QRegularExpression::escape(name) + "(?![A-Za-z0-9])",
                               QRegularExpression::CaseInsensitiveOption).match(text).hasMatch()) {
            return true;
        }
    }
    return hardware.isEmpty();
}

QString LispIndex::hardwareAbout(const QString &text, const QString &hardware) const
{
    QStringList res;
    for (auto it = mHardwareKeywords.constBegin(); it != mHardwareKeywords.constEnd(); ++it) {
        if (hardware.isEmpty() || !isNamed(it.key(), hardware)) {
            continue;
        }
        for (const auto &k: it.value()) {
            // Not its own name, which says nothing about the text
            if (k.size() < 4 || hardwareNames(it.key().toLower()).contains(k)) {
                continue;
            }
            if (QRegularExpression("\\b" + QRegularExpression::escape(k) + "s?\\b",
                                   QRegularExpression::CaseInsensitiveOption).match(text).hasMatch()) {
                res.append(it.key());
                break;
            }
        }
    }
    return res.join(' ');
}

QString LispIndex::withoutHardware(QString text) const
{
    for (auto it = mHardwareKeywords.constBegin(); it != mHardwareKeywords.constEnd(); ++it) {
        for (const auto &name: hardwareNames(it.key())) {
            text.remove(QRegularExpression("(?<![A-Za-z0-9])" + QRegularExpression::escape(name) + "(?![A-Za-z0-9])",
                                           QRegularExpression::CaseInsensitiveOption));
        }
    }
    return text;
}

QVector<const LispIndex::Chunk*> LispIndex::hardwareFunctions(const QString &text) const
{
    QVector<const Chunk*> res;
    for (const auto &c: mChunks) {
        if (c.kind == Function && !c.hardware.isEmpty() && isNamed(c.hardware, text)) {
            res.append(&c);
        }
    }
    return res;
}

// BM25 over the terms of the chunks
QVector<LispIndex::Hit> LispIndex::search(const QString &query, const QSet<Kind> &kinds, int num,
                                              const QString &platform, const QString &firmware,
                                              const QString &hardware) const
{
    // Only symbols with a dash are taken as names of functions, as or, and and list are also words
    QStringList terms = words(query);
    for (const auto &s: symbols(query)) {
        if (s.contains('-') && mFunctions.contains(s)) {
            terms.append(s);
        }
    }
    terms.removeDuplicates();

    const double k1 = 1.2;
    const double b = 0.75;
    const double n = mChunks.size();

    QVector<Hit> hits;
    for (const auto &c: mChunks) {
        if (!kinds.contains(c.kind) || !isAvailable(c, platform, firmware) || !isNamed(c.hardware, hardware)) {
            continue;
        }

        double score = 0.0;
        for (const auto &t: terms) {
            int tf = c.terms.value(t);
            if (tf == 0) {
                continue;
            }
            double df = mDocFreq.value(t);
            double idf = std::log(1.0 + (n - df + 0.5) / (df + 0.5));
            score += idf * (tf * (k1 + 1.0)) / (tf + k1 * (1.0 - b + b * c.length / mAvgLength));
            if (c.nameTerms.contains(t)) {
                score += idf;
            }
        }

        if (score > 0.0) {
            hits.append({&c, score});
        }
    }

    std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
    if (hits.size() > num) {
        hits.resize(num);
    }
    return hits;
}

QString LispIndex::render(const Chunk *chunk, int maxChars) const
{
    QString text;
    switch (chunk->kind) {
    case Function: text = chunk->text; break;
    case Section: text = "### " + chunk->name + "\n" + chunk->text; break;
    case Example: text = "### Code from " + chunk->source + "\n```lisp\n" + chunk->text + "\n```"; break;
    case Glossary: text = "### " + chunk->name + " (" + chunk->source + ")\n" + chunk->text; break;
    }

    if (text.size() > maxChars) {
        text = text.left(maxChars);
        int nl = text.lastIndexOf('\n');
        if (nl > maxChars / 2) {
            text = text.left(nl);
        }
        if (text.count("```") % 2 == 1) {
            text += "\n```";
        }
        text += "\n(...)";
    }

    const int signatureEnd = text.indexOf("```\n", text.indexOf("```") + 3);
    if (!chunk->note.isEmpty() && signatureEnd > 0) {
        text.insert(signatureEnd + 4, "\n" + chunk->note + "\n");
    }

    return text;
}

bool LispIndex::isReserved(const QString &name, const QString &platform, const QString &firmware) const
{
    // Those that are written in LispBM can be defined again
    static const QSet<QString> lisp = {"abs", "filter", "foldl", "foldr", "iota", "second", "third", "str-cmp-asc",
                                       "str-cmp-dsc", "str-merge", "unzip", "zipwith"};
    if (name == "t" || name == "nil") {
        return true;
    }
    auto f = function(name);
    if (!f || f->library || lisp.contains(name)) {
        return false;
    }
    if (f->platforms.isEmpty()) {
        return true;
    }
    // An extension of VESC, which not every device has
    const bool there = platform.isEmpty() ? f->platforms.contains("ESC") && f->platforms.contains("Express") :
                                            f->platforms.contains(platform);
    return there && (firmware.isEmpty() || f->firmware.isEmpty() ||
                     compareVersions(firmware, f->firmware) >= 0);
}

QString LispIndex::otherName(const QString &name)
{
    static const QHash<QString, QString> names = {
        {"elt", "(ix lst n)"}, {"nth", "(ix lst n)"}, {"list-ref", "(ix lst n)"}, {"vector-ref", "(ix lst n)"},
        {"last", "(ix lst -1)"}, {"subseq", "(take (drop lst start) num)"},
        {"when", "(if cond { ... })"}, {"unless", "(if (not cond) { ... })"}, {"begin", "{ ... }"},
        {"do", "{ ... } or (loopwhile cond { ... })"}, {"while", "(loopwhile cond { ... })"},
        {"for", "(looprange i 0 10 { ... })"}, {"dotimes", "(looprange i 0 10 { ... })"},
        {"dolist", "(loopforeach x lst { ... })"}, {"let*", "let, or (var x value) in { }"},
        {"set!", "setq"}, {"setf", "setq"}, {"incf", "(setq x (+ x 1))"}, {"decf", "(setq x (- x 1))"},
        {"1+", "(+ x 1)"}, {"1-", "(- x 1)"},
        {"min", "(if (< a b) a b)"}, {"max", "(if (> a b) a b)"},
        {"clamp", "(cond ((< x lo) lo) ((> x hi) hi) (t x))"},
        {"square", "(* x x)"}, {"oddp", "(= (mod x 2) 1)"}, {"evenp", "(= (mod x 2) 0)"},
        {"odd", "(= (mod x 2) 1)"}, {"even", "(= (mod x 2) 0)"}, {"zerop", "(= x 0)"}, {"null", "(not x)"},
        {"null?", "(not x)"}, {"sum", "(foldl + 0 lst)"}, {"reduce", "(foldl f init lst)"}, {"mapcar", "map"},
        {"float", "to-float"}, {"to-f32", "to-float"}, {"to-f", "to-float"}, {"int", "to-i"}, {"to-int", "to-i"}, {"to-u8", "to-i"}, {"to-u16", "to-i"},
        {"to-i8", "to-i"}, {"to-i16", "to-i"}, {"format", "(str-from-n x \"%.2f\")"},
        {"printf", "(print (str-from-n x \"%.2f\"))"}, {"println", "print"}, {"display", "print"},
        {"displayln", "print"}, {"concat", "(str-merge a b)"}, {"string-append", "(str-merge a b)"},
        {"to-string", "(to-str x)"}, {"number-to-string", "(str-from-n x \"%.2f\")"},
        {"delay", "(sleep seconds)"}, {"thread-sleep", "(sleep seconds)"},
        {"millis", "(systime), and (secs-since start)"}, {"current-time", "(systime), and (secs-since start)"},
        {"system-time", "(systime), and (secs-since start)"}, {"random", "rand"},
        {"gpio-set", "(gpio-write pin state)"}, {"digital-write", "(gpio-write pin state)"},
        {"digital-read", "(gpio-read pin)"}, {"analog-read", "(get-adc 0)"}};
    return names.value(name);
}
