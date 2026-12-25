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

#include "lispai.h"
#include "lispailocal.h"
#include "codeloader.h"
#include "lispbytecode.h"
#include "ctolisp.h"
#include <QLispCompleter>
#include <QLanguage>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QSettings>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QUrl>
#include <QNetworkRequest>
#include <algorithm>
#include <functional>
#include <cmath>

#ifndef Q_OS_IOS
#include <QProcess>
#endif

// Major and minor only, as a device reports no patch version
static int compareVersions(const QString &a, const QString &b)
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

static void initQCodeEditorResources()
{
    Q_INIT_RESOURCE(qcodeeditor_resources);
}

// ---------------------------------------------------------------------------------------------------------------
// Index
// ---------------------------------------------------------------------------------------------------------------

LispAiIndex &LispAiIndex::instance()
{
    static LispAiIndex index;
    index.update();
    return index;
}

// Lowercase words without the common ones, with a light stemming so that plotting finds plot and filters filter
QStringList LispAiIndex::words(const QString &text)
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
QStringList LispAiIndex::symbols(const QString &code)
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

void LispAiIndex::update()
{
    QStringList docPaths = CodeLoader::lispDocPaths();
    QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString key;
    for (const auto &path: docPaths + QStringList({appData + "/vesc_pkg_all.rcc",
                                                   appData + "/knowledge_base/data.json"})) {
        key += path + QFileInfo(path).lastModified().toString(Qt::ISODateWithMs) + "\n";
    }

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

const LispAiIndex::Chunk *LispAiIndex::section(const QString &name, const QString &platform) const
{
    for (const auto &c: mChunks) {
        if (c.kind == Section && c.name == name && isAvailable(c, platform, QString())) {
            return &c;
        }
    }
    return nullptr;
}

bool LispAiIndex::isAvailable(const Chunk &chunk, const QString &platform, const QString &firmware)
{
    // The documentation does not have the BMS as a platform
    if (!platform.isEmpty() && platform != "BMS" && !chunk.platforms.isEmpty() &&
            !chunk.platforms.contains(platform)) {
        return false;
    }
    return firmware.isEmpty() || chunk.firmware.isEmpty() || compareVersions(firmware, chunk.firmware) >= 0;
}

void LispAiIndex::add(Chunk c)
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

void LispAiIndex::readDocs(const QStringList &paths)
{
    // A page about a controller also has the words that people search for what it has, such as lamp. Those that the
    // other pages use often, such as load, say nothing about the controller and are left out below.
    static const QRegularExpression hardwareRx("^---\\n(?:[^\\n]+\\n)*?hardware: *([^\\n]+)");
    static const QRegularExpression keywordsRx("^---\\n(?:[^\\n]+\\n)*?keywords: *([^\\n]+)");
    QHash<QString, QString> hardware;
    for (const auto &path: paths) {
        QFile f(path);
        if (path.startsWith(":/documentation/") && f.open(QIODevice::ReadOnly)) {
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

    auto addEntry = [&](const QString &name, const QString &path, QString doc) {
        Chunk c;
        c.kind = Function;
        c.name = name;
        c.source = QFileInfo(path).fileName();
        c.hardware = hardware.value(path);

        doc.replace(QRegularExpression("^#{1,4}\\s+[^\\n]*"), "### " + name);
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
            QString name = heads[i].captured(2).remove('`').remove(htmlTags()).trimmed();
            if (!name.contains(' ') && name.toLower() == name) {
                // Entries that the completer leaves out, such as the operators, are still known names
                if (!name.isEmpty() && !name.contains('\\')) {
                    mKeywords.insert(name);
                }
                continue;
            }

            int start = heads[i].capturedEnd();
            int end = i + 1 < heads.size() ? heads[i + 1].capturedStart() : text.size();
            QString body = text.mid(start, end - start);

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

void LispAiIndex::readKnowledgeBase()
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/knowledge_base/data.json");
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }

    auto rendered = [](const QJsonValue &v) {
        QString html = v.isObject() ? v.toObject().value("rendered").toString() : v.toString();
        return QTextDocumentFragment::fromHtml(html).toPlainText().trimmed();
    };

    auto doc = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = doc.constBegin(); it != doc.constEnd(); ++it) {
        for (const auto &v: it.value().toArray()) {
            Chunk c;
            c.kind = Glossary;
            c.name = rendered(v.toObject().value("title"));
            c.source = it.key() == "vesc_faq" ? "VESC Labs FAQ" : "Glossary";
            c.text = rendered(v.toObject().value("content"));
            if (!c.name.isEmpty() && !c.text.isEmpty()) {
                add(c);
            }
        }
    }
}

void LispAiIndex::readExamples()
{
    for (const auto &fi: QDir("://res/LispBM/Examples/").entryInfoList(QDir::Files, QDir::Name)) {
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
void LispAiIndex::readLibraries()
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

QVector<const LispAiIndex::Chunk*> LispAiIndex::libraryParts(const QString &request) const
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

QString LispAiIndex::libraryImports(const QString &code) const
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

QString LispAiIndex::libraryInit(const QString &code, const QString &context) const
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
void LispAiIndex::addCode(const QString &code, const QString &source)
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

const LispAiIndex::Chunk *LispAiIndex::function(const QString &name, const QString &platform) const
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

bool LispAiIndex::isKnown(const QString &name) const
{
    static const QRegularExpression bufRx("^buf(get|set)-(bits-)?[iuf](8|16|24|32|64)?$");
    QString n = name.toLower();
    return mFunctions.contains(n) || mKeywords.contains(n) || bufRx.match(n).hasMatch();
}

static int editDistance(const QString &a, const QString &b)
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

// The function that a name is one letter from, when there is exactly one, as that is a slip and no other function
QString LispAiIndex::oneLetterFrom(const QString &name, const QString &platform, const QString &firmware) const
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
QStringList LispAiIndex::similar(const QString &name, int num, const QString &platform, const QString &firmware) const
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

QString LispAiIndex::hardwareAbout(const QString &text, const QString &hardware) const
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

QString LispAiIndex::withoutHardware(QString text) const
{
    for (auto it = mHardwareKeywords.constBegin(); it != mHardwareKeywords.constEnd(); ++it) {
        for (const auto &name: hardwareNames(it.key())) {
            text.remove(QRegularExpression("(?<![A-Za-z0-9])" + QRegularExpression::escape(name) + "(?![A-Za-z0-9])",
                                           QRegularExpression::CaseInsensitiveOption));
        }
    }
    return text;
}

QVector<const LispAiIndex::Chunk*> LispAiIndex::hardwareFunctions(const QString &text) const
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
QVector<LispAiIndex::Hit> LispAiIndex::search(const QString &query, const QSet<Kind> &kinds, int num,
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

QString LispAiIndex::render(const Chunk *chunk, int maxChars) const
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

// ---------------------------------------------------------------------------------------------------------------
// Check
// ---------------------------------------------------------------------------------------------------------------

namespace {

struct Node {
    enum Type { List, Array, Block, Symbol, Atom, Quote };
    Type type = Atom;
    QString text;
    int line = 1;
    int start = 0;
    int end = 0;
    QVector<Node> kids;
};

// The index of the first expression of the body in forms that only run one expression there, or 0
int bodyIndex(const Node &n)
{
    static const QHash<QString, int> forms = {
        {"defun", 3}, {"fn", 2}, {"lambda", 2}, {"let", 2}, {"loopwhile", 2}, {"loopwhile-thd", 3},
        {"looprange", 4}, {"loopforeach", 3}, {"loopfor", 5}};
    return n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol ?
                forms.value(n.kids.first().text) : 0;
}

// A reader that only needs to find the forms and symbols, as the syntax errors come from the compiler
class Reader {
public:
    explicit Reader(const QString &s) : s(s) {}

    QVector<Node> readAll() {
        QVector<Node> res;
        Node n;
        while (next(n)) {
            res.append(n);
        }
        return res;
    }

private:
    const QString &s;
    int i = 0;
    int line = 1;

    void skip() {
        while (i < s.size()) {
            QChar c = s.at(i);
            if (c == '\n') {
                line++;
                i++;
            } else if (c.isSpace()) {
                i++;
            } else if (c == ';') {
                while (i < s.size() && s.at(i) != '\n') {
                    i++;
                }
            } else {
                break;
            }
        }
    }

    bool next(Node &n) {
        bool res = read(n);
        n.end = qMin(i, int(s.size()));
        return res;
    }

    bool read(Node &n) {
        forever {
            skip();
            if (i >= s.size()) {
                return false;
            }

            QChar c = s.at(i);
            n = Node();
            n.line = line;
            n.start = i;

            if (c == '(' || c == '[' || c == '{') {
                n.type = c == '(' ? Node::List : (c == '[' ? Node::Array : Node::Block);
                i++;
                if (c == '[' && i < s.size() && s.at(i) == '|') {
                    i++;
                }
                forever {
                    skip();
                    if (i >= s.size()) {
                        return true;
                    }
                    QChar d = s.at(i);
                    if (d == '|' && i + 1 < s.size() && s.at(i + 1) == ']') {
                        i += 2;
                        return true;
                    }
                    if (d == ')' || d == ']' || d == '}') {
                        i++;
                        return true;
                    }
                    Node k;
                    if (!next(k)) {
                        return true;
                    }
                    n.kids.append(k);
                }
            }

            if (c == ')' || c == ']' || c == '}') {
                i++;
                continue;
            }

            if (c == '\'' || c == '`' || c == ',') {
                n.type = Node::Quote;
                n.text = c;
                i++;
                if (c == ',' && i < s.size() && s.at(i) == '@') {
                    n.text = ",@";
                    i++;
                }
                Node k;
                if (next(k)) {
                    n.kids.append(k);
                }
                return true;
            }

            if (c == '"') {
                i++;
                while (i < s.size() && s.at(i) != '"') {
                    if (s.at(i) == '\\') {
                        i++;
                    } else if (s.at(i) == '\n') {
                        line++;
                    }
                    i++;
                }
                i++;
                return true;
            }

            if (c == '\\' && i + 1 < s.size() && s.at(i + 1) == '#') {
                i += 3;
                while (i < s.size() && s.at(i).isLetterOrNumber()) {
                    i++;
                }
                return true;
            }

            static const QString delims = "()[]{}\";'`,";
            int start = i;
            while (i < s.size() && !s.at(i).isSpace() && !delims.contains(s.at(i))) {
                i++;
            }
            n.text = s.mid(start, i - start).toLower();
            if (n.text.isEmpty()) {
                i++;
                continue;
            }
            QChar f = n.text.at(0);
            bool number = f.isDigit() || ((f == '-' || f == '+' || f == '.') && n.text.size() > 1 &&
                                          (n.text.at(1).isDigit() || n.text.at(1) == '.'));
            n.type = number ? Node::Atom : Node::Symbol;
            return true;
        }
    }
};

int lineStart(const QString &s, int pos)
{
    return pos > 0 ? s.lastIndexOf('\n', pos - 1) + 1 : 0;
}

int lineEnd(const QString &s, int pos)
{
    int res = s.indexOf('\n', pos);
    return res < 0 ? s.size() : res;
}

// The spaces at the start of the line of pos
int indentOf(const QString &s, int pos)
{
    int start = lineStart(s, pos);
    int res = 0;
    while (start + res < s.size() && (s.at(start + res) == ' ' || s.at(start + res) == '\t')) {
        res++;
    }
    return res;
}

// Code from the middle of a file can have spaces before all of its lines
QString withoutIndent(const QString &code)
{
    QStringList lines = code.split('\n');
    int spaces = -1;
    for (const auto &l: lines) {
        if (!l.trimmed().isEmpty()) {
            int num = indentOf(l, 0);
            spaces = spaces < 0 ? num : qMin(spaces, num);
        }
    }
    for (auto &l: lines) {
        l.remove(0, qBound(0, spaces, indentOf(l, 0)));
    }
    return lines.join('\n').trimmed();
}

QString symbolAt(const Node &n, int ind)
{
    if (ind >= n.kids.size()) {
        return QString();
    }
    const Node &k = n.kids.at(ind);
    if (k.type == Node::Symbol) {
        return k.text;
    }
    if (k.type == Node::Quote && !k.kids.isEmpty() && k.kids.first().type == Node::Symbol) {
        return k.kids.first().text;
    }
    return QString();
}

// The text of a node in the code that it was read from
QString textOf(const QString &code, const Node &n)
{
    return code.mid(n.start, n.end - n.start);
}

// A loop that never ends by its condition. With threads also one that runs in a thread of its own.
bool isEndless(const Node &n, bool threads = false)
{
    const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
    const int cond = h == "loopwhile" ? 1 : (threads && h == "loopwhile-thd" ? 2 : 0);
    if (cond == 0 || n.kids.size() <= cond) {
        return false;
    }
    const QString &text = n.kids.at(cond).text;
    return text == "t" || text == "true" || text == "1";
}

// All names that the code binds anywhere: globals, functions, parameters, locals and pattern variables. A
// local name that is used outside of its scope is not found, which is left to the compiler and the tests.
void collect(const Node &n, QSet<QString> &names, bool &nativeLib)
{
    if (n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol) {
        static const QSet<QString> first = {"define", "def", "defun", "defunret", "defmacro", "setq", "set",
                                            "setvar", "var", "looprange", "loopforeach", "loopfor"};
        const QString h = n.kids.first().text;
        auto addParams = [&](int ind) {
            if (ind < n.kids.size()) {
                const Node &p = n.kids.at(ind);
                if (p.type == Node::Symbol) {
                    names.insert(p.text);
                }
                for (const auto &k: p.kids) {
                    if (k.type == Node::Symbol) {
                        names.insert(k.text);
                    }
                }
            }
        };

        // Destructuring binds every symbol of the pattern, as in (var (a b) (list 1 2))
        std::function<void(const Node&)> addPattern = [&](const Node &p) {
            if (p.type == Node::Symbol) {
                names.insert(p.text);
            }
            for (const auto &k: p.kids) {
                addPattern(k);
            }
        };

        if (first.contains(h)) {
            names.insert(symbolAt(n, 1));
            if (n.kids.size() > 1 && n.kids.at(1).type == Node::List) {
                addPattern(n.kids.at(1));
            }
        }
        if (h == "import") {
            names.insert(symbolAt(n, 2));
        }
        if (h == "defun" || h == "defunret" || h == "defmacro") {
            addParams(2);
        }
        if (h == "lambda" || h == "closure" || h == "macro" || h == "fn") {
            addParams(1);
        }
        if ((h == "let" || h == "loop") && n.kids.size() > 1) {
            for (const auto &b: n.kids.at(1).kids) {
                if (b.type == Node::List && !b.kids.isEmpty()) {
                    addPattern(b.kids.first());
                }
            }
        }
        if (h == "load-native-lib") {
            nativeLib = true;
        }
    }

    // Pattern variables of match and recv, as (? x), (?i28 x) or ? x in a list
    for (int i = 0; i + 1 < n.kids.size(); i++) {
        if (n.kids.at(i).type == Node::Symbol && n.kids.at(i).text.startsWith('?') &&
                n.kids.at(i + 1).type == Node::Symbol) {
            names.insert(n.kids.at(i + 1).text);
        }
    }

    for (const auto &k: n.kids) {
        collect(k, names, nativeLib);
    }
}

// A place where code gives a name to a variable, a parameter or a function, and from where to where that name is it
struct Binding {
    QString name;
    int line;
    int start;
    int from;
    int to;
    bool function;
    bool guarded; // In an if, as a function is that the firmware of the device may not have
    bool assigns = false; // Gives a value to what has to exist already, so it makes nothing
};

void findBindings(const Node &n, const Node *parent, QVector<Binding> &res, bool guarded = false)
{
    if (n.type == Node::Quote) {
        return;
    }

    if (n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol) {
        static const QSet<QString> global = {"def", "define", "defun", "defunret", "defmacro", "setq", "set", "setvar"};
        const QString &h = n.kids.first().text;
        // Every symbol of a pattern gets a value, as in (var (a b) (list 1 2))
        std::function<void(const Node&, int, int, bool)> add = [&](const Node &name, int from, int to, bool function) {
            if (name.type == Node::Symbol) {
                res.append({name.text, name.line, name.start, from, to, function, guarded});
            } else if (name.type == Node::Quote) {
                return;
            }
            for (const auto &k: name.kids) {
                add(k, from, to, false);
            }
        };

        const bool function = h == "defun" || h == "defunret" || h == "defmacro";
        if (n.kids.size() > 1 && global.contains(h)) {
            // The name can also be the result of an expression, which is not known here
            if (!symbolAt(n, 1).isEmpty()) {
                const Node &name = n.kids.at(1);
                res.append({symbolAt(n, 1), name.line, name.type == Node::Quote ? name.kids.first().start : name.start,
                            0, INT_MAX, function, guarded, h == "setq" || h == "set" || h == "setvar"});
            }
        } else if (h == "import" && !symbolAt(n, 2).isEmpty()) {
            res.append({symbolAt(n, 2), n.line, n.kids.at(2).start, 0, INT_MAX, false, guarded});
        } else if (n.kids.size() > 1 && (h == "looprange" || h == "loopforeach" || h == "loopfor")) {
            add(n.kids.at(1), n.start, n.end, false);
        } else if (n.kids.size() > 1 && h == "var") {
            // Until the end of its block
            add(n.kids.at(1), n.start, parent ? parent->end : INT_MAX, false);
        } else if ((h == "let" || h == "loop") && n.kids.size() > 1) {
            for (const auto &b: n.kids.at(1).kids) {
                if (b.type == Node::List && !b.kids.isEmpty()) {
                    add(b.kids.first(), n.start, n.end, false);
                }
            }
        }
        if (function && n.kids.size() > 2) {
            add(n.kids.at(2), n.start, n.end, false);
        } else if ((h == "fn" || h == "lambda" || h == "closure" || h == "macro") && n.kids.size() > 1) {
            add(n.kids.at(1), n.start, n.end, false);
        }
    }

    // Pattern variables of match and recv, which are where the pattern is
    for (int i = 0; i + 1 < n.kids.size(); i++) {
        if (n.kids.at(i).type == Node::Symbol && n.kids.at(i).text.startsWith('?') &&
                n.kids.at(i + 1).type == Node::Symbol) {
            res.append({n.kids.at(i + 1).text, n.kids.at(i + 1).line, n.kids.at(i + 1).start, 0, INT_MAX, false, guarded});
        }
    }

    const QString head = n.type == Node::List ? symbolAt(n, 0) : QString();
    for (const auto &k: n.kids) {
        findBindings(k, &n, res, guarded || head == "if" || head == "cond" || head == "match");
    }
}

// If code cannot define a name: t, nil and the functions that LispBM and the device have. As a variable it stops the
// code with an error, and as a parameter the function is used in place of the argument.
bool isReserved(const QString &name, const QString &platform, const QString &firmware)
{
    // Those that are written in LispBM can be defined again
    static const QSet<QString> lisp = {"abs", "filter", "foldl", "foldr", "iota", "second", "third", "str-cmp-asc",
                                       "str-cmp-dsc", "str-merge", "unzip", "zipwith"};
    if (name == "t" || name == "nil") {
        return true;
    }
    auto f = LispAiIndex::instance().function(name);
    if (!f || lisp.contains(name)) {
        return false;
    }
    if (f->platforms.isEmpty()) {
        return true;
    }
    // An extension of VESC, which not every device has
    const bool there = platform.isEmpty() ? f->platforms.contains("ESC") && f->platforms.contains("Express") :
                                            f->platforms.contains(platform);
    return there && (firmware.isEmpty() || f->firmware.isEmpty() || compareVersions(firmware, f->firmware) >= 0);
}

class Checker {
public:
    int inUnknown = 0; // Inside the arguments of something that can be a macro
    QList<LispAiCheck::Issue> issues;
    QSet<QString> defined;
    // How many arguments the functions of the code take, -1 for one that is defined more than once, and their forms
    QHash<QString, int> params;
    QHash<QString, QString> forms;
    bool nativeLib = false;
    QString platform;
    QString firmware;
    const LispAiIndex &index = LispAiIndex::instance();
    QSet<QString> reported;

    void issue(int line, const QString &key, const QString &text, bool error) {
        if (reported.contains(key)) {
            return;
        }
        reported.insert(key);
        issues.append({line, text, error});
    }

    bool isBound(const QString &s) const {
        static const QSet<QString> constants = {"t", "nil", "true", "false", "_", "."};
        return defined.contains(s) || index.isKnown(s) || constants.contains(s) || s.startsWith('?') ||
               s.startsWith('@') || (nativeLib && s.startsWith("ext-"));
    }

    QString suggestions(const QString &name) {
        // Of a function of a library among the packages, how the library is imported
        const QString import = index.libraryImports("(" + name + ")").trimmed();
        if (!import.isEmpty()) {
            return " It is a function of a library, which these lines at the start of the file import:\n" + import;
        }

        QStringList res;
        for (const auto &s: index.similar(name, 3, platform, firmware)) {
            auto f = index.function(s, platform);
            res.append(f && !f->signature.isEmpty() ? f->signature : s);
        }
        return res.isEmpty() ? QString() : " Similar functions that exist: " + res.join(", ") + ".";
    }

    void expr(const Node &n) {
        switch (n.type) {
        case Node::Symbol:
            if (!isBound(n.text)) {
                issue(n.line, "var " + n.text,
                      QString("Line %1: `%2` is used but is not defined in the code or the documentation.")
                      .arg(n.line).arg(n.text), false);
            }
            break;
        case Node::Quote:
            if (n.text == "`") {
                unquoted(n);
            } else if (n.text != "'") {
                for (const auto &k: n.kids) {
                    expr(k);
                }
            }
            break;
        case Node::Block:
            for (const auto &k: n.kids) {
                expr(k);
            }
            break;
        case Node::List:
            list(n);
            break;
        default:
            break;
        }
    }

    // The parts of a backquoted form that are evaluated
    void unquoted(const Node &n) {
        for (const auto &k: n.kids) {
            if (k.type == Node::Quote && (k.text == "," || k.text == ",@")) {
                for (const auto &kk: k.kids) {
                    expr(kk);
                }
            } else {
                unquoted(k);
            }
        }
    }

    void from(const Node &n, int ind) {
        for (int i = ind; i < n.kids.size(); i++) {
            expr(n.kids.at(i));
        }
    }

    // Clauses of cond, match and recv: the pattern of match and recv is not evaluated
    void clauses(const Node &n, int ind, bool pattern) {
        for (int i = ind; i < n.kids.size(); i++) {
            const Node &c = n.kids.at(i);
            if (c.type == Node::List) {
                from(c, pattern ? 1 : 0);
            }
        }
    }

    bool breaks(const Node &n) const {
        if (n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol &&
                n.kids.first().text == "break") {
            return true;
        }
        for (const auto &k: n.kids) {
            if (breaks(k)) {
                return true;
            }
        }
        return false;
    }

    // If a form can wait. A call to a function of the code itself can, as it is not followed.
    bool sleeps(const Node &n) const {
        static const QSet<QString> waits = {"sleep", "yield", "recv", "recv-to", "wait", "mutex-lock",
                                            "uart-read", "uart-read-bytes", "uart-read-until", "can-recv-sid",
                                            "can-recv-eid", "canmsg-recv", "esp-now-recv", "tcp-recv",
                                            "tcp-recv-to-char", "sleep-light"};
        if (n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol) {
            const QString &h = n.kids.first().text;
            if (waits.contains(h) || (defined.contains(h) && !index.isKnown(h))) {
                return true;
            }
        }
        for (const auto &k: n.kids) {
            if (sleeps(k)) {
                return true;
            }
        }
        return false;
    }

    void list(const Node &n) {
        if (n.kids.isEmpty()) {
            return;
        }

        const Node &head = n.kids.first();
        if (head.type != Node::Symbol) {
            if (head.type == Node::Atom) {
                // 1+ is read as the number 1 and +
                QString other = head.text.endsWith('+') || head.text.endsWith('-') ? otherName(head.text) : QString();
                if (other.isEmpty() && inUnknown > 0) {
                    return;
                }
                issue(head.line, "number " + QString::number(n.start),
                      other.isEmpty() ?
                          QString("Line %1: a value is called as a function here. There is an extra pair of brackets "
                                  "around it, or the function is missing.").arg(head.line) :
                          QString("Line %1: `%2` is not a LispBM function. Use %3 instead.")
                          .arg(head.line).arg(head.text, other), true);
            }
            from(n, 0);
            return;
        }

        const QString h = head.text;
        const int args = n.kids.size() - 1;

        // The stack size can come with a name for the thread
        if (h == "loopwhile-thd" && args >= 1 && n.kids.at(1).type == Node::List &&
                !n.kids.at(1).kids.isEmpty() && n.kids.at(1).kids.first().type == Node::Atom) {
            from(n.kids.at(1), 1);
            Node rest = n;
            rest.kids.replace(1, n.kids.at(1).kids.last());
            list(rest);
            return;
        }

        if (h == "quote" || h == "import" || h.startsWith('?')) {
            return;
        }
        if (h == "define" || h == "def") {
            if (args >= 1 && n.kids.at(1).type == Node::List) {
                issue(n.line, "scheme-define " + QString::number(n.line),
                      QString("Line %1: `(%2 (name args) ...)` is Scheme. In LispBM a function is "
                              "`(defun name (args) body)`.").arg(n.line).arg(h), true);
            }
            from(n, 2);
            return;
        }
        if (h == "setq" || h == "set" || h == "setvar" || h == "var") {
            // LispBM takes the first value and leaves the others out without an error
            if (h == "var" && args > 2 && n.kids.at(1).type == Node::Symbol) {
                issue(n.line, "var values " + QString::number(n.start),
                      QString("Line %1: `var` takes one value, and this one has %2, of which only the first is used. "
                              "Calculate with them, as in `(var %3 (* a b))`.")
                      .arg(n.line).arg(args - 1).arg(n.kids.at(1).text), true);
            }
            from(n, 2);
            return;
        }
        int body = bodyIndex(n);
        if (body > 0 && n.kids.size() > body + 1) {
            issue(n.kids.at(body + 1).line, "body " + QString::number(n.start),
                  QString("Line %1: `%2` only runs the first expression of its body, so this one is never run. Put "
                          "all of them in `{ }`.").arg(n.kids.at(body + 1).line).arg(h), true);
        }

        if (h == "defun" || h == "defunret" || h == "defmacro") {
            from(n, 3);
            return;
        }
        if (h == "lambda" || h == "closure" || h == "macro" || h == "fn") {
            from(n, 2);
            return;
        }
        if (h == "let" && args >= 1 && std::any_of(n.kids.at(1).kids.begin(), n.kids.at(1).kids.end(),
                                                   [](const Node &b) { return b.type != Node::List; })) {
            issue(n.line, "let " + QString::number(n.start),
                  QString("Line %1: each binding of `let` needs its own brackets, as in "
                          "`(let ((a 1) (b 2)) body)`.").arg(n.line), true);
        }

        if (h == "let" || h == "loop") {
            if (args >= 1) {
                for (const auto &b: n.kids.at(1).kids) {
                    if (b.type == Node::List) {
                        from(b, 1);
                    }
                }
            }
            from(n, 2);
            return;
        }
        if (h == "loopfor" || h == "looprange" || h == "loopforeach") {
            from(n, 2);
            return;
        }
        if (h == "cond") {
            for (const auto &k: n.kids.mid(1)) {
                if (k.type == Node::List && k.kids.size() > 2) {
                    issue(k.line, "cond " + QString::number(k.start),
                          QString("Line %1: a clause of `cond` has a condition and one expression. Put several "
                                  "expressions in `{ }`.").arg(k.line), true);
                }
            }
            clauses(n, 1, false);
            return;
        }
        if (h == "match") {
            if (args >= 1) {
                expr(n.kids.at(1));
            }
            clauses(n, 2, true);
            return;
        }
        if (h == "recv") {
            clauses(n, 1, true);
            return;
        }
        if (h == "recv-to") {
            if (args >= 1) {
                expr(n.kids.at(1));
            }
            clauses(n, 2, true);
            return;
        }
        if (h == "if" && args > 3) {
            issue(n.line, "if " + QString::number(n.line),
                  QString("Line %1: `if` takes a condition, one then-expression and one else-expression. "
                          "Put several expressions in `{ }`.").arg(n.line), true);
        }

        if (isEndless(n, true) && !sleeps(n) && !breaks(n)) {
            issue(n.line, "sleep " + QString::number(n.line),
                  QString("Line %1: this endless loop never sleeps, so it uses all the time of the CPU. "
                          "Add for example `(sleep 0.01)`.").arg(n.line), true);
        }

        call(head, args);
        // The arguments of macros can be anything, and what is defined in another file can be a macro
        bool unknown = defined.contains(h) || !isBound(h);
        inUnknown += unknown ? 1 : 0;
        from(n, 1);
        inUnknown -= unknown ? 1 : 0;
    }

    // What names from other Lisps and languages are here
    static QString otherName(const QString &name) {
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

    void call(const Node &head, int args) {
        const QString &name = head.text;
        if (defined.contains(name)) {
            // More are allowed, as a function gets them with rest-args. With fewer LispBM stops with an error that
            // does not name the function.
            if (args < params.value(name, -1) && !inUnknown) {
                issue(head.line, "params " + name,
                      QString("Line %1: `%2` is called with %3 argument(s), but it is defined with %4, as `%5`.")
                      .arg(head.line).arg(name).arg(args).arg(params.value(name)).arg(forms.value(name)), true);
            }
            return;
        }

        if (!isBound(name)) {
            // The extensions of the BMS are not in the documentation
            issue(head.line, "call " + name,
                  QString("Line %1: `%2` is not a LispBM or VESC function and it is not defined in the code.%3")
                  .arg(head.line).arg(name, otherName(name).isEmpty() ? suggestions(name) :
                                            QString(" Use %1 instead.").arg(otherName(name))), platform != "BMS");
            return;
        }

        auto f = index.function(name, platform);
        if (!f) {
            return;
        }

        // VESC Express does not have the motor and wheel settings, so its firmware gives the ERPM and the tachometer
        // value where the motor controller calculates the speed and the distance. An answer that shows them as km/h
        // on a display looks right and is not.
        if (platform == "Express" && (name == "canget-speed" || name == "canget-dist")) {
            issue(head.line, "express " + name,
                  QString(name == "canget-speed" ?
                              "Line %1: on VESC Express `canget-speed` gives the ERPM of the motor and not the speed, "
                              "as VESC Express does not have the motor and wheel settings. Use `(canget-rpm id)` and "
                              "calculate the speed in m/s with values that the code defines: ERPM / pole pairs / gear "
                              "ratio / 60 * wheel diameter in m * 3.14159." :
                              "Line %1: on VESC Express `canget-dist` gives the tachometer value and not meters, as "
                              "VESC Express does not have the motor and wheel settings. The distance in m is the "
                              "tachometer value / (pole pairs * 6) / gear ratio * wheel diameter in m * 3.14159, with "
                              "values that the code defines.").arg(head.line), true);
        }

        if (!platform.isEmpty() && platform != "BMS" && !f->platforms.isEmpty() && !f->platforms.contains(platform)) {
            issue(head.line, "platform " + name,
                  QString("Line %1: `%2` is only available on %3, but the code is for %4.%5")
                  .arg(head.line).arg(name, f->platforms, platform, suggestions(name)), true);
        }

        if (!firmware.isEmpty() && !f->firmware.isEmpty() && compareVersions(firmware, f->firmware) < 0) {
            issue(head.line, "firmware " + name,
                  QString("Line %1: `%2` needs firmware %3, but the device has firmware %4.")
                  .arg(head.line).arg(name, f->firmware, firmware), true);
        }

        // Only simple signatures: optional arguments start with opt
        if (!f->signature.isEmpty()) {
            static const QRegularExpression special("[\\[\\]|.&]|rest");
            QStringList params = f->signature.mid(1, f->signature.size() - 2).split(' ', Qt::SkipEmptyParts).mid(1);
            // Arguments after ... or a rest marker are not counted
            bool variadic = false;
            int required = 0;
            for (const auto &p: params) {
                if (special.match(p).hasMatch()) {
                    variadic = true;
                } else if (!variadic && !p.startsWith("opt")) {
                    required++;
                }
            }
            if (args < required || (!variadic && args > params.size())) {
                issue(head.line, "args " + name,
                      QString("Line %1: `%2` is called with %3 argument(s), but its signature is `%4`.")
                      .arg(head.line).arg(name).arg(args).arg(f->signature), false);
            }
        }
    }
};

} // namespace

QString LispAiCheck::importedCode(const QString &code, const QString &dir, int depth)
{
    static const QRegularExpression importRx("\\(\\s*import\\s+\"([^\"]+)\"");
    QString res;
    if (depth <= 0) {
        return res;
    }

    CodeLoader loader;
    auto it = importRx.globalMatch(code);
    while (it.hasNext()) {
        QString path = it.next().captured(1);
        QString text;
        QString subDir = dir;

        if (path.startsWith("pkg")) {
            // pkg@path is the code of a package and pkg::tag@path one of its imports
            int at = path.indexOf('@');
            if (at < 0) {
                continue;
            }
            QString tag = path.startsWith("pkg::") ? path.mid(5, at - 5) : QString();
            QFile f(path.mid(at + 1));
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            auto pkg = loader.unpackVescPackage(f.readAll());
            auto unpacked = loader.lispUnpackImports(pkg.lispData);
            if (tag.isEmpty()) {
                text = unpacked.first;
            } else {
                for (const auto &i: unpacked.second) {
                    if (i.first == tag && !i.second.left(i.second.size() - 1).contains('\0')) {
                        text = QString::fromUtf8(i.second);
                    }
                }
            }
        } else {
            QFileInfo fi(QDir(dir), path);
            // Only regular LispBM files, as a device such as /dev/zero would never end
            if (!fi.isFile() || !QStringList({"lbm", "lisp"}).contains(fi.suffix(), Qt::CaseInsensitive)) {
                continue;
            }
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            text = QString::fromUtf8(f.readAll());
            subDir = fi.absolutePath();
        }

        if (!text.isEmpty()) {
            res += "\n" + fileMark() + QFileInfo(path.section('@', -1)).fileName() + "\n" + text + "\n" +
                    importedCode(text, subDir, depth - 1);
        }
    }

    return res;
}

QList<LispAiCheck::Issue> LispAiCheck::check(const QString &codeIn, const QString &contextIn,
                                             const QString &platform, const QString &firmware)
{
    QList<Issue> res;

    // C blocks are checked as the LispBM that they become, as the editor and the upload do
    auto expand = [](const QString &c) {
        auto e = CToLisp::expandBlocks(c);
        return e.error.isEmpty() ? e.lisp : c;
    };
    QString code = expand(codeIn);
    QString context = expand(contextIn);

    auto compiled = LispBytecode::compile(code, "assistant");
    if (!compiled.error.isEmpty()) {
        static const QRegularExpression lineRx("Line (\\d+)");
        auto m = lineRx.match(compiled.error);
        res.append({m.hasMatch() ? m.captured(1).toInt() : 0, "Syntax error: " + compiled.error, true});
        return res;
    }

    Checker c;
    c.platform = platform;
    c.firmware = firmware;

    auto forms = Reader(code).readAll();
    if (forms.isEmpty()) {
        res.append({0, "There is no code, only comments.", true});
        return res;
    }

    auto contextForms = Reader(context).readAll();
    for (const auto &f: forms + contextForms) {
        collect(f, c.defined, c.nativeLib);
        if (symbolAt(f, 0) == "defun" && f.kids.size() > 2 && f.kids.at(2).type == Node::List) {
            const QString name = symbolAt(f, 1);
            c.params.insert(name, c.params.contains(name) ? -1 : f.kids.at(2).kids.size());
            QStringList form = {name};
            for (const auto &k: f.kids.at(2).kids) {
                form.append(k.text);
            }
            c.forms.insert(name, "(" + form.join(' ') + ")");
        }
    }
    c.defined.remove(QString());

    for (const auto &f: forms) {
        c.expr(f);
    }

    // A number or a symbol as the font of a text, which models write when they did not import a font
    static const QRegularExpression fontRx("\\(img-text(?:\\s+[^\\s()\"']+|\\s+\\((?:[^()]|\\([^()]*\\))*\\)){5}\\s+"
                                           "(-?\\d[\\w.]*|'[\\w-]+|nil)[\\s)]");
    const auto font = fontRx.match(code);
    if (font.hasMatch()) {
        c.issue(code.left(font.capturedStart()).count('\n') + 1, "img-text-font",
                QString("Line %1: `%2` is not a font for `img-text`. The file library has one that is imported at the "
                        "start of the code and then given by its name: `(import \"pkg::font_16_26@://vesc_packages/"
                        "lib_files/files.vescpkg\" 'font)`. Each of its characters is 16 wide and 26 high.")
                .arg(code.left(font.capturedStart()).count('\n') + 1).arg(font.captured(1)), true);
    }

    // A display that the code loads is not started without disp-reset, which models leave out
    static const QRegularExpression loadRx("\\((disp-load-[\\w-]+)");
    const auto load = loadRx.match(code);
    if (load.hasMatch() && !code.contains("(disp-reset")) {
        const int line = code.left(load.capturedStart()).count('\n') + 1;
        c.issue(line, "disp-reset", QString("Line %1: the display is not started. Call `(disp-reset)` once after `%2`.")
                .arg(line).arg(load.captured(1)), true);
    }

    // A file that a package of VESC Tool does not have, such as a font in a size that the model made up. The upload
    // stops at it, and so does a trial run.
    static const QRegularExpression pkgRx("\\(import\\s+\"pkg::([^@\"]+)@(://vesc_packages/[^\"]+)\"");
    auto pkgs = pkgRx.globalMatch(code);
    while (pkgs.hasNext()) {
        const auto m = pkgs.next();
        CodeLoader loader; // Before the file is opened, as it loads the packages
        QFile file(QFileInfo(m.captured(2)).absoluteFilePath());
        QStringList has;
        for (const auto &i: loader.lispUnpackImports(file.open(QIODevice::ReadOnly) ?
                                                     loader.unpackVescPackage(file.readAll()).lispData :
                                                     QByteArray()).second) {
            has.append(i.first);
        }
        if (!has.isEmpty() && !has.contains(m.captured(1))) {
            const int line = code.left(m.capturedStart()).count('\n') + 1;
            c.issue(line, "import " + m.captured(1),
                    QString("Line %1: the package has no file `%2` to import. It has `%3`.")
                    .arg(line).arg(m.captured(1), has.join("`, `")), true);
        }
    }

    // A library among the packages that is used but never started, as small models leave out the lines before the
    // loop of an example
    const QString init = c.index.libraryInit(code, context);
    if (!init.isEmpty()) {
        c.issue(0, "init " + init,
                QString("The code uses a library without calling `%1`, which the library needs once at the start, "
                        "before its other functions. Its arguments are in the documentation of the library.").arg(init),
                true);
    }

    // var only works in a block, with more expressions after it. ok is if n is in such a place.
    std::function<void(const Node&, bool)> vars = [&](const Node &n, bool ok) {
        if (n.type == Node::Quote || n.type == Node::Symbol || n.type == Node::Atom || n.kids.isEmpty()) {
            return;
        }

        const QString h = n.type == Node::List ? n.kids.first().text : QString();
        const int num = n.kids.size();
        if (h == "var" && !ok) {
            c.issue(n.line, "var place " + QString::number(n.start),
                    QString("Line %1: `var` only works inside `{ }` with more expressions after it. Use `def` for a "
                            "global variable.").arg(n.line), true);
        }

        if (n.type == Node::Block || h == "progn" || h == "atomic") {
            for (int i = 0; i < num; i++) {
                vars(n.kids.at(i), i < num - 1 || (ok && h != "atomic"));
            }
        } else if (h == "if") {
            for (int i = 1; i < num; i++) {
                vars(n.kids.at(i), ok && i > 1);
            }
        } else if (h == "cond" || h == "match" || h == "recv" || h == "recv-to" || h == "let") {
            for (int i = 1; i < num; i++) {
                const Node &k = n.kids.at(i);
                if (h == "let" ? i == 1 : (k.type == Node::List && (h == "cond" || i > 1 || h == "recv"))) {
                    for (const auto &kk: k.kids) {
                        // The bindings of let, or the parts of a clause
                        vars(kk, ok && h != "let" && &kk != &k.kids.first());
                    }
                } else {
                    vars(k, ok);
                }
            }
        } else if (h != "defmacro" && h != "macro") {
            for (const auto &k: n.kids) {
                vars(k, false);
            }
        }
    };
    for (const auto &f: forms) {
        vars(f, false);
    }

    // Mistakes that run, but never do what was meant
    QSet<QString> zeros;
    QSet<QString> others;
    std::function<void(const Node&)> findZeros = [&](const Node &n) {
        if (n.type == Node::List && n.kids.size() == 3 &&
                (n.kids.first().text == "def" || n.kids.first().text == "var")) {
            // Another variable can have the same name in another function
            (n.kids.at(2).text == "0" ? zeros : others).insert(n.kids.at(1).text);
        }
        for (const auto &k: n.kids) {
            findZeros(k);
        }
    };
    for (const auto &f: forms) {
        findZeros(f);
    }
    zeros.subtract(others);

    // An endless loop in an endless loop, which then never goes on, or that starts threads all the time
    std::function<bool(const Node&, const QString&)> has = [&](const Node &n, const QString &name) {
        return symbolAt(n, 0) == name || std::any_of(n.kids.begin(), n.kids.end(), [&](const Node &k) {
            return has(k, name); });
    };
    std::function<void(const Node&, bool)> loops = [&](const Node &n, bool in) {
        const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
        if (n.type == Node::Quote || h == "fn" || h == "lambda" || h == "defun" || h == "spawn" || h == "spawn-trap" ||
                h == "trap") {
            in = false;
        }
        bool thread = h == "loopwhile-thd";
        bool endless = isEndless(n, true);
        if (in && endless && !has(n, "break") && !has(n, "return") && !has(n, "exit-ok")) {
            c.issue(n.line, "loop in loop " + QString::number(n.start),
                    QString(thread ? "Line %1: this starts a new thread in every iteration of the endless loop around it. "
                                     "Put it outside of that loop." :
                                     "Line %1: this endless loop is inside another endless loop, which then never "
                                     "continues. Write only what one iteration of the outer loop does, without a loop.")
                    .arg(n.line), true);
        }
        for (const auto &k: n.kids) {
            // Something decides if and when it is started when it is in an if
            loops(k, (in || endless) && h != "if" && h != "cond" && h != "match" && h != "recv");
        }
    };
    for (const auto &f: forms) {
        loops(f, false);
    }

    // What holds a time from systime, which counts ticks. Twice, for those that get it from another variable.
    QSet<QString> times;
    auto isTime = [&times](const Node &n) {
        return (n.type == Node::Symbol && times.contains(n.text)) || (n.type == Node::List && symbolAt(n, 0) == "systime");
    };
    std::function<void(const Node&)> findTimes = [&](const Node &n) {
        const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
        if (n.kids.size() == 3 && (h == "def" || h == "var" || h == "setq") && isTime(n.kids.at(2))) {
            times.insert(n.kids.at(1).text);
        }
        for (const auto &k: n.kids) {
            findTimes(k);
        }
    };
    for (int i = 0; i < 2; i++) {
        for (const auto &f: forms) {
            findTimes(f);
        }
    }
    times.remove(QString());

    std::function<void(const Node&)> meant = [&](const Node &n) {
        if (n.type == Node::Quote) {
            return;
        }
        if (n.type == Node::List && n.kids.size() > 1) {
            const QString &h = n.kids.first().text;
            const Node &a = n.kids.at(1);
            // The difference of two times compared with a small number, which is meant as seconds
            if ((h == "<" || h == ">" || h == "<=" || h == ">=") && n.kids.size() == 3) {
                for (int i = 1; i <= 2; i++) {
                    const Node &d = n.kids.at(i);
                    const Node &num = n.kids.at(3 - i);
                    bool isNum = false;
                    const double limit = num.text.toDouble(&isNum);
                    if (d.type == Node::List && d.kids.size() == 3 && symbolAt(d, 0) == "-" && isTime(d.kids.at(1)) &&
                            isTime(d.kids.at(2)) && num.type == Node::Atom && isNum && limit > 0.0 && limit < 100.0) {
                        c.issue(n.line, "ticks " + QString::number(n.start),
                                QString("Line %1: `%2` is in the ticks of systime and not in seconds. "
                                        "Use `(secs-since %3)`.")
                                .arg(n.line).arg(textOf(code, d).simplified(),
                                                 textOf(code, d.kids.at(2))), true);
                    }
                }
            }
            for (int i = 2; h == "if" && i < n.kids.size(); i++) {
                const Node &k = n.kids.at(i);
                if (k.type == Node::List && !k.kids.isEmpty() && k.kids.first().text == "t") {
                    c.issue(k.line, "call t " + QString::number(k.start),
                            QString("Line %1: `(t ...)` calls t as a function. Only `cond` has clauses like this, `if` "
                                    "takes the else-expression directly.").arg(k.line), true);
                }
            }
            if (h == "setq" && a.type == Node::List) {
                c.issue(n.line, "setq list " + QString::number(n.start),
                        QString("Line %1: the first argument of `setq` is the name of a variable. To only call a "
                                "function, leave out `setq`.").arg(n.line), true);
            }
            if (h == "setq" && n.kids.size() == 3 && a.type == Node::Symbol && n.kids.at(2).type == Node::Symbol &&
                    a.text == n.kids.at(2).text) {
                c.issue(n.line, "setq self " + a.text,
                        QString("Line %1: `%2` is set to itself. Two different values need two names, such as `%2` and "
                                "`%2-last`.").arg(n.line).arg(a.text), true);
            }
            bool isSize = false;
            if (h == "loopwhile-thd" && a.type == Node::Atom && a.text.toDouble(&isSize) < 20.0 && isSize) {
                c.issue(n.line, "thd stack " + QString::number(n.start),
                        QString("Line %1: the first argument of `loopwhile-thd` is the size of the stack, such as 150, "
                                "not a time. The time goes to `sleep` in the loop.").arg(n.line), true);
            }

            QSet<QString> used;
            QSet<QString> negated;
            for (int i = 1; i < n.kids.size(); i++) {
                const Node &k = n.kids.at(i);
                if (k.type == Node::Symbol) {
                    used.insert(k.text);
                } else if (k.type == Node::List && k.kids.size() == 2 && k.kids.first().text == "not") {
                    negated.insert(k.kids.at(1).text);
                }
            }
            if (h == "and" && used.intersects(negated)) {
                QString v = *(used & negated).constBegin();
                c.issue(n.line, "and not " + v,
                        QString("Line %1: `%2` and `(not %2)` are never true at the same time. Two different values "
                                "need two names, such as `%2` and `%2-last`.").arg(n.line).arg(v), true);
            }

            bool condition = h == "not" || h == "and" || h == "or" || h == "if";
            for (int i = 1; condition && i < (h == "if" ? 2 : n.kids.size()); i++) {
                const Node &k = n.kids.at(i);
                if (k.type == Node::Symbol && zeros.contains(k.text)) {
                    c.issue(n.line, "zero " + k.text,
                            QString("Line %1: `%2` starts as 0, which counts as true here. Only nil is false, so use nil "
                                    "and t for flags.").arg(n.line).arg(k.text), true);
                }
            }
        }
        for (const auto &k: n.kids) {
            meant(k);
        }
    };
    for (const auto &f: forms) {
        meant(f);
    }

    // Flags that start as nil and are cleared, but never set to anything else. Those that are only nil can be
    // settings that are changed by hand.
    QSet<QString> cleared;
    QHash<QString, int> flags; // Name and line
    QSet<QString> set;
    std::function<void(const Node&)> findFlags = [&](const Node &n) {
        if ((n.type == Node::List || n.type == Node::Quote) && n.kids.size() > 0) {
            const QString h = n.type == Node::List ? n.kids.first().text : QString();
            if ((h == "def" || h == "var" || h == "setq" || h == "define") && n.kids.size() > 2) {
                const QString &name = n.kids.at(1).text;
                if (n.kids.at(2).text != "nil") {
                    set.insert(name);
                } else if (h == "setq") {
                    cleared.insert(name);
                } else if (!flags.contains(name)) {
                    flags.insert(name, n.line);
                }
            } else if (n.type == Node::Quote || h == "let" || h == "defun" || h == "fn" || h == "lambda" ||
                       h == "loopforeach" || h == "looprange" || h == "loopfor" || h == "match" || h == "recv" ||
                       h == "recv-to" || h == "defmacro" || h == "macro") {
                // Names that get a value in another way
                std::function<void(const Node&)> names = [&](const Node &m) {
                    if (m.type == Node::Symbol && (n.type == Node::Quote || m.start < n.kids.last().start)) {
                        set.insert(m.text);
                    }
                    for (const auto &k: m.kids) {
                        names(k);
                    }
                };
                if (n.type == Node::Quote) {
                    names(n);
                } else {
                    // Only the parts before the body
                    for (int i = 1; i < qMin(3, int(n.kids.size())); i++) {
                        if (n.kids.at(i).type == Node::List || n.kids.at(i).type == Node::Symbol) {
                            if (i + 1 < n.kids.size()) {
                                names(n.kids.at(i));
                            }
                        }
                    }
                }
            }
        }
        for (const auto &k: n.kids) {
            findFlags(k);
        }
    };
    for (const auto &f: forms) {
        findFlags(f);
    }
    std::function<void(const Node&)> useFlags = [&](const Node &n) {
        if (n.type == Node::Quote) {
            return;
        }
        if (n.type == Node::List && n.kids.size() > 1) {
            const QString &h = n.kids.first().text;
            bool condition = h == "not" || h == "and" || h == "or" || h == "if";
            for (int i = 1; condition && i < (h == "if" ? 2 : n.kids.size()); i++) {
                const Node &k = n.kids.at(i);
                if (k.type == Node::Symbol && flags.contains(k.text) && cleared.contains(k.text) &&
                        !set.contains(k.text)) {
                    c.issue(n.line, "never set " + k.text,
                            QString("Line %1: `%2` is always nil here, as nothing sets it to t. Set it with "
                                    "`(setq %2 t)` where that happens.").arg(n.line).arg(k.text), true);
                }
            }
        }
        for (const auto &k: n.kids) {
            useFlags(k);
        }
    };
    for (const auto &f: forms) {
        useFlags(f);
    }

    // Functions are variables too, so assigning to one with the same name removes the function
    QSet<QString> functions;
    for (const auto &f: forms) {
        if (f.type == Node::List && f.kids.size() > 1 && f.kids.first().text == "defun") {
            functions.insert(f.kids.at(1).text);
        }
    }
    // Not those that also are the name of a local variable
    std::function<void(const Node&)> locals = [&](const Node &n) {
        if (n.type == Node::List && n.kids.size() > 1 && n.kids.first().text == "var") {
            functions.remove(n.kids.at(1).text);
        }
        for (const auto &k: n.kids) {
            locals(k);
        }
    };
    for (const auto &f: forms) {
        locals(f);
    }
    std::function<void(const Node&)> assigned = [&](const Node &n) {
        if (n.type == Node::List && n.kids.size() > 1 && functions.contains(n.kids.at(1).text)) {
            const QString &h = n.kids.first().text;
            if (h == "def" || h == "define" || h == "setq" || h == "set") {
                c.issue(n.line, "overwrite " + n.kids.at(1).text,
                        QString("Line %1: `%2` is also the name of a function, which this overwrites. Give the "
                                "variable another name.").arg(n.line).arg(n.kids.at(1).text), true);
            }
        }
        for (const auto &k: n.kids) {
            assigned(k);
        }
    };
    for (const auto &f: forms) {
        assigned(f);
    }

    QVector<Binding> bindings;
    for (const auto &f: forms) {
        findBindings(f, nullptr, bindings);
    }
    for (const auto &b: bindings) {
        if (isReserved(b.name, platform, firmware) && !(b.function && b.guarded)) {
            c.issue(b.line, "reserved " + b.name,
                    QString("Line %1: `%2` is %3, so it cannot be the name of a %4. Use another name, such as `%2-value`.")
                    .arg(b.line).arg(b.name, b.name == "t" ? "true in LispBM" : (b.name == "nil" ? "false in LispBM" :
                                                                                         "a function of LispBM"),
                                     b.function ? "function" : "variable"), true);
        }
    }

    // A local variable that is used where it does not exist, such as that of another function or of a let that has
    // ended. Not with macros, which can give names in ways that are not known here.
    QSet<QString> elsewhere;
    bool native = false;
    for (const auto &f: contextForms) {
        collect(f, elsewhere, native);
    }
    QHash<QString, int> localLines; // Name and the line that makes it
    for (const auto &b: bindings) {
        if (!b.assigns && !localLines.contains(b.name) && !elsewhere.contains(b.name) && !c.index.isKnown(b.name)) {
            localLines.insert(b.name, b.line);
        }
    }
    for (const auto &b: bindings) {
        if (!b.assigns && b.from == 0 && b.to == INT_MAX) {
            localLines.remove(b.name);
        }
    }
    bool macros = false;
    for (const auto &f: forms + contextForms) {
        macros = macros || has(f, "defmacro") || has(f, "macro");
    }
    const Node *top = nullptr;
    std::function<void(const Node&)> scopes = [&](const Node &n) {
        const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
        // What is not known can be a macro of another file that gives names, such as (with-file (f name) ...)
        if (n.type == Node::Quote || (!h.isEmpty() && !c.isBound(h))) {
            return;
        }
        const int clauses = h == "recv" ? 1 : (h == "match" || h == "recv-to" ? 2 : INT_MAX);
        for (int i = 0; i < n.kids.size(); i++) {
            const Node &k = n.kids.at(i);
            if (k.type == Node::Symbol && !(n.type == Node::List && i == 0) && localLines.contains(k.text) &&
                    std::none_of(bindings.begin(), bindings.end(), [&k](const Binding &b) {
                                 return !b.assigns && b.name == k.text && b.from <= k.start && k.start < b.to; })) {
                // In another function it can also be a global of a file that loads this one, which is not known here
                const Binding *same = nullptr;
                for (const auto &b: bindings) {
                    if (!same && !b.assigns && b.name == k.text && top->start <= b.start && b.start < top->end) {
                        same = &b;
                    }
                }
                c.issue(k.line, "scope " + k.text,
                        QString("Line %1: `%2` is a local variable of line %3, which does not exist here. Use what this "
                                "place has, or make it a global with `def`.").arg(k.line).arg(k.text)
                        .arg(same ? same->line : localLines.value(k.text)), same);
            } else if (i >= clauses && k.type == Node::List) {
                // The pattern of a clause is not evaluated
                for (int j = 1; j < k.kids.size(); j++) {
                    scopes(k.kids.at(j));
                }
            } else {
                scopes(k);
            }
        }
    };
    for (const auto &f: forms) {
        top = &f;
        if (!macros) {
            scopes(f);
        }
    }

    // Arithmetic with a result that nothing uses, as in (if (> x 180) (- x 360)), which was meant to change x
    std::function<bool(const Node&)> isPure = [&](const Node &n) {
        static const QSet<QString> ops = {"+", "-", "*", "/", "mod", "<", ">", "<=", ">=", "=", "!=", "eq", "not-eq",
                                          "not", "and", "or", "abs", "min", "max", "sqrt", "pow", "floor", "ceil",
                                          "round", "to-i", "to-i32", "to-u32", "to-float", "to-byte"};
        return n.type == Node::Atom || n.type == Node::Symbol ||
                (n.type == Node::List && ops.contains(symbolAt(n, 0)) && !c.defined.contains(symbolAt(n, 0)) &&
                 std::all_of(n.kids.begin() + 1, n.kids.end(), isPure));
    };
    // used is if something takes the value of n
    std::function<void(const Node&, bool)> values = [&](const Node &n, bool used) {
        if (n.type == Node::Quote || n.kids.isEmpty()) {
            return;
        }

        const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
        const int num = n.kids.size();
        if (n.type == Node::List && !used && isPure(n)) {
            const QString text = textOf(code, n).simplified();
            const Node &a = n.kids.value(1);
            const bool changes = (h == "+" || h == "-" || h == "*" || h == "/") && a.type == Node::Symbol;
            c.issue(n.line, "unused " + QString::number(n.start),
                    QString("Line %1: nothing uses the result of `%2`, so this does nothing.").arg(n.line).arg(text) +
                    (changes ? QString(" To change `%1`, write `(setq %1 %2)`.").arg(a.text, text) : QString()), true);
            return;
        }

        // The index of the first expression of a body, of which only the last one gives the value
        int body = bodyIndex(n);
        if (n.type == Node::Block) {
            body = 0;
        } else if (h == "progn" || h == "atomic") {
            body = 1;
        } else if (body == 0) {
            body = INT_MAX;
        }
        for (int i = 0; i < num; i++) {
            const Node &k = n.kids.at(i);
            if (h == "cond" && i > 0 && k.type == Node::List) {
                for (int j = 0; j < k.kids.size(); j++) {
                    values(k.kids.at(j), j == 0 || (used && j == k.kids.size() - 1));
                }
            } else if (h == "if" && i > 1) {
                values(k, used);
            } else {
                // What a function gives is used where it is called. A loop gives what its last round gave.
                values(k, i < body || (i == num - 1 && (used || h == "defun" || h == "defunret" || h == "fn" ||
                                                        h == "lambda")));
            }
        }
    };
    for (const auto &f: forms) {
        // Nothing takes the value of a loop at the top level
        values(f, !symbolAt(f, 0).startsWith("loop"));
    }

    // A value that is moved to the flash memory to keep it without power, which that does not do
    QHash<QString, int> changed; // Name and line
    std::function<void(const Node&)> findChanged = [&](const Node &n) {
        if (n.type == Node::List && symbolAt(n, 0) == "setq" && !changed.contains(symbolAt(n, 1))) {
            changed.insert(symbolAt(n, 1), n.line);
        }
        for (const auto &k: n.kids) {
            findChanged(k);
        }
    };
    std::function<void(const Node&)> constants = [&](const Node &n) {
        if (n.type == Node::Quote) {
            return;
        }
        for (int i = 1; n.type == Node::List && symbolAt(n, 0) == "move-to-flash" && i < n.kids.size(); i++) {
            const QString name = symbolAt(n, i);
            if (changed.contains(name)) {
                c.issue(n.line, "flash " + name,
                        QString("Line %1: `move-to-flash` does not keep `%2` while the power is off. It only moves the "
                                "value that `%2` has then out of the heap, and line %3 gives it a new one. To keep a "
                                "value, store it with `(eeprom-store-i 0 %2)` when it changes and read it at the start "
                                "with `(eeprom-read-i 0)`, which gives nil when nothing was stored.")
                        .arg(n.line).arg(name).arg(changed.value(name)), true);
            }
        }
        for (const auto &k: n.kids) {
            constants(k);
        }
    };
    for (const auto &f: forms) {
        findChanged(f);
    }
    changed.remove(QString());
    // Not what is also the name of a local variable, as then it is not known which of them is set
    for (const auto &b: bindings) {
        if (b.from != 0 || b.to != INT_MAX) {
            changed.remove(b.name);
        }
    }
    for (const auto &f: forms) {
        constants(f);
    }

    // Code below an endless loop at the top level never runs, as the file is run from its top
    for (int i = 0; i + 1 < forms.size(); i++) {
        const Node &f = forms.at(i);
        if (isEndless(f) && !has(f, "break") && !has(f, "return") && !has(f, "exit-ok")) {
            c.issue(forms.at(i + 1).line, "after loop " + QString::number(f.line),
                    QString("Line %1: this and all below it never runs, as the loop at line %2 above it never ends. Move it "
                            "above that loop, or run that loop in a thread of its own with `(loopwhile-thd 150 t ...`.")
                    .arg(forms.at(i + 1).line).arg(f.line), true);
            break;
        }
    }

    // A division of two whole numbers leaves out what is after the point, so (/ 1 50) is 0, which is not meant. Other
    // results can be, such as a number of pixels. Globals count when they have one whole number all the time.
    QHash<QString, qint64> whole;
    for (const auto &f: forms) {
        const QString name = symbolAt(f, 1);
        bool isInt = false;
        const qint64 value = f.kids.size() == 3 ? f.kids.at(2).text.toLongLong(&isInt) : 0;
        const auto named = std::count_if(bindings.begin(), bindings.end(), [&name](const Binding &b) {
            return b.name == name; });
        if ((symbolAt(f, 0) == "def" || symbolAt(f, 0) == "define") && isInt && named == 1 && !changed.contains(name)) {
            whole.insert(name, value);
        }
    }
    std::function<void(const Node&)> divisions = [&](const Node &n) {
        if (n.type == Node::Quote) {
            return;
        }
        if (n.type == Node::List && n.kids.size() == 3 && symbolAt(n, 0) == "/") {
            qint64 v[2] = {0, 0};
            bool isInt[2] = {false, false};
            for (int i = 0; i < 2; i++) {
                const Node &k = n.kids.at(i + 1);
                v[i] = k.kids.isEmpty() ? k.text.toLongLong(&isInt[i]) : 0;
                if (!isInt[i] && whole.contains(k.text)) {
                    v[i] = whole.value(k.text);
                    isInt[i] = true;
                }
            }
            if (isInt[0] && isInt[1] && v[0] != 0 && v[1] != 0 && v[0] / v[1] == 0) {
                const QString a = n.kids.at(1).text;
                const QString b = n.kids.at(2).text;
                c.issue(n.line, "division " + QString::number(n.start),
                        QString("Line %1: `(/ %2 %3)` divides two whole numbers, which gives 0 in LispBM and not %4. "
                                "Write `%5`.")
                        .arg(n.line).arg(a, b).arg(double(v[0]) / double(v[1]), 0, 'g', 3)
                        .arg(whole.contains(a) ? (whole.contains(b) ? QString("(/ (to-float %1) %2)").arg(a, b) :
                                                                     QString("(/ %1 %2.0)").arg(a, b)) :
                                                 QString("(/ %1.0 %2)").arg(a, b)), true);
            }
        }
        // Text that is merged with a number, which stops the code with a type error
        static const QSet<QString> math = {"+", "-", "*", "/", "mod", "abs", "sqrt", "to-i", "to-i32", "to-u", "to-u32",
                                           "to-float", "round", "floor", "ceil", "secs-since", "systime", "length"};
        for (int i = 1; n.type == Node::List && symbolAt(n, 0) == "str-merge" && i < n.kids.size(); i++) {
            const Node &k = n.kids.at(i);
            const QString h = k.type == Node::List ? symbolAt(k, 0) : QString();
            bool isNum = false;
            k.text.toDouble(&isNum);
            if ((k.kids.isEmpty() && isNum) || math.contains(h) ||
                    ((h.startsWith("get-") || h.startsWith("canget-")) && LispAiIndex::instance().function(h))) {
                const QString arg = textOf(code, k).simplified();
                c.issue(k.line, "merge " + QString::number(k.start),
                        QString("Line %1: `str-merge` only takes text, and `%2` is a number. Write `(to-str %2)`, or "
                                "`(str-from-n %2 \"%.1f\")` for one decimal.").arg(k.line).arg(arg), true);
            }
        }
        // The status messages have the numbers 1 to 6, and another one stops the code with an error
        if (n.type == Node::List && symbolAt(n, 0) == "can-msg-age" && n.kids.size() == 3) {
            bool isNum = false;
            const int msg = n.kids.at(2).text.toInt(&isNum);
            if (n.kids.at(2).kids.isEmpty() && isNum && (msg < 1 || msg > 6)) {
                c.issue(n.line, "msg age " + QString::number(n.start),
                        QString("Line %1: the second argument of `can-msg-age` is the number of the status message, "
                                "which is 1 to 6. Message 1 has the RPM, the current and the duty cycle, so write "
                                "`(can-msg-age %2 1)`.")
                        .arg(n.line).arg(textOf(code, n.kids.at(1))), true);
            }
        }
        // A pin of a motor controller is one of a few names, and a made-up one stops the code with an error. On
        // VESC Express a pin is its number.
        if (n.type == Node::List && n.kids.size() >= 2 && c.platform != "Express" &&
                QStringList({"gpio-configure", "gpio-write", "gpio-read"}).contains(symbolAt(n, 0))) {
            const Node &pin = n.kids.at(1);
            const QString name = pin.type == Node::Quote && pin.text == "'" && pin.kids.size() == 1 &&
                    pin.kids.first().type == Node::Symbol ? pin.kids.first().text : QString();
            if (!name.isEmpty() && !LispAiIndex::instance().isPin(name)) {
                c.issue(n.line, "pin " + name,
                        QString("Line %1: `'%2` is not a pin. The pins of a VESC motor controller are 'pin-rx, 'pin-tx, "
                                "'pin-swdio, 'pin-swclk, 'pin-hall1, 'pin-hall2, 'pin-hall3, 'pin-adc1, 'pin-adc2 and "
                                "'pin-ppm.").arg(n.line).arg(name), true);
            }
        }
        for (const auto &k: n.kids) {
            divisions(k);
        }
    };
    for (const auto &f: forms) {
        divisions(f);
    }

    std::stable_sort(c.issues.begin(), c.issues.end(), [](const Issue &a, const Issue &b) {
        return a.error > b.error || (a.error == b.error && a.line < b.line);
    });
    return c.issues;
}

namespace {

// The fixes are for LispBM, and would change the C in a block of the code as if it was that
bool hasCBlock(const QString &code)
{
    return code.contains("@VESC_C_BEGIN");
}

void findBodies(const Node &n, QMap<int, QString> &inserts, QMap<int, int> &removes, bool &sleeps)
{
    if (n.type == Node::Quote) {
        return;
    }

    // else is not a word of LispBM: the third expression of if is what it does otherwise, and cond has t for that
    const QString head = n.type == Node::List ? symbolAt(n, 0) : QString();
    if (head == "if" && n.kids.size() == 5 && n.kids.at(3).text == "else" && n.kids.at(3).type == Node::Symbol) {
        removes.insert(n.kids.at(3).start, n.kids.at(4).start - n.kids.at(3).start);
    }
    for (int i = 1; head == "cond" && i < n.kids.size(); i++) {
        const Node &k = n.kids.at(i);
        if (k.type == Node::List && k.kids.size() > 1 && k.kids.first().type == Node::Symbol &&
                (k.kids.first().text == "else" || k.kids.first().text == "otherwise")) {
            removes.insert(k.kids.first().start, k.kids.first().end - k.kids.first().start);
            inserts.insert(k.kids.first().start, "t");
        }
    }

    // recv waits for the next event by itself. With a sleep after it in the loop the events wait in a queue, and what
    // they say arrives late or not at all. Models add it as every loop has to sleep.
    const int first = head == "loopwhile" || head == "loopwhile-thd" ? bodyIndex(n) : 0;
    if (first > 0 && n.kids.size() > first) {
        const Node &body = n.kids.at(first);
        const bool block = n.kids.size() == first + 1 && (body.type == Node::Block || symbolAt(body, 0) == "progn");
        const QVector<Node> &steps = block ? body.kids : n.kids;
        const int from = block ? (body.type == Node::Block ? 0 : 1) : first;
        bool waits = false;
        for (int i = from; i < steps.size(); i++) {
            waits = waits || (steps.at(i).type == Node::List && symbolAt(steps.at(i), 0) == "recv");
        }
        // With what is before it on its line, or the line break after the step before would stay
        for (int i = from + 1; waits && i < steps.size(); i++) {
            if (steps.at(i).type == Node::List && symbolAt(steps.at(i), 0) == "sleep") {
                removes.insert(steps.at(i - 1).end, steps.at(i).end - steps.at(i - 1).end);
                sleeps = true;
            }
        }
    }

    auto wrap = [&inserts](const Node &form, int body) {
        if (body > 0 && form.kids.size() > body + 1) {
            inserts.insert(form.kids.at(body).start, "{");
            inserts.insert(form.kids.last().end, "}");
        }
    };

    wrap(n, bodyIndex(n));
    if (n.type == Node::List && !n.kids.isEmpty() && n.kids.first().text == "cond") {
        for (const auto &k: n.kids.mid(1)) {
            wrap(k, k.type == Node::List ? 1 : 0);
        }
    }
    for (const auto &k: n.kids) {
        findBodies(k, inserts, removes, sleeps);
    }
}

// How badly the brackets of code match, 100 for each that has no partner, and how badly the nesting that they give
// fits the indentation. ends gets the closing brackets at the end of each line, as start and length.
double bracketCost(const QString &code, QVector<QPair<int, int>> *ends)
{
    struct Opener {
        QChar close;
        int column;
        int indent; // Of the line that it is on
        bool hanging; // Ends its line
        int childIndent; // Of the first line inside
    };

    QVector<Opener> stack;
    double cost = 0.0;
    bool inString = false;
    int pos = 0;

    while (pos <= code.size()) {
        int end = code.indexOf('\n', pos);
        end = end < 0 ? code.size() : end;
        int indent = 0;
        while (!inString && pos < end && code.at(pos).isSpace()) {
            indent += code.at(pos++) == '\t' ? 4 : 1;
        }

        bool lineStart = !inString;
        int column = indent;
        int runStart = -1;
        int codeEnd = -1;
        for (; pos < end; pos++, column++) {
            QChar c = code.at(pos);
            if (inString) {
                if (c == '\\') {
                    pos++;
                } else if (c == '"') {
                    inString = false;
                }
                runStart = -1;
                codeEnd = pos + 1;
                continue;
            }
            if (c == ';') {
                break;
            }
            if (c.isSpace()) {
                continue;
            }

            if (c == ')' || c == ']' || c == '}') {
                int match = stack.size() - 1;
                while (match >= 0 && stack.at(match).close != c) {
                    match--;
                }
                if (match < 0) {
                    cost += 100.0;
                } else {
                    cost += 100.0 * (stack.size() - 1 - match);
                    if (lineStart && stack.at(match).indent != indent) {
                        cost += 1.0;
                    } else if (!lineStart && c == '}' && stack.at(match).hanging && stack.at(match).indent != indent) {
                        cost += 0.5;
                    }
                    stack.resize(match);
                }
                runStart = runStart < 0 ? pos : runStart;
                codeEnd = pos + 1;
                continue;
            }

            if (lineStart) {
                if (stack.isEmpty()) {
                    // Blocks belong to a function or a condition, rarely to nothing
                    cost += indent != 0 ? 1.0 : (c == '{' ? 0.5 : 0.0);
                } else {
                    auto &top = stack.last();
                    // A block can start below its function or condition with the same indentation
                    if (indent < top.indent || (indent == top.indent && c != '{')) {
                        cost += 1.0;
                    } else if (!top.hanging && top.childIndent < 0 && indent <= top.column && c != '{') {
                        cost += 0.5;
                    }
                    if (top.childIndent < 0) {
                        top.childIndent = indent;
                    } else if (top.childIndent != indent && c != '{') {
                        cost += 1.0;
                    }
                }
                lineStart = false;
            }

            if (c == '\\' && pos + 2 < end && code.at(pos + 1) == '#') {
                pos += code.at(pos + 2) == '\\' ? 3 : 2;
            } else if (c == '"') {
                inString = true;
            } else if (c == '(' || c == '[' || c == '{') {
                // Also with one symbol after it, such as progn, cond or list
                static const QRegularExpression inside("[\\s()\\[\\]{}]");
                QString rest = code.mid(pos + 1, end - pos - 1).section(';', 0, 0).trimmed();
                stack.append({c == '(' ? QChar(')') : (c == '[' ? QChar(']') : QChar('}')), column, indent,
                              !rest.contains(inside), -1});
            }
            runStart = -1;
            codeEnd = pos + 1;
        }

        if (ends && codeEnd >= 0 && !inString) {
            ends->append({runStart < 0 ? codeEnd : runStart, runStart < 0 ? 0 : codeEnd - runStart});
        }
        pos = end + 1;
    }

    return cost + 100.0 * stack.size() + (inString ? 1000.0 : 0.0);
}

}

QString LispAiCheck::fixBrackets(const QString &code)
{
    if (code.size() > 20000) {
        return QString();
    }

    QString best = code;
    double bestCost = bracketCost(code, nullptr);

    // One bracket more or less at the end of a line at a time, as that is where they go wrong
    for (int i = 0; i < 20 && bestCost >= 100.0; i++) {
        QVector<QPair<int, int>> ends;
        bracketCost(best, &ends);
        QString next;
        double nextCost = bestCost;
        for (const auto &e: ends) {
            for (int k = 0; k <= e.second; k++) {
                int at = e.first + k;
                // An empty list stays one, and a block that starts at the end of a line is not closed there
                if (at > 0 && QString("([{").contains(best.at(at - 1))) {
                    continue;
                }
                QStringList tries;
                for (QChar c: {QChar(')'), QChar('}')}) {
                    tries.append(QString(best).insert(at, c));
                }
                if (k < e.second) {
                    tries.append(QString(best).remove(at, 1));
                }
                for (const auto &t: tries) {
                    double c = bracketCost(t, nullptr);
                    // The last one of those that fit as well, as brackets are lost at the end of forms
                    if (c < bestCost && c <= nextCost) {
                        nextCost = c;
                        next = t;
                    }
                }
            }
        }
        if (next.isEmpty()) {
            break;
        }
        best = next;
        bestCost = nextCost;
    }

    return bestCost < 100.0 && LispBytecode::compile(best, "assistant").error.isEmpty() ? best : QString();
}

namespace {
QVector<QPair<QString, QString>> helperFunctions();
bool drawsOnDisplay(const QString &request);
bool recipeHasSymbol(const QString &name);
}

bool LispAiCheck::isSyntaxError(const QList<Issue> &issues)
{
    return std::any_of(issues.begin(), issues.end(), [](const Issue &i) { return i.text.startsWith("Syntax error"); });
}

bool LispAiCheck::hasErrors(const QList<Issue> &issues)
{
    return std::any_of(issues.begin(), issues.end(), [](const Issue &i) { return i.error; });
}

QString LispAiCheck::fixBodies(const QString &code, bool *sleeps)
{
    QMap<int, QString> inserts;
    QMap<int, int> removes;
    bool found = false;
    for (const auto &f: hasCBlock(code) ? QVector<Node>() : Reader(code).readAll()) {
        findBodies(f, inserts, removes, found);
    }
    if (sleeps) {
        *sleeps = found;
    }

    // From the end, so that the places before stay where they are
    QString res = code;
    QList<int> keys = inserts.keys() + removes.keys();
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    for (int i = keys.size() - 1; i >= 0; i--) {
        res.replace(keys.at(i), removes.value(keys.at(i)), inserts.value(keys.at(i)));
    }
    return res;
}

QString LispAiCheck::fixNames(const QString &code, const QString &platform, const QString &firmware, QStringList *renamed)
{
    const auto forms = hasCBlock(code) ? QVector<Node>() : Reader(code).readAll();
    QVector<Binding> bindings;
    for (const auto &f: forms) {
        findBindings(f, nullptr, bindings);
    }

    const QStringList used = LispAiIndex::symbols(code);
    QHash<QString, QString> names;
    QSet<QString> functions;
    QSet<int> places;
    for (const auto &b: bindings) {
        if (!isReserved(b.name, platform, firmware) || b.name == "nil" || (b.function && b.guarded) || b.assigns) {
            continue;
        }
        places.insert(b.start);
        if (b.function) {
            functions.insert(b.name);
        }
        if (!names.contains(b.name)) {
            int num = 2;
            while (used.contains(b.name + QString::number(num)) ||
                   LispAiIndex::instance().isKnown(b.name + QString::number(num))) {
                num++;
            }
            names.insert(b.name, b.name + QString::number(num));
            if (renamed) {
                renamed->append(b.name);
            }
        }
    }
    if (names.isEmpty()) {
        return code;
    }

    // The name where it is defined and where it is used. At the start of a list it is a call of the function that has
    // the name, unless the code made a function with it. t is also true, so only where a variable with that name is,
    // and not as the condition of a loop.
    QMap<int, int> found; // Start and length
    std::function<void(const Node&, const Node*, int)> find = [&](const Node &n, const Node *parent, int ind) {
        if (n.type == Node::Quote && n.text == "'") {
            return;
        }
        if (n.type == Node::Symbol && names.contains(n.text)) {
            const QString h = parent && parent->type == Node::List ? symbolAt(*parent, 0) : QString();
            bool is = functions.contains(n.text) || !(parent && parent->type == Node::List && ind == 0);
            if (is && n.text == "t") {
                is = !(h == "loopwhile" && ind == 1) && !(h == "loopwhile-thd" && ind == 2) &&
                        std::any_of(bindings.begin(), bindings.end(), [&n](const Binding &b) {
                    return !b.assigns && b.name == "t" && b.from <= n.start && n.start < b.to; });
            }
            if (is || places.contains(n.start)) {
                found.insert(n.start, n.end - n.start);
            }
        }
        for (int i = 0; i < n.kids.size(); i++) {
            find(n.kids.at(i), &n, i);
        }
    };
    for (const auto &f: forms) {
        find(f, nullptr, 0);
    }

    QString res = code;
    const auto starts = found.keys();
    for (int i = starts.size() - 1; i >= 0; i--) {
        const int start = starts.at(i);
        res.replace(start, found.value(start), names.value(code.mid(start, found.value(start)).toLower()));
    }
    return res;
}

QString LispAiCheck::fixCalls(const QString &code, const QString &context, QStringList *added, const QString &shown)
{
    // What LispBM does not have and models use all the time, with the arguments in the order that they give them
    QVector<QPair<QString, QString>> helpers = {
        {"min", "(defun min (a b) (if (< a b) a b))"},
        {"max", "(defun max (a b) (if (> a b) a b))"},
        {"clamp", "(defun clamp (x lo hi) (if (< x lo) lo (if (> x hi) hi x)))"}};
    // And the helper functions that the model was shown, which it then calls as if LispBM had them
    for (const auto &h: helperFunctions()) {
        if (shown.contains(h.second) && h.first != "clamp") {
            helpers.append(h);
        }
    }
    static const QRegularExpression nameRx("^[a-z][a-z0-9-]*$");

    const auto forms = hasCBlock(code) ? QVector<Node>() : Reader(code).readAll();
    QSet<QString> defined;
    bool native = false;
    for (const auto &f: forms + Reader(context).readAll()) {
        collect(f, defined, native);
    }

    QMap<int, QPair<int, QString>> renames; // Start, length and the name that LispBM has
    QHash<QString, int> calls; // Name and number of arguments, -1 when they differ
    std::function<void(const Node&)> find = [&](const Node &n) {
        if (n.type == Node::Quote && n.text == "'") {
            return;
        }
        if (n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol) {
            const Node &h = n.kids.first();
            const QString other = Checker::otherName(h.text);
            if (!defined.contains(h.text) && !LispAiIndex::instance().isKnown(h.text)) {
                // Not random, which takes the range where rand takes the seed
                if (nameRx.match(other).hasMatch() && h.text != "random") {
                    renames.insert(h.start, {int(h.end - h.start), other});
                } else {
                    const int num = n.kids.size() - 1;
                    calls.insert(h.text, calls.value(h.text, num) == num ? num : -1);
                }
            }
        }
        for (const auto &k: n.kids) {
            find(k);
        }
    };
    for (const auto &f: forms) {
        find(f);
    }

    QString res = code;
    const auto starts = renames.keys();
    for (int i = starts.size() - 1; i >= 0; i--) {
        res.replace(starts.at(i), renames.value(starts.at(i)).first, renames.value(starts.at(i)).second);
    }
    QString defs;
    for (const auto &h: helpers) {
        // Only when the calls fit the definition
        if (calls.value(h.first) == h.second.section('(', 2, 2).section(')', 0, 0).split(' ').size()) {
            defs += h.second + "\n";
            if (added) {
                added->append(h.first);
            }
        }
    }
    return defs.isEmpty() ? res : defs + "\n" + res;
}

bool LispAiCheck::needsContext(const QString &code, const QString &context)
{
    QSet<QString> own, other;
    bool nativeLib = false;
    for (const auto &f: Reader(code).readAll()) {
        collect(f, own, nativeLib);
    }
    for (const auto &f: Reader(context).readAll()) {
        collect(f, other, nativeLib);
    }
    for (const auto &s: LispAiIndex::symbols(code)) {
        if (other.contains(s) && !own.contains(s) && !LispAiIndex::instance().isKnown(s)) {
            return true;
        }
    }
    return false;
}

QString LispAiCheck::repairRequest(const QList<Issue> &issues)
{
    QString res = "I checked your code with the LispBM compiler and the VESC documentation and found these "
                  "problems:\n\n";
    // Not the warnings and the notes about what VESC Tool changed itself, as a small model changes code for them too
    for (const auto &i: issues) {
        if (i.error) {
            res += "- " + i.text + "\n";
        }
    }
    res += "\nChange only what these problems need and give the complete corrected code in one ```lisp block. Do "
           "not use functions that are not in the reference or defined in the code. Do not explain.";
    return res;
}

QString LispAiCheck::extractCode(const QString &answer, QString *raw)
{
    static const QRegularExpression blockRx("```[ \\t]*([A-Za-z0-9_+-]*)[ \\t]*\\n(.*?)(```|$)",
                                            QRegularExpression::DotMatchesEverythingOption);
    static const QSet<QString> langs = {"", "lisp", "lbm", "lispbm", "clj", "clojure", "scheme", "elisp",
                                        "commonlisp", "cl", "racket"};
    QString best;
    auto it = blockRx.globalMatch(answer);
    while (it.hasNext()) {
        auto m = it.next();
        if (langs.contains(m.captured(1).toLower()) && m.captured(2).trimmed().size() > best.trimmed().size()) {
            best = m.captured(2);
        }
    }
    if (raw) {
        *raw = best.trimmed();
    }

    return withoutIndent(best);
}

QString LispAiCheck::withCodeBlock(const QString &answer)
{
    // Or only one, after the code, which then looks like the start of a block with nothing in it
    static const QRegularExpression lastRx("\\n```[A-Za-z]*\\s*$");
    const auto last = lastRx.match(answer);
    const bool ends = answer.count("```") == 1 && last.hasMatch();
    if (answer.contains("```") && !ends) {
        return answer;
    }

    // Text can start with a call too, such as (get-rpm) gives the speed, but goes on with words after it
    auto isCode = [](const QString &line) {
        static const QRegularExpression ignored("\"(\\\\.|[^\"\\\\])*\"|;.*$");
        const QString l = QString(line).remove(ignored);
        int depth = 0;
        for (int i = 0; i < l.size(); i++) {
            if (l.at(i) == '(' || l.at(i) == '{') {
                depth++;
            } else if (l.at(i) == ')' || l.at(i) == '}') {
                depth--;
            } else if (depth <= 0 && !l.at(i).isSpace()) {
                return false;
            }
        }
        return true;
    };

    // One piece of code, with text before and after it at most
    QStringList lines = (ends ? answer.left(last.capturedStart()) : answer).split('\n');
    int first = -1;
    int end = -1;
    bool ended = false;
    for (int i = 0; i < lines.size(); i++) {
        const QString &l = lines.at(i);
        if (l.trimmed().isEmpty()) {
            continue;
        }
        // The lines of an expression that are indented belong to it
        if (first >= 0 && !ended && l.at(0).isSpace()) {
            end = i;
            continue;
        }
        if (QString("(){};").contains(l.at(0)) && isCode(l)) {
            if (ended) {
                return answer;
            }
            if (first < 0) {
                first = i;
            }
            end = i;
        } else {
            ended = first >= 0;
        }
    }
    if (first < 0) {
        return answer;
    }
    lines.insert(end + 1, "```");
    lines.insert(first, "```lisp");
    return lines.join('\n');
}

// The definition of a function in code that none of its other functions call: the one the code is there for
static int mainFunction(const QString &code, const QVector<Node> &forms)
{
    int res = -1;
    for (int i = 0; i < forms.size(); i++) {
        const QString head = symbolAt(forms.at(i), 0);
        if ((head != "defun" && head != "defunret") || forms.at(i).kids.size() < 4) {
            continue;
        }
        const QRegularExpression callRx("\\(" + QRegularExpression::escape(symbolAt(forms.at(i), 1)) + "[\\s)]");
        bool called = false;
        for (int j = 0; j < forms.size() && !called; j++) {
            called = j != i && symbolAt(forms.at(j), 0).startsWith("defun") &&
                     callRx.match(textOf(code, forms.at(j))).hasMatch();
        }
        if (!called) {
            return i;
        }
        if (res < 0) {
            res = i;
        }
    }
    return res;
}

QString LispAiCheck::requestedFunction(const QString &request, const QString &code, QStringList *params)
{
    static const QString name = "[a-z][a-z0-9]*(?:[-_][a-z0-9]+)*";
    static const QRegularExpression formRx("\\bfunctions?\\s+(?:called\\s+|named\\s+)?\\((" + name + ")((?:\\s+" + name +
                                           ")*)\\s*\\)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression space("\\s+");
    const auto m = formRx.match(request);
    QString res = m.captured(1).toLower().replace('_', '-');
    QStringList args = m.captured(2).toLower().replace('_', '-').split(space, Qt::SkipEmptyParts);
    if (res.isEmpty()) {
        const QVector<Node> forms = Reader(code).readAll();
        const int ind = mainFunction(code, forms);
        if (ind >= 0 && forms.at(ind).kids.at(2).type == Node::List) {
            res = symbolAt(forms.at(ind), 1);
            for (const Node &k: forms.at(ind).kids.at(2).kids) {
                args.append(k.text);
            }
        }
    }
    if (params) {
        *params = args;
    }
    return res;
}

// The function of code that a request is for: the one with the name that the request gives, and else the one that
// the code is there for. -1 without one.
static int requestedForm(const QString &request, const QString &code, const QVector<Node> &forms)
{
    const QString name = LispAiCheck::requestedFunction(request, QString());
    for (int i = 0; i < forms.size() && !name.isEmpty(); i++) {
        if (symbolAt(forms.at(i), 0).startsWith("defun") && symbolAt(forms.at(i), 1) == name) {
            return i;
        }
    }
    return mainFunction(code, forms);
}

// The code of a function after its name, without comments and spaces
static QString bodyOf(const QString &code, const Node &f)
{
    static const QRegularExpression commentRx(";[^\\n]*");
    static const QRegularExpression spaceRx("\\s+");
    QString res;
    for (int i = 2; i < f.kids.size(); i++) {
        res += textOf(code, f.kids.at(i)) + "\n";
    }
    return res.remove(commentRx).remove(spaceRx);
}

// The conversions that the parameters of the functions in C code need for values from LispBM, by the name of the
// function in LispBM. A function in C takes its arguments as they are, so a whole number for a float would be divided
// as one, and a plain number for a uint32_t would overflow in another way.
static QHash<QString, QStringList> cConversions(const QString &c)
{
    static const QRegularExpression funRx("^[ \\t]*((?:[A-Za-z_]\\w*[\\s*]+)+)([A-Za-z_]\\w*)\\s*\\(([^(){};]*)\\)\\s*\\{",
                                          QRegularExpression::MultilineOption);
    static const QRegularExpression wordRx("[A-Za-z_]\\w*");
    static const QSet<QString> notTypes = {"else", "return", "do", "case", "goto"};
    static const QSet<QString> notNames = {"if", "while", "for", "switch"};
    QHash<QString, QStringList> res;
    auto it = funRx.globalMatch(c);
    while (it.hasNext()) {
        const auto m = it.next();
        if (notNames.contains(m.captured(2)) || notTypes.contains(wordRx.match(m.captured(1)).captured())) {
            continue;
        }
        QStringList conversions;
        for (const QString &param: m.captured(3).split(',')) {
            QStringList type;
            auto words = wordRx.globalMatch(param);
            while (words.hasNext()) {
                type.append(words.next().captured());
            }
            if (type.size() < 2) {
                // void, or nothing
                continue;
            }
            type.removeLast();
            QString conversion;
            if (param.contains('*') || param.contains('[')) {
                // A buffer
            } else if (type.contains("float") || type.contains("double")) {
                conversion = "to-float";
            } else if (type.contains("uint64_t") || (type.contains("unsigned") && type.count("long") == 2)) {
                conversion = "to-u64";
            } else if (type.contains("int64_t") || type.count("long") == 2) {
                conversion = "to-i64";
            } else if (type.contains("uint32_t") || type.contains("size_t") ||
                       (type.contains("unsigned") && !type.contains("char") && !type.contains("short"))) {
                conversion = "to-u32";
            } else if (type.contains("int32_t") || type.contains("long")) {
                conversion = "to-i32";
            }
            conversions.append(conversion);
        }
        QString name = m.captured(2).toLower();
        res.insert(name.left(1) + name.mid(1).replace('_', '-'), conversions);
    }
    return res;
}

// The translation with the conversions at the start of the functions that LispBM code calls, which are those that no
// other function of the translation calls
static QString withConversions(const QString &lisp, const QHash<QString, QStringList> &conversions)
{
    static const QRegularExpression suffixRx("_\\d+$");
    QString res = lisp;
    const auto forms = Reader(lisp).readAll();
    for (int i = forms.size() - 1; i >= 0; i--) {
        const Node &f = forms.at(i);
        const QString head = symbolAt(f, 0);
        const QString name = symbolAt(f, 1);
        if ((head != "defun" && head != "defunret") || f.kids.size() < 4 || f.kids.at(2).type != Node::List) {
            continue;
        }
        // A name that LispBM has itself got a number at its end
        const QStringList conv = conversions.value(QString(name).remove(suffixRx));
        const auto &params = f.kids.at(2).kids;
        bool called = false;
        const QRegularExpression callRx("\\(" + QRegularExpression::escape(name) + "[\\s)]");
        for (int j = 0; j < forms.size() && !called; j++) {
            called = j != i && callRx.match(textOf(lisp, forms.at(j))).hasMatch();
        }
        QStringList lines;
        for (int k = 0; k < params.size() && conv.size() == params.size() && !called; k++) {
            if (!conv.at(k).isEmpty()) {
                lines.append(QString("    (setq %1 (%2 %1))").arg(params.at(k).text, conv.at(k)));
            }
        }
        if (lines.isEmpty()) {
            continue;
        }

        const Node &body = f.kids.at(3);
        if (f.kids.size() == 4 && body.type == Node::Block) {
            res.insert(body.start + 1, "\n" + lines.join("\n"));
        } else {
            // One expression, which gets a block
            const int len = f.kids.last().end - body.start;
            res.replace(body.start, len, "{\n" + lines.join("\n") + "\n    " +
                        lisp.mid(body.start, len).replace("\n", "\n    ") + "\n}");
        }
    }
    return res;
}

QString LispAiCheck::translateCProgram(const QString &answer, QString *error)
{
    static const QRegularExpression blockRx("```[ \\t]*[A-Za-z0-9_+-]*[ \\t]*\\n(.*?)(```|$)",
                                            QRegularExpression::DotMatchesEverythingOption);
    QString c;
    auto it = blockRx.globalMatch(answer);
    while (it.hasNext()) {
        const QString block = it.next().captured(1).trimmed();
        if (block.size() > c.size()) {
            c = block;
        }
    }

    // Without a fence the code starts at the first line that C can start with
    static const QRegularExpression startRx("^(?:lbm_value|u?int\\d*(?:_t)?|float|double|bool|char|void|unsigned|"
                                            "static|const|#define|//) ",
                                            QRegularExpression::MultilineOption);
    const auto start = startRx.match(answer);
    if (c.isEmpty() && !answer.contains("```") && start.hasMatch() && answer.contains("main(")) {
        c = answer.mid(start.capturedStart()).trimmed();
    }

    // A function that is called by its name in LispBM, with the - that C takes for a minus
    static const QRegularExpression dashedRx("\\b[a-z][a-z0-9]*(?:-[a-z0-9]+)+(?=\\()");
    auto dashed = dashedRx.globalMatch(c);
    while (dashed.hasNext()) {
        const auto m = dashed.next();
        if (LispAiIndex::instance().function(m.captured())) {
            c.replace(m.capturedStart(), m.capturedLength(), m.captured().replace('-', '_'));
        }
    }

    QString reason;
    QString lisp;
    if (c.isEmpty()) {
        reason = "There is no code in a ```c block in the answer.";
    } else {
        const CToLisp res = CToLisp::translate(c, true);
        lisp = res.lisp.trimmed() + "\n";
        // The line as the model wrote it, as it does not count lines well
        reason = res.error.isEmpty() ? QString() :
                                       QString("%1 In this line: %2")
                                       .arg(res.error, c.section('\n', res.errorLine - 1, res.errorLine - 1).trimmed());
    }
    // LispBM runs a file from its start, so the function where a program in C starts is called at its end
    static const QRegularExpression mainRx("^\\((?:defun|defunret) main \\(\\)", QRegularExpression::MultilineOption);
    if (reason.isEmpty() && !lisp.contains(mainRx)) {
        reason = "There is no void main(void) in the code, which is where the script starts.";
    }
    if (error) {
        *error = reason;
    }
    return reason.isEmpty() ? lisp + "\n(main)\n" : QString();
}

QString LispAiCheck::madeUpSymbols(const QString &lisp)
{
    static const QRegularExpression textRx("\"(?:[^\"\\\\]|\\\\.)*\"|^\\(import .*$",
                                           QRegularExpression::MultilineOption);
    static const QRegularExpression symbolRx("(?<=[\\s(])'\\(?([a-z][a-z0-9-]*)");
    const QSet<QString> &known = LispAiIndex::instance().symbols();
    QStringList made;
    QStringList similar;
    auto sym = symbolRx.globalMatch(QString(lisp).remove(textRx));
    while (sym.hasNext()) {
        const QString name = sym.next().captured(1);
        if (known.contains(name) || recipeHasSymbol(name) || made.contains("`'" + name + "`")) {
            continue;
        }
        made.append("`'" + name + "`");
        // Those of the same group, such as the values of the BMS, with the ones that share most words first
        const QStringList words = name.split('-');
        QList<QPair<int, QString>> group;
        for (const QString &k: known) {
            if (k.startsWith(words.first() + "-")) {
                const QStringList other = k.split('-');
                group.append({-int(std::count_if(other.begin(), other.end(), [&](const QString &w) {
                    return words.contains(w);
                })), k});
            }
        }
        std::sort(group.begin(), group.end());
        for (const auto &g: group.mid(0, 10)) {
            similar.append("`'" + g.second + "`");
        }
    }
    if (made.isEmpty()) {
        return QString();
    }
    similar.removeDuplicates();
    return QString("%1 %2 not defined in the code and %3 of the reference. %4")
            .arg(made.join(", "), made.size() > 1 ? "are" : "is", made.size() > 1 ? "no symbols" : "not a symbol",
                 similar.isEmpty() ? "Use what the reference or an example has in that place." :
                                     "Symbols that exist: " + similar.join(", ") + ".");
}

QString LispAiCheck::inCTerms(QString text)
{
    static const QRegularExpression lineRx("\\bLine \\d+: ");
    static const QRegularExpression tickRx("`([^`]+)`|\\b(?:In|bound to): ([^\\s,.]+)");
    static const QRegularExpression callRx("^\\(([^\\s()']+)((?: [^\\s()]+)*)\\)$");
    static const QRegularExpression symbolRx("'([a-z][a-z0-9-]*)");
    static const QRegularExpression dashRx("(?<=[A-Za-z0-9])-(?=[A-Za-z])");
    text.remove(lineRx);

    QString res;
    int last = 0;
    auto it = tickRx.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const int group = m.captured(1).isEmpty() ? 2 : 1;
        QString s = m.captured(group);
        // A symbol is in capitals in C
        auto sym = symbolRx.globalMatch(s);
        QString caps;
        int at = 0;
        while (sym.hasNext()) {
            const auto q = sym.next();
            caps += s.mid(at, q.capturedStart() - at) + q.captured(1).toUpper();
            at = q.capturedEnd();
        }
        s = caps + s.mid(at);
        static const QRegularExpression importRx("^\\(import (\"[^\"]+\") ([A-Za-z][A-Za-z0-9-]*)\\)$");
        const auto import = importRx.match(s);
        const auto call = callRx.match(s);
        if (import.hasMatch()) {
            // A file is imported with a declaration in C
            s = QString("lbm_value %1 = import(%2);").arg(import.captured(2).toLower().replace('-', '_'),
                                                         import.captured(1));
        } else {
            if (call.hasMatch()) {
                s = call.captured(1) + "(" + call.captured(2).trimmed().split(' ', Qt::SkipEmptyParts).join(", ") + ")";
            }
            s.replace(dashRx, "_");
        }
        res += text.mid(last, m.capturedStart(group) - last) + s;
        last = m.capturedEnd(group);
    }
    return res + text.mid(last);
}

QString LispAiCheck::translateC(const QString &answer, const QString &name, const QStringList &params, QString *error)
{
    static const QRegularExpression blockRx("```[ \\t]*[A-Za-z0-9_+-]*[ \\t]*\\n(.*?)(```|$)",
                                            QRegularExpression::DotMatchesEverythingOption);
    QString c;
    auto it = blockRx.globalMatch(answer);
    while (it.hasNext()) {
        const QString block = it.next().captured(1).trimmed();
        if (block.size() > c.size()) {
            c = block;
        }
    }
    if (c.isEmpty()) {
        c = answer.trimmed();
    }

    // The name of the function as LispBM has it, with - between its words, is a subtraction in C
    const QString cName = QString(name).replace('-', '_');
    if (name.contains('-')) {
        c.replace(QRegularExpression("(?<![\\w-])" + QRegularExpression::escape(name) + "(?=\\s*\\()",
                                     QRegularExpression::CaseInsensitiveOption), cName);
    }

    const CToLisp res = CToLisp::translate(c);
    QString reason = res.error.isEmpty() ? QString() : QString("Line %1: %2").arg(res.errorLine).arg(res.error);
    if (reason.isEmpty() && !res.lisp.contains("(defun")) {
        reason = "There is no function in the code.";
    }

    // With other parameters it is another function, such as one that gets a value as a parameter that it was to
    // read itself. A name that LispBM has got a number at its end.
    if (reason.isEmpty() && !name.isEmpty()) {
        const QRegularExpression defRx("\\((?:defun|defunret) " + QRegularExpression::escape(name) +
                                       "(?:_\\d+)? \\(([^()]*)\\)");
        const auto def = defRx.match(res.lisp);
        if (!def.hasMatch() || def.captured(1).split(' ', Qt::SkipEmptyParts).size() != params.size()) {
            reason = "The function has to be " + cName + "(" + params.join(", ").replace('-', '_') +
                     "), with these parameters and no others.";
        }
    }
    if (error) {
        *error = reason;
    }
    return reason.isEmpty() ? withConversions(res.lisp.trimmed() + "\n", cConversions(c)) : QString();
}

bool LispAiCheck::onlyCalculates(const QString &code, const QString &request)
{
    // What the translation of C has too. Other names that the documentation has are of the device or work with
    // lists and text.
    static const QSet<QString> same = {
        "+", "-", "*", "/", "//", "mod", "abs", "min", "max", "sqrt", "sin", "cos", "tan", "asin", "acos", "atan",
        "atan2", "pow", "exp", "log", "log10", "floor", "ceil", "round", "deg2rad", "rad2deg", "throttle-curve", "=",
        "!=", "<", ">", "<=", ">=", "eq", "not-eq", "and", "or", "not", "number?", "t", "nil", "true", "false", "if",
        "cond", "progn", "let", "var", "setq", "define", "def", "defun", "defunret", "return", "loopwhile",
        "looprange", "loopfor", "break", "bitwise-and", "bitwise-or", "bitwise-xor", "bitwise-not", "shl", "shr",
        "bits-enc-int", "bits-dec-int", "to-i", "to-i32", "to-u", "to-u32", "to-i64", "to-u64", "to-float",
        "to-double", "to-byte", "bufget-u8", "bufget-i8", "bufget-u16", "bufget-i16", "bufget-u24", "bufget-i24",
        "bufget-u32", "bufget-i32", "bufget-f32", "bufset-u8", "bufset-i8", "bufset-u16", "bufset-i16", "bufset-u24",
        "bufset-i24", "bufset-u32", "bufset-i32", "bufset-f32", "buflen", "bufcreate", "bufclear"};
    // The same in other Lisps, which the model writes by mistake. Any other name that nothing has is taken as one
    // that reads the device, as (adc-voltage ch) is meant to.
    static const QSet<QString> elsewhere = {
        "logand", "logior", "logxor", "lognot", "ash", "lsh", "rsh", "xor", "bit-and", "bit-or", "bit-xor", "bit-not",
        "bitand", "bitor", "bitxor", "bitnot", "band", "bor", "bxor", "bnot", "<<", ">>", "%", "expt", "rem",
        "remainder", "modulo", "quotient", "truncate", "1+", "1-", "incf", "decf", "setf", "set!", "when", "unless",
        "while", "do", "dotimes", "for", "begin", "let*", "oddp", "evenp", "odd?", "even?", "odd", "even", "zerop",
        "zero?", "square", "clamp", "float", "int", "to-int", "to-u8", "to-u16", "to-i8", "to-i16", "to-f32", "to-f",
        "aref"};
    // What reads a list. Where the request is about a buffer, the model took the buffer for one.
    static const QSet<QString> ofLists = {"ix", "length"};
    static const QRegularExpression bufferRx("\\b(buffers?|bytes|byte arrays?)\\b",
                                             QRegularExpression::CaseInsensitiveOption);
    const bool buffers = bufferRx.match(request).hasMatch();

    const QVector<Node> forms = Reader(code).readAll();
    QHash<QString, int> own;
    for (int i = 0; i < forms.size(); i++) {
        if (symbolAt(forms.at(i), 0).startsWith("def") && !own.contains(symbolAt(forms.at(i), 1))) {
            own.insert(symbolAt(forms.at(i), 1), i);
        }
    }

    // The function of the request and what it uses of the code. What the answer has around that is there to show
    // it, and can print what it gives or call it with a value of the device.
    QVector<int> todo = {requestedForm(request, code, forms)};
    QSet<int> seen;
    // Without its body, which a bracket too many can leave outside of it, nothing is known about the function
    bool more = todo.first() < 0 || forms.at(todo.first()).kids.size() < 4;

    // A name that is a value somewhere is a variable, also at the start of a list where another Lisp defines it
    QSet<QString> values;
    std::function<void(const Node &)> findValues = [&](const Node &n) {
        for (int i = n.type == Node::List ? 1 : 0; i < n.kids.size(); i++) {
            if (n.kids.at(i).type == Node::Symbol) {
                values.insert(n.kids.at(i).text);
            }
        }
        for (const Node &k: n.kids) {
            findValues(k);
        }
    };
    for (const Node &f: forms) {
        findValues(f);
    }

    std::function<void(const Node &)> walk = [&](const Node &n) {
        if (n.type == Node::Quote || (n.type == Node::Atom && n.start < code.size() && code.at(n.start) == '"')) {
            // A symbol, a list or text
            more = true;
        }
        if (n.type == Node::Symbol && own.contains(n.text)) {
            todo.append(own.value(n.text));
        }
        const QString head = n.type == Node::List ? symbolAt(n, 0) : QString();
        if (!head.isEmpty() && !same.contains(head) && !own.contains(head) && !elsewhere.contains(head) &&
                !(buffers && ofLists.contains(head)) &&
                (LispAiIndex::instance().function(head) || !values.contains(head))) {
            more = true;
        }
        for (int i = 0; i < n.kids.size(); i++) {
            const Node &k = n.kids.at(i);
            if (i == 2 && (head == "defun" || head == "defunret")) {
                // The parameters are names only
            } else if ((i == 1 && head == "let") || (i > 0 && head == "cond")) {
                // Neither a binding nor a clause is a call
                for (const Node &b: k.kids) {
                    for (int j = head == "let" ? 1 : 0; j < b.kids.size(); j++) {
                        walk(b.kids.at(j));
                    }
                }
            } else {
                walk(k);
            }
        }
    };
    while (!todo.isEmpty() && !more) {
        const int ind = todo.takeLast();
        if (!seen.contains(ind)) {
            seen.insert(ind);
            walk(forms.at(ind));
        }
    }
    return !more;
}

// ---------------------------------------------------------------------------------------------------------------
// Edits
// ---------------------------------------------------------------------------------------------------------------

namespace {

// The name that an expression at the top level defines, or nothing
QString definedName(const Node &n)
{
    static const QSet<QString> defs = {"def", "define", "defun", "defunret", "defmacro"};
    return n.type == Node::List && defs.contains(symbolAt(n, 0)) ? symbolAt(n, 1) : QString();
}

// A new global with a buffer, an array or a list, which cannot be changed when it is defined in a constant block
bool isData(const Node &n)
{
    static const QSet<QString> makers = {"bufcreate", "array-create", "mkarray", "list", "range", "cons"};
    const QString h = symbolAt(n, 0);
    if (n.type != Node::List || (h != "def" && h != "define") || n.kids.size() < 3) {
        return false;
    }
    const Node &value = n.kids.at(2);
    return value.type == Node::Array || (value.type == Node::Quote && !value.kids.isEmpty() &&
                                         value.kids.first().type == Node::List) || makers.contains(symbolAt(value, 0));
}

// If a new definition is made once, above the loop or the function that the code for it goes in. Functions are, and
// globals that keep something from one round of a loop to the next, such as a counter, a buffer or the time of the
// last print. A global that is what something is now, as in (def temp (get-temp-mot)), stays where it is used, as the
// file can have what it is made from only there, and above a loop it would be read once.
bool isMadeOnce(const Node &n, const QVector<Node> &code)
{
    static const QSet<QString> constants = {"nil", "t", "true", "false", "systime"};
    const QString h = symbolAt(n, 0);
    if ((h != "def" && h != "define") || n.kids.size() < 3) {
        return true;
    }
    const Node &value = n.kids.at(2);
    if (isData(n) || value.type == Node::Atom || value.type == Node::Quote || constants.contains(value.text) ||
            (value.type == Node::List && value.kids.size() == 1 && constants.contains(symbolAt(value, 0)))) {
        return true;
    }

    // Changed somewhere else, so this is only what it starts as
    const QString name = symbolAt(n, 1);
    std::function<bool(const Node&)> isSet = [&](const Node &k) {
        return (k.type == Node::List && symbolAt(k, 0) == "setq" && symbolAt(k, 1) == name) ||
                std::any_of(k.kids.begin(), k.kids.end(), isSet);
    };
    return std::any_of(code.begin(), code.end(), isSet);
}

// The expressions at the top level, or nothing when the brackets do not match or there is C in the file, as then the
// places are not known
QVector<Node> formsOf(const QString &file)
{
    // The same few texts are asked for many times for one answer: the file, and the code of the model
    static QVector<QPair<QString, QVector<Node>>> last;
    for (const auto &l: last) {
        if (l.first == file) {
            return l.second;
        }
    }

    QVector<Node> res;
    if (LispBytecode::compile(file, "assistant").error.isEmpty()) {
        auto e = CToLisp::expandBlocks(file);
        if (e.error.isEmpty() && e.lisp == file) {
            res = Reader(file).readAll();
        }
    }
    last.prepend({file, res});
    if (last.size() > 4) {
        last.removeLast();
    }
    return res;
}

QString flat(const QString &code)
{
    static const QRegularExpression comments(";[^\n]*");
    return QString(code).remove(comments).remove(' ').remove('\n').remove('\t').remove('\r');
}

// How much code looks like a changed version of old code, as the part of the symbols and numbers that are in both,
// or 0.0 when it is something else. Short loops easily look the same.
double similarity(const QString &code, const QString &old)
{
    static const QRegularExpression rx("[^\\s()\\[\\]{}'`,]+");
    static const QRegularExpression comments(";[^\n]*");
    QHash<QString, int> count;
    int numCode = 0;
    int numOld = 0;
    int same = 0;
    auto it = rx.globalMatch(QString(code).remove(comments));
    while (it.hasNext()) {
        count[it.next().captured()]++;
        numCode++;
    }
    it = rx.globalMatch(QString(old).remove(comments));
    while (it.hasNext()) {
        same += count[it.next().captured()]-- > 0 ? 1 : 0;
        numOld++;
    }
    double both = 2.0 * same / qMax(1, numCode + numOld);
    return both > 0.75 || (numOld >= 10 && same > 0.85 * numOld) ? both : 0.0;
}

// Code with more spaces at the start of its lines, except of the first when that is in a line already
QString indented(const QString &code, int spaces, bool first = true)
{
    QStringList lines = code.split('\n');
    for (int i = first ? 0 : 1; i < lines.size(); i++) {
        if (!lines.at(i).trimmed().isEmpty()) {
            lines[i].prepend(QString(spaces, ' '));
        }
    }
    return lines.join('\n');
}

}

LispAiEdit::LispAiEdit(const QString &file, int from, int to) : file(file), from(from), to(to)
{
    // Spaces and empty lines around the selection stay
    if (to > from) {
        while (this->from < this->to && file.at(this->from).isSpace()) {
            this->from++;
        }
        while (this->to > this->from && file.at(this->to - 1).isSpace()) {
            this->to--;
        }
    }
}

LispAiEdit LispAiEdit::fromMarked(const QString &text)
{
    QString t = text;
    int cursor = t.indexOf("<<|>>");
    if (cursor >= 0) {
        t.remove(cursor, 5);
        return LispAiEdit(t, cursor, cursor);
    }

    int from = t.indexOf("<<[");
    int to = t.indexOf("]>>");
    if (from >= 0 && to > from) {
        t.remove(to, 3);
        t.remove(from, 3);
        return LispAiEdit(t, from, to - 3);
    }
    return LispAiEdit(t, 0, 0);
}

LispAiEdit::Place LispAiEdit::place() const
{
    Place res;
    int pos = qBound(0, from, int(file.size()));
    auto forms = formsOf(file);

    // The cursor is at the start when a file was opened, which says nothing about the place
    if (!forms.isEmpty() && pos <= forms.first().start) {
        pos = file.size();
        while (pos > 0 && file.at(pos - 1).isSpace()) {
            pos--;
        }
        res.note = QObject::tr("at the end, as the cursor is at the start of the file");
    }

    for (const auto &f: forms) {
        if (isEndless(f) && pos >= f.end) {
            res.pos = lineStart(file, f.start);
            // The comment above the loop belongs to it
            while (res.pos > 0) {
                int start = lineStart(file, res.pos - 1);
                if (!file.mid(start, res.pos - start).trimmed().startsWith(';')) {
                    break;
                }
                res.pos = start;
            }
            res.to = res.pos;
            res.where = Place::Above;
            res.note = QObject::tr("above the main loop at line %1, as code below it never runs").arg(f.line);
            return res;
        }
    }

    // A line is not split, so the code goes below the one with the cursor when there is something before that
    const int start = lineStart(file, pos);
    const int end = lineEnd(file, pos);
    const bool before = !file.mid(start, pos - start).trimmed().isEmpty();
    const bool after = !file.mid(pos, end - pos).trimmed().isEmpty();
    res.where = before ? Place::Below : (after ? Place::Above : Place::EmptyLine);
    res.pos = before ? end : start;
    res.to = before || after ? res.pos : end;
    if (res.note.isEmpty()) {
        res.note = QObject::tr("at the cursor in line %1").arg(file.left(pos).count('\n') + 1);
    }
    pos = before ? end : pos;

    // The innermost expression around the place, and the spaces of the lines in it
    const Node *in = nullptr;
    const QVector<Node> *level = &forms;
    for (int i = 0; i < level->size(); i++) {
        const Node &n = level->at(i);
        if (n.start < pos && pos < n.end) {
            if (n.type == Node::Atom || n.type == Node::Symbol) {
                break;
            }
            in = &n;
            level = &n.kids;
            i = -1;
        }
    }
    if (in) {
        res.indent = indentOf(file, in->start) + 4;
        bool found = false;
        for (const auto &k: in->kids) {
            int ind = indentOf(file, k.start);
            if (lineStart(file, k.start) + ind == k.start && (k.start < pos || !found)) {
                res.indent = ind;
                found = true;
            }
        }
    }

    return res;
}

QList<LispAiEdit::Part> LispAiEdit::parts(const QString &codeIn, QString *where) const
{
    const QString code = withoutIndent(codeIn);

    QList<Part> res;
    QStringList notes;
    auto forms = formsOf(file);
    auto codeForms = formsOf(code);

    // The expression at the top level around the place, when it is only a part of that
    int around = -1;
    for (int i = 0; i < forms.size(); i++) {
        const Node &f = forms.at(i);
        if (hasSelection() ? ((f.start < from && from < f.end) || (f.start < to && to < f.end)) :
                (f.start < from && from < f.end)) {
            around = i;
        }
    }

    // The start of the constant block that the place is in, or -1
    int constStart = -1;
    const int codePos = around >= 0 ? forms.at(around).start : (hasSelection() ? from : place().pos);
    for (const auto &f: forms) {
        if (f.start >= codePos) {
            break;
        }
        if (f.type == Node::Symbol && f.text.startsWith("@const-")) {
            constStart = f.text == "@const-start" ? f.start : -1;
        }
    }

    // What the selected code defines, which its new version defines in the same place
    QSet<QString> selected;
    for (const auto &f: Reader(selection()).readAll()) {
        selected.insert(definedName(f));
    }
    selected.remove(QString());

    // The code in pieces of one expression each, with the comments above it and after it in its line
    struct Piece {
        QString text;
        int line;
        int replaces = -1;
        bool drop = false;
        bool above = false;
        bool aboveConst = false;
    };
    QVector<Piece> pieces;
    int start = 0;
    for (int i = 0; i < codeForms.size(); i++) {
        int end = codeForms.at(i).end;
        int next = i + 1 < codeForms.size() ? codeForms.at(i + 1).start : code.size();
        end = i + 1 < codeForms.size() ? qMin(lineEnd(code, end), next) : code.size();
        while (start < end && code.at(start).isSpace()) {
            start++;
        }
        pieces.append({code.mid(start, end - start), int(code.left(start).count('\n')) + 1});
        start = end;
    }

    QSet<int> replaced;
    for (int i = 0; i < pieces.size(); i++) {
        const Node &c = codeForms.at(i);
        const QString name = definedName(c);
        const QString text = flat(textOf(code, c));
        int best = -1;
        double bestSim = 0.0;
        if (hasSelection() && name.isEmpty()) {
            bestSim = similarity(textOf(code, c), selection());
        }
        // The selection can give a global a new value in a loop, which is not its definition at the top
        for (int k = 0; k < forms.size() && !selected.contains(name); k++) {
            const Node &f = forms.at(k);
            // What is all in the selection is replaced with it
            if (replaced.contains(k) || (hasSelection() && from <= f.start && f.end <= to)) {
                continue;
            }
            if (name.isEmpty() ? (definedName(f).isEmpty() && c.type == Node::List && symbolAt(f, 0) == symbolAt(c, 0) &&
                                  symbolAt(f, 0) != "print") : name == definedName(f)) {
                double sim = name.isEmpty() ? similarity(textOf(code, c), textOf(file, f)) : 1.0;
                if (sim > bestSim) {
                    best = k;
                    bestSim = sim;
                }
            }
        }
        if (best >= 0) {
            const Node &f = forms.at(best);
            replaced.insert(best);
            pieces[i].replaces = best;
            pieces[i].drop = flat(textOf(file, f)) == text;
        } else if (!name.isEmpty() && !selected.contains(name)) {
            pieces[i].aboveConst = constStart >= 0 && isData(c);
            pieces[i].above = around >= 0 && !pieces[i].aboveConst && isMadeOnce(c, codeForms);
        }
    }

    // What goes to the place, all of the code when nothing goes to another place
    QString rest;
    int restLine = 1;
    QString above;
    int aboveLine = 1;
    QString below;
    int belowLine = 1;
    QString aboveConst;
    int aboveConstLine = 1;
    bool split = false;
    // The piece that is a new version of the expression around the place. The rest of the code then goes above and
    // below that as it is in the code, so that a call of a function stays below it.
    int aroundNew = -1;
    for (int i = 0; i < pieces.size(); i++) {
        const Piece &p = pieces.at(i);
        split = split || p.replaces >= 0 || p.above || p.aboveConst;
        if (around >= 0 && p.replaces == around && !p.drop) {
            aroundNew = i;
        }
    }
    if (!split) {
        rest = code;
    }
    for (int i = 0; i < pieces.size(); i++) {
        const Piece &p = pieces.at(i);
        if (p.replaces >= 0 && !p.drop) {
            const Node &f = forms.at(p.replaces);
            Part part{f.start, f.end, p.text, p.line};
            // The comments above it and in its line are in the new one again
            int s = lineStart(file, f.start);
            if (p.text.startsWith(';') && file.mid(s, f.start - s).trimmed().isEmpty()) {
                while (s > 0) {
                    int prev = lineStart(file, s - 1);
                    if (!file.mid(prev, s - prev).trimmed().startsWith(';')) {
                        break;
                    }
                    part.from = s = prev;
                }
            }
            if (!p.text.endsWith(')') && file.mid(f.end, lineEnd(file, f.end) - f.end).trimmed().startsWith(';')) {
                part.to = lineEnd(file, f.end);
            }
            res.append(part);
            QString name = definedName(f);
            notes.append(name.isEmpty() ? QObject::tr("replaces the %1 at line %2").arg(symbolAt(f, 0)).arg(f.line) :
                                          QObject::tr("replaces %1 at line %2").arg(name).arg(f.line));
        } else if (split && p.replaces < 0) {
            const bool isBelow = aroundNew >= 0 && i > aroundNew && !p.aboveConst;
            const bool isAbove = !isBelow && !p.aboveConst && (p.above || aroundNew >= 0);
            QString &to = p.aboveConst ? aboveConst : (isBelow ? below : (isAbove ? above : rest));
            int &line = p.aboveConst ? aboveConstLine : (isBelow ? belowLine : (isAbove ? aboveLine : restLine));
            if (to.isEmpty()) {
                line = p.line;
            } else {
                // Empty lines keep the line numbers when the pieces were together
                to += QString(qBound(1, p.line - (line + int(to.count('\n'))), 2), '\n');
            }
            to += p.text;
        }
    }

    if (!above.isEmpty()) {
        int pos = lineStart(file, forms.at(around).start);
        while (pos > 0) {
            int prev = lineStart(file, pos - 1);
            if (!file.mid(prev, pos - prev).trimmed().startsWith(';')) {
                break;
            }
            pos = prev;
        }
        // Parts are not in each other
        for (const auto &p: res) {
            if (p.from < pos && pos < p.to) {
                pos = p.from;
            }
        }
        res.append({pos, pos, above + "\n\n", aboveLine});
        notes.append(QObject::tr("new globals and functions above line %1").arg(file.left(pos).count('\n') + 1));
    }

    if (!below.isEmpty()) {
        int pos = lineEnd(file, forms.at(around).end);
        res.append({pos, pos, "\n\n" + below, belowLine - 2});
        notes.append(QObject::tr("the code after it below it"));
    }

    if (!aboveConst.isEmpty()) {
        int pos = lineStart(file, constStart);
        res.append({pos, pos, aboveConst + "\n\n", aboveConstLine});
        notes.append(QObject::tr("new buffers and lists above @const-start at line %1, as they cannot be changed below it")
                     .arg(file.left(pos).count('\n') + 1));
    }

    if (!rest.isEmpty()) {
        if (hasSelection()) {
            // The indentation of the line stays before the first line
            res.append({from, to, indented(rest, indentOf(file, from), false), restLine});
            notes.append(QObject::tr("replaces the selected code"));
        } else {
            auto p = place();
            QString text = indented(rest, p.indent);
            if (p.where == Place::Below) {
                text.prepend('\n');
                restLine--;
            } else if (p.where == Place::Above) {
                text.append('\n');
            }
            res.append({p.pos, p.to, text, restLine});
            notes.append(p.note);
        }
    }

    // What goes above an expression comes before its new version
    std::stable_sort(res.begin(), res.end(), [](const Part &a, const Part &b) {
        return a.from != b.from ? a.from < b.from : a.to < b.to;
    });
    // Parts are not in each other: new code that would go into a part goes above that, and a part that starts in
    // another one starts after it
    for (int i = 1; i < res.size(); i++) {
        const Part prev = res.at(i - 1);
        Part &p = res[i];
        if (p.from >= prev.to) {
            continue;
        }
        if (p.from == p.to) {
            // On lines of its own
            int empty = 0;
            while (empty < p.text.size() && p.text.at(empty) == '\n') {
                empty++;
            }
            p.text = p.text.trimmed() + "\n\n";
            p.codeLine += empty;
            p.from = p.to = prev.from;
            std::swap(res[i - 1], res[i]);
        } else {
            p.from = prev.to;
            p.to = qMax(p.to, prev.to);
        }
    }
    if (where) {
        *where = notes.isEmpty() ? QObject::tr("the file has all of this already") : notes.join(", ");
    }
    return res;
}

QStringList LispAiEdit::changedGlobals(const QList<Part> &parts) const
{
    QStringList res;
    if (!hasSelection()) {
        return res;
    }
    const auto forms = formsOf(file);
    const auto used = LispAiIndex::symbols(selection());
    for (const auto &p: parts) {
        for (const auto &f: forms) {
            const QString name = definedName(f);
            // Not the definition that the selection is in, as the new code can be all of that
            const bool around = f.start <= from && to <= f.end;
            if (!name.isEmpty() && !around && p.from <= f.start && f.end <= p.to && !(from <= f.start && f.end <= to) &&
                    symbolAt(f, 0) != "defun" && !used.contains(name)) {
                res.append(name);
            }
        }
    }
    return res;
}

QString LispAiEdit::applied(const QList<Part> &parts) const
{
    QString res = file;
    for (int i = parts.size() - 1; i >= 0; i--) {
        res.replace(parts.at(i).from, parts.at(i).to - parts.at(i).from, parts.at(i).text);
    }
    return res;
}

QList<LispAiCheck::Issue> LispAiEdit::problems(const QString &context, const QString &platform, const QString &firmware,
                                               QStringList *outside) const
{
    static const QRegularExpression unknown("`([^`]+)` is (?:used but is not defined in the code or the documentation|not a "
                                            "LispBM or VESC function and it is not defined in the code)");
    static const QRegularExpression similar("Similar functions that exist: \\(?([^ ,.()]+)");
    const int first = hasSelection() ? line() : 0;
    const int last = hasSelection() ? first + selection().count('\n') : INT_MAX;

    QList<LispAiCheck::Issue> res;
    for (const auto &i: LispAiCheck::check(file, context, platform, firmware)) {
        // Nothing else is checked when there is a syntax error, so that one counts for a selection too
        if (i.line > 0 && (i.line < first || i.line > last) && !i.text.startsWith("Syntax error")) {
            continue;
        }

        auto m = unknown.match(i.text);
        if (!m.hasMatch()) {
            res.append(i);
            continue;
        }

        // A name that starts as that of a function is probably a mistake. The others are often defined in the file that
        // loads this one, which is not known here.
        const QString name = m.captured(1);
        const QString like = similar.match(i.text).captured(1);
        int same = 0;
        while (same < qMin(name.size(), like.size()) && name.at(same) == like.at(same)) {
            same++;
        }
        if (same * 10 >= qMax(name.size(), like.size()) * 6 || i.text.endsWith(" instead.")) {
            res.append(i);
        } else if (!outside->contains("`" + name + "`")) {
            outside->append("`" + name + "`");
        }
    }
    return res;
}

bool LispAiEdit::isInside() const
{
    return hasSelection() || !enclosing().isEmpty();
}

bool LispAiEdit::isAbout(const QString &request) const
{
    // A short file costs little to show, and new code has to fit to what it has
    if (isEmpty() || isInside() || file.size() < 1500) {
        return !isEmpty();
    }

    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression words("\\b(here|this|instead|also|existing|already|no longer|any ?more|change|modify|replace|"
                                          "remove|rename|fix|make (it|the)|add .* to the|(the|my) (file|code|script|program|"
                                          "loop|function))\\b", opt);
    if (words.match(request).hasMatch()) {
        return true;
    }

    // The names that the file defines and the words in its comments, except those that are in most requests
    static const QSet<QString> common = {"speed", "motor", "current", "voltage", "battery", "temperature", "value", "values",
        "second", "seconds", "print", "every", "which", "after", "above", "below", "while", "there", "percent", "times",
        "first", "their", "these", "where", "about", "using"};
    static const QRegularExpression word("[a-z][a-z0-9]{4,}");
    static const QRegularExpression comment(";([^\n]*)");
    const QString req = " " + request.toLower().replace(QRegularExpression("[^a-z0-9]+"), " ") + " ";
    for (const auto &f: formsOf(file)) {
        QString name = definedName(f);
        if (name.size() > 3 && !common.contains(name) && (req.contains(" " + QString(name).replace('-', ' ') + " ") ||
                                                          request.contains(name))) {
            return true;
        }
    }
    auto it = comment.globalMatch(file.toLower());
    while (it.hasNext()) {
        auto w = word.globalMatch(it.next().captured(1));
        while (w.hasNext()) {
            QString c = w.next().captured();
            if (!common.contains(c) && req.contains(" " + c + " ")) {
                return true;
            }
        }
    }
    return false;
}

bool LispAiEdit::isInLoop() const
{
    auto p = place();
    int pos = hasSelection() ? from : p.pos;
    bool res = false;
    std::function<void(const Node&)> find = [&](const Node &n) {
        if (n.start < pos && pos < n.end) {
            const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
            res = (res && h != "defun" && h != "fn") || isEndless(n, true);
            for (const auto &k: n.kids) {
                find(k);
            }
        }
    };
    for (const auto &f: formsOf(file)) {
        find(f);
    }
    return res;
}

QString LispAiEdit::withThreads(const QString &code) const
{
    const int end = hasSelection() ? to : place().pos;
    bool more = false;
    for (const auto &f: formsOf(file)) {
        if (f.start < from && from < f.end) {
            return code;
        }
        more = more || f.start >= end;
        if (hasSelection() && from <= f.start && f.end <= to && isEndless(f)) {
            return code;
        }
    }

    QString res = code;
    auto forms = formsOf(code);
    for (int i = forms.size() - 1; more && i >= 0; i--) {
        // A new version of the main loop of the file stays as it is
        auto p = parts(textOf(code, forms.at(i)));
        if (isEndless(forms.at(i)) && p.size() == 1 && p.first().text.contains("loopwhile") &&
                !(p.first().from < p.first().to && !hasSelection() && file.mid(p.first().from, 10) == "(loopwhile")) {
            const Node &cond = forms.at(i).kids.at(1);
            res.replace(cond.start, cond.end - cond.start, "150 t");
            res.insert(forms.at(i).kids.first().end, "-thd");
        }
    }
    return res;
}

QString LispAiEdit::enclosing() const
{
    for (const auto &f: formsOf(file)) {
        if (f.start < from && from < f.end) {
            return textOf(file, f);
        }
    }
    return QString();
}

QString LispAiEdit::view(int maxChars, const QString &request) const
{
    int pos = from;
    int end = to;
    QString mark = "<selected code>";
    if (!hasSelection()) {
        auto p = place();
        pos = p.pos;
        end = p.to;
        mark = QString(p.indent, ' ') + "; <new code goes here>";
        if (p.where == Place::Below) {
            mark.prepend('\n');
        } else if (p.where == Place::Above) {
            mark.append('\n');
        }
    }

    // Pieces of the file that are left whole, shortened or left out: the expressions with what is before them
    struct Piece {
        int from;
        int to;
        int formStart;
        double score;
    };
    QVector<Piece> pieces;
    auto forms = formsOf(file);
    QStringList wanted = LispAiIndex::symbols(selection() + " " + enclosing() + " " + QString(request).remove('.'));
    int last = 0;
    for (const auto &f: forms) {
        int e = lineEnd(file, f.end);
        // Not a second piece for a line that has two expressions
        if (e <= last) {
            continue;
        }
        double score = 1.0 / (2.0 + qAbs(f.start - pos) / 1000.0);
        QString name = definedName(f);
        if (!name.isEmpty() && wanted.contains(name)) {
            score += 1.0;
        }
        pieces.append({last, e, f.start, score});
        last = e;
    }
    if (pieces.isEmpty() || last < file.size()) {
        pieces.append({last, int(file.size()), last, 0.4});
    }

    // The piece with the place is always there. A selection can go over several of them.
    int here = 0;
    while (here < pieces.size() - 1 && pieces.at(here).to < pos) {
        here++;
    }
    while (here < pieces.size() - 1 && pieces.at(here).to < end) {
        pieces[here].to = pieces.at(here + 1).to;
        pieces.remove(here + 1);
    }
    pieces[here].score += 5.0;

    QVector<int> order;
    for (int i = 0; i < pieces.size(); i++) {
        order.append(i);
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return pieces[a].score > pieces[b].score; });

    // The start of an expression takes at most 60 characters, which each of them gets first
    auto shortOf = [&](const Piece &p) {
        QString line = file.mid(p.formStart, qMin(p.to, lineEnd(file, p.formStart)) - p.formStart).trimmed();
        bool whole = p.formStart + line.size() >= p.to;
        return whole && line.size() <= 60 ? "\n" + line : (line.isEmpty() ? QString() : "\n" + line.left(56) + " ...");
    };
    QVector<QString> text(pieces.size());
    int size = 0;
    for (int i = 0; i < pieces.size(); i++) {
        text[i] = shortOf(pieces.at(i));
        size += text.at(i).size();
    }
    for (int i = order.size() - 1; i >= 0 && size > maxChars; i--) {
        size -= text.at(order.at(i)).size();
        text[order.at(i)].clear();
    }
    for (int i: order) {
        const Piece &p = pieces.at(i);
        QString whole = file.mid(p.from, p.to - p.from);
        if (i == here) {
            int a = pos - p.from;
            int b = end - p.from;
            if (whole.size() > maxChars) {
                // Only the lines around the place
                int cutA = qMax(0, a - maxChars / 2);
                int cutB = qMin(int(whole.size()), b + maxChars / 2);
                cutA = cutA > 0 ? lineStart(whole, cutA) : 0;
                cutB = lineEnd(whole, cutB);
                whole = (cutA > 0 ? "; ...\n" : "") + whole.mid(cutA, a - cutA) + mark + whole.mid(b, cutB - b) +
                        (cutB < whole.size() ? "\n; ..." : "");
            } else {
                whole = whole.left(a) + mark + whole.mid(b);
            }
            size += whole.size() - text.at(i).size();
            text[i] = whole;
        } else if (size + whole.size() - text.at(i).size() <= maxChars) {
            size += whole.size() - text.at(i).size();
            text[i] = whole;
        }
    }

    QString res;
    for (const auto &t: text) {
        res += t;
    }
    while (res.startsWith('\n')) {
        res.remove(0, 1);
    }
    return res;
}

// ---------------------------------------------------------------------------------------------------------------
// Prompts
// ---------------------------------------------------------------------------------------------------------------

QList<LispAiTask> LispAiPrompt::tasks()
{
    QList<LispAiTask> res;

    {
        LispAiTask t;
        t.id = "ask";
        t.name = QObject::tr("Write");
        t.placeholder = QObject::tr("What should the code do? For example: print the motor temperature every second");
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "explain";
        t.name = QObject::tr("Explain");
        t.placeholder = QObject::tr("Optional: what do you want to know about the selected code or the file?");
        // Asked for bugs and risks, small models make them up. The check finds the ones that are certain.
        t.instruction = "Explain the code to someone who knows VESC but did not write it. Start with one or two "
                        "sentences about what it is for. Then give a list of at most ten short lines, one for each "
                        "function or loop, or for each step when there are none, with the numbers and units that "
                        "matter. Put similar ones in one line and name nothing twice. Use at most 150 words. Do not repeat the code, and leave out line "
                        "numbers, advice, risks and possible improvements.";
        t.usesCode = true;
        t.writesCode = false;
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "dbc";
        t.name = QObject::tr("CAN from a DBC file");
        t.placeholder = QObject::tr("Optional: what to do with the messages, for example send the speed every 100 ms");
        t.instruction = "The code below was made from a DBC file and is correct: use its functions as they are "
                        "and do not change them. Write the code that the request asks for, which calls them. "
                        "Give only the new code.";
        t.symbols = QStringList({"can-send-sid", "can-send-eid", "event-enable"});
        t.usesCode = true;
        res.append(t);
    }

    // Chosen from the request with taskFor

    {
        LispAiTask t;
        t.id = "throttle";
        t.instruction = "Write a script that reads the throttle and drives the motor through a custom throttle "
                        "curve. (get-adc 0) gives the voltage of ADC1 and (get-adc-decoded 0) the throttle from 0.0 "
                        "to 1.0 as the ADC app maps it. Use the voltage when the request has a voltage range. In a loop "
                        "at 100 Hz, take the output from the app with (app-disable-output 100) in every iteration "
                        "and command the motor with (set-current-rel x). Command (set-current-rel 0.0) when the "
                        "throttle is released.";
        t.symbols = QStringList({"get-adc-decoded", "throttle-curve", "app-disable-output", "set-current-rel",
                                 "loopwhile-thd"});
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "filter";
        t.instruction = "Write a digital filter. Run it at a fixed rate in a loop with (sleep dt), keep the "
                        "filter state in global variables made with def, and use floats everywhere. For a "
                        "first-order low-pass filter with cut-off fc: alpha = dt / (dt + 1 / (2 pi fc)) and "
                        "y = y + alpha (x - y). Say how the rate and the cut-off frequency relate.";
        t.symbols = QStringList({"sleep", "loopwhile-thd"});
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "plot";
        t.instruction = "Write code that plots data in the Experiment Plot tab below the editor. Start with "
                        "(plot-init \"x-name\" \"y-name\"), add one graph per signal with (plot-add-graph "
                        "\"name\"), and in a loop select each graph with (plot-set-graph index) and send a point "
                        "with (plot-send-points x y). To plot a against b, x is the signal b and y the signal a, without "
                        "the time. To plot over time, x is (secs-since start) with start from (systime). Sleep "
                        "between the points, for example (sleep 0.05).";
        t.symbols = QStringList({"plot-init", "plot-add-graph", "plot-set-graph", "plot-send-points",
                                 "secs-since", "systime"});
        t.sections = QStringList({"Plotting"});
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "hillhold";
        t.instruction = "Write a hill hold for an electric vehicle: when it is almost stopped (small (get-rpm)) "
                        "and the throttle is released, hold it still, and give the control back to the app as "
                        "soon as the throttle is used. Hold with (set-handbrake current), an open loop current "
                        "that holds even at zero speed. While holding, call (app-disable-output 100) in every "
                        "iteration so that the app does not fight the script, and stop holding with "
                        "(app-disable-output 0). Limit the holding time and the current so that the motor does "
                        "not overheat. Run the loop at about 100 Hz.";
        t.symbols = QStringList({"get-rpm", "get-adc-decoded", "set-handbrake", "app-disable-output",
                                 "secs-since", "systime"});
        res.append(t);
    }

    return res;
}

LispAiTask LispAiPrompt::task(const QString &id)
{
    for (const auto &t: tasks()) {
        if (t.id == id) {
            return t;
        }
    }
    return LispAiTask();
}

LispAiTask LispAiPrompt::taskFor(const LispAiTask &t, const QString &request, const LispAiEdit &edit)
{
    // A change of code follows that code instead
    if (t.id != "ask" || edit.isInside()) {
        return t;
    }

    // The first that matches
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QVector<QPair<QString, QRegularExpression>> topics = {
        {"hillhold", QRegularExpression("\\bhill\\W?(hold|start|assist)|\\broll(s|ing)? (back|away)\\b|"
                                        "\\bhold(s|ing)?\\b(?! (the |a )?(pin|output|value|last|button|state))"
                                        ".*\\b(stand(s|ing)?\\W?still|slopes?|hills?|inclines?)\\b", opt)},
        {"plot", QRegularExpression("\\b(plot\\w*|graphs?|charts?)\\b", opt)},
        {"throttle", QRegularExpression("\\bthrottle (curve|map\\w*|table|response)\\b|"
                                        "\\b(soft|gentl|smooth|progressive|linear|aggressive|expo|cubic)\\w* throttle\\b|"
                                        "\\b(throttle|adc ?\\d?|ppm|joystick|pedal)\\b.*\\b(curve|expo\\w*|cubic)\\b|"
                                        "\\b(curve|expo\\w*|cubic)\\b.*\\b(throttle|adc ?\\d?|ppm|joystick|pedal)\\b|"
                                        "^\\W*((a|make|write|use|the|custom|simple) )*throttle\\b(?! (is|was|value|position)\\b)"
                                        "(?! (to|over|via|on) (the )?(can|uart|ble|bluetooth|display|plot|log|servo)\\b)|"
                                        "[,.:;] *throttle (on|from|via)\\b", opt)},
        {"filter", QRegularExpression("\\b(low|high|band)\\W?pass\\b|\\bfilter\\w*\\b(?!.*\\b(frames?|messages?|ids?)\\b)|"
                                      "\\bmedian\\b|\\b(moving|running|rolling) (average|mean)\\b|\\bsmooth(ed|ing)?\\b(?! start)|"
                                      "\\baverage (of|over) the last\\b", opt)}};

    // Not what the request does without
    static const QRegularExpression without("\\b(instead of|rather than|without|not|no|don'?t|remove|stop)\\b[^,.;]*", opt);
    const QString wanted = QString(request).remove(without);
    for (const auto &p: topics) {
        // A graph that the code draws on a display is not a plot in VESC Tool
        if (p.second.match(wanted).hasMatch() && !(p.first == "plot" && drawsOnDisplay(wanted))) {
            return task(p.first);
        }
    }
    return t;
}

namespace {
// A text of the prompts for a model that writes C: what is in ( ) and starts with a function of the reference is a call
// of LispBM, which gets the form of C
QString proseInC(const QString &text)
{
    static const QRegularExpression callRx("\\(([^\\s()]+)(?: [^()]*)?\\)");
    QString res;
    int last = 0;
    auto it = callRx.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const bool call = LispAiIndex::instance().function(m.captured(1));
        res += text.mid(last, m.capturedStart() - last) + (call ? "`" + m.captured() + "`" : m.captured());
        last = m.capturedEnd();
    }
    return LispAiCheck::inCTerms(res + text.mid(last)).remove('`');
}

QString commonSignals()
{
    return "Common signals and commands of a motor controller:\n"
           "- (get-speed) is the vehicle speed in m/s, times 3.6 is km/h. (get-rpm) is the ERPM.\n"
           "- (get-current) is the motor current and (get-current-in) the battery current in A. (get-vin) is the "
           "battery voltage. Battery power in W is (* (get-vin) (get-current-in)).\n"
           "- (get-duty) is -1.0 to 1.0, times 100 is percent. (get-batt) is the battery level from 0.0 to 1.0.\n"
           "- (get-temp-mot) and (get-temp-fet) are in degrees C.\n"
           "- (get-adc 0) is the voltage on ADC1 and (get-adc 1) that on ADC2. (get-adc-decoded 0) is not a voltage "
           "but the throttle from 0.0 to 1.0. (get-ppm) is -1.0 to 1.0.\n"
           "- (set-current-rel x) drives with -1.0 to 1.0 of the maximum current, so divide percent by 100.0. "
           "(set-current x) drives in A, "
           "(set-brake x) brakes in A and (set-handbrake x) holds in A at standstill.\n"
           "- (conf-set 'l-current-max-scale x) scales the maximum motor current with 0.0 to 1.0.\n"
           "- Functions that start with canget- and canset- are only for other devices on the CAN-bus.\n\n";
}
}

QString LispAiPrompt::systemPrompt(bool edit, bool explain)
{
    QString res = "You are an assistant in VESC Tool, the configuration tool for VESC motor controllers. You write and "
           "explain LispBM code that runs on VESC motor controllers (ESC) and on VESC Express.\n\n"
           "LispBM is a small Lisp with its own rules:\n"
           "- Globals are made with (def name value) and changed with (setq name value).\n"
           "- Functions are made with (defun name (args) body).\n"
           "- Several expressions are grouped in { }, which is the same as progn. Inside { } locals are made "
           "with (var name value). There is also (let ((a 1) (b 2)) body).\n"
           "- if takes one condition, one then-expression and one else-expression. Use { } for more.\n"
           "- Loops: (loopwhile cond body), (looprange i 0 10 body), (loopforeach x lst body). A loop in its "
           "own thread: (loopwhile-thd 150 t body). Every endless loop must sleep. sleep takes seconds: "
           "(sleep 1.0) runs the loop once per second and (sleep 0.01) at 100 Hz. sleep only pauses the "
           "script, the motor control continues.\n"

           "- The bodies of functions, let and loops are one expression, so put several in { }.\n"
           "- Only nil is false, 0 is true. Use t and nil for flags.\n"
           "- 1 is an integer and 1.0 is a float. Division of integers truncates, so use floats for math.\n"
           "- Text: (str-merge \"a\" (to-str x)). Print with (print ...).\n"
           "- Comments start with ; and are one short line. They say what the code does, never what you consider "
           "or doubt.\n"
           "- There is no setf, incf, defvar, dotimes, format or other function from Common Lisp, Scheme or "
           "Clojure unless the reference lists it.\n\n" + commonSignals();
    if (explain) {
        // The reference is never complete, and small models call everything that is not in it undefined
        return res + "The reference that you get is a small part of the documentation. LispBM and VESC have many more "
                     "functions, so a function that is not in it is not an error. VESC Tool has checked the code against "
                     "the complete list and gives you the result. Call a function undefined only when that result says "
                     "so.\n"
                     "Answer in few words, without an introduction, headings or a summary at the end. The user sees the "
                     "result of the check, so do not repeat it. When you do not know what something does, say that "
                     "instead of guessing.";
    }
    res += "Only use functions that are in this text, in the reference that you get or that the code defines. If something "
           "cannot be done with them, say so instead of making up a function.\n"
           "When you write code, first say in ";
    if (edit) {
        return res + "one or two short lines what changes, with the numbers and units. Then give only the code that "
                     "goes in the file in one ```lisp block, and nothing after it. Do exactly what is asked and "
                     "nothing else: keep all other behavior, names and values of the file, and add no motor "
                     "commands, limits or functions that nobody asked for.";
    }
    return res + "two to four short lines which signals in which units, which "
                 "numbers and which timing the request needs. Then give the complete code in one ```lisp block, and "
                 "nothing after it. Write the shortest code that does what is asked, without extra features.";
}

namespace {

// Reference for a prompt, from the most important to the least, until the budget is used
class Reference
{
public:
    // hardware is text that can name the controller that the code is for
    Reference(int budget, QStringList *used, const QString &platform, const QString &firmware, const QString &hardware) :
        mBudget(budget), mUsed(used), mPlatform(platform), mFirmware(firmware), mHardware(hardware) {}

    QString text;
    // If it has something that only a controller has, or a library among the packages. The documentation of those has
    // its examples in LispBM.
    bool lispOnly = false;

    void add(const LispAiIndex::Chunk *c, int maxChars) {
        // Of a function with an entry for each platform, the one for this platform
        if (c && c->kind == LispAiIndex::Function) {
            c = mIndex.function(c->name, mPlatform);
        }
        if (!c || mHave.contains(c) || !LispAiIndex::isAvailable(*c, mPlatform, mFirmware)) {
            return;
        }
        QString key = c->kind == LispAiIndex::Example ? c->source + ": " + c->name : c->name;
        if (mUsed && mUsed->contains(key)) {
            return;
        }
        QString r = mIndex.render(c, maxChars);
        if (text.size() + r.size() > mBudget) {
            return;
        }
        mHave.insert(c);
        text += r + "\n\n";
        lispOnly = lispOnly || !c->hardware.isEmpty();
        if (mUsed) {
            mUsed->append(key);
        }
    }

    // What the topics of the request need. Names that start with # are sections.
    void addTopics(const QStringList &names) {
        for (const auto &n: names) {
            if (n.startsWith('#')) {
                add(mIndex.section(n.mid(1), mPlatform), 1700);
            } else {
                add(mIndex.function(n), 500);
            }
        }
    }

    // The libraries among the packages that the request names
    void addLibraries(const QString &request) {
        for (const auto &c: mIndex.libraryParts(request)) {
            add(c, 900);
            lispOnly = true;
        }
    }

    // What only a controller has, when the request is about that. A controller that the request or the file names is
    // taken as the connected one: its name alone does not bring its page, as most requests that name a controller are
    // about something that all of them have, such as the motor temperature.
    void addHardware(const QString &request, const QString &file) {
        const QString have = mHardware + " " + request + " " + file;
        QString names;
        // One of its functions in the request or the file names it
        for (const auto &name: LispAiIndex::symbols(request + " " + file)) {
            auto f = mIndex.function(name);
            if (f && !f->hardware.isEmpty()) {
                names += " " + f->hardware;
            }
        }
        // The connected one: the function that fits the request best is one that only it has, or the request has a
        // word that its page is found by. Not when its function is among the three best, as that brought the wheel
        // speed sensor to every tenth request that has nothing to do with it, for words such as second and turn.
        // The name of the controller does not count there: the entries of its functions have it, and the supply of
        // the Maxim would be the best one for its motor temperature.
        for (const auto &h: mIndex.search(mIndex.withoutHardware(request), {LispAiIndex::Function}, 1, mPlatform,
                                          mFirmware, have)) {
            names += " " + h.chunk->hardware;
        }
        names += " " + mIndex.hardwareAbout(request, have);
        // The searches below only find what a controller has when it is named here
        mNamed = names;

        // Of its page what fits about as well as the best, so that a common word such as second does not bring
        // everything, and two of its examples
        QVector<const LispAiIndex::Chunk*> texts;
        QVector<const LispAiIndex::Chunk*> examples;
        double best = 0.0;
        for (const auto &h: mIndex.search(request, {LispAiIndex::Function, LispAiIndex::Section}, 1000, mPlatform,
                                          mFirmware, names)) {
            if (!h.chunk->hardware.isEmpty() && texts.size() < 4 && h.score >= 0.5 * best) {
                best = qMax(best, h.score);
                texts.append(h.chunk);
            }
        }
        best = 0.0;
        for (const auto &h: mIndex.search(request, {LispAiIndex::Example}, 1000, mPlatform, mFirmware, names)) {
            if (!h.chunk->hardware.isEmpty() && examples.size() < 2 && h.score >= 0.5 * best) {
                best = qMax(best, h.score);
                examples.append(h.chunk);
            }
        }

        // First the functions of the controller that those use, as code is of no use without what its functions take.
        // Then its other functions, at most six in all, when it has few of its own: a word such as blinker tells
        // that the request is about the controller but not which of them it needs. Of more than three, such as
        // those for the supplies of the 39-pin connector, only the ones that the texts name are of use.
        QVector<const LispAiIndex::Chunk*> functions;
        for (const auto &c: texts + examples) {
            if (c->kind == LispAiIndex::Function) {
                continue;
            }
            for (const auto &name: LispAiIndex::symbols(c->text)) {
                auto f = mIndex.function(name);
                if (f && !f->hardware.isEmpty() && !functions.contains(f)) {
                    functions.append(f);
                }
            }
        }
        const auto own = mIndex.hardwareFunctions(names);
        for (const auto &f: own) {
            if (own.size() <= 3 && !functions.contains(f)) {
                functions.append(f);
            }
        }
        for (const auto &f: functions.mid(0, 6)) {
            add(f, 1000);
        }
        for (const auto &c: texts) {
            add(c, 1000);
        }
        for (const auto &c: examples) {
            add(c, 1400);
        }
    }

    // Interleaved, so that a small budget still gets some of each kind
    void search(const QString &query, int functions, int examples, bool texts = true) {
        // Functions for other devices and for GPS have names like those for the motor controller itself
        static const QRegularExpression otherRx("\\b(other|another|slave|second|both|all|dual|remote|devices?)\\b",
                                                QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression gpsRx("\\b(gps|gnss|position|location)\\b",
                                              QRegularExpression::CaseInsensitiveOption);
        bool other = otherRx.match(query).hasMatch();
        bool gps = gpsRx.match(query).hasMatch();
        QVector<LispAiIndex::Hit> f;
        for (const auto &h: mIndex.search(query, {LispAiIndex::Function}, functions * 3, mPlatform, mFirmware,
                                          mNamed)) {
            const QString &n = h.chunk->name;
            if (f.size() < functions && (other || !(n.startsWith("canget-") || n.startsWith("canset-"))) &&
                    (gps || !n.startsWith("gnss-"))) {
                f.append(h);
            }
        }
        auto s = mIndex.search(query, {LispAiIndex::Section}, 1, mPlatform, mFirmware, mNamed);
        auto e = mIndex.search(query, {LispAiIndex::Example}, examples, mPlatform, mFirmware);
        auto g = mIndex.search(query, {LispAiIndex::Glossary}, 1, mPlatform, mFirmware);
        if (!texts) {
            s.clear();
            g.clear();
        }

        for (int i = 0; i < functions; i++) {
            if (i < f.size()) {
                add(f.at(i).chunk, 500);
            }
            if (i == 1 && !s.isEmpty()) {
                add(s.first().chunk, 1200);
            }
            if (i < e.size()) {
                add(e.at(i).chunk, 1400);
            }
            if (i == 2 && !g.isEmpty() && g.first().score > 8.0) {
                add(g.first().chunk, 600);
            }
        }
    }

private:
    LispAiIndex &mIndex = LispAiIndex::instance();
    int mBudget;
    QStringList *mUsed;
    QString mPlatform;
    QString mFirmware;
    QString mHardware;
    // The request, the file and the controllers that addHardware found the request to be about. Empty until then,
    // which names none.
    QString mNamed;
    QSet<const LispAiIndex::Chunk*> mHave;
};

// What common requests need. The words of a request often do not appear in the names or the documentation of the
// functions, such as LED and gpio-write.
// Whether a request is about drawing on a display. Not the verb, as in display the speed, and not a display that
// gets its values over the CAN-bus.
bool drawsOnDisplay(const QString &request)
{
    static const QRegularExpression rx(
                "\\b(the|a|an|my|this|its|oled|lcd|tft|colou?r|small|round) (\\d+ ?x ?\\d+ )?(\\w+ )?"
                "(display|screen)\\b(?! (over|via|on|with|through|by) (the )?(can|uart|serial|ble|bluetooth|wifi)\\b)|"
                "(?<!fuel )\\b(gauge|speedometer)\\b", QRegularExpression::CaseInsensitiveOption);
    return rx.match(request).hasMatch();
}

QStringList topicFunctions(const QString &request)
{
    static const QVector<QPair<QString, QStringList>> topics = {
        {"\\b(receiv\\w*|react\\w*|listen\\w*|decode\\w*|sends)\\b.*\\b(can|frames?)\\b|"
         "\\b(can|frames?)\\b.*\\b(arriv\\w*|receiv\\w*|comes?|came)\\b", {"#Events", "bufget-u8", "bufget-i16"}},
        {"\\b(led|blink|relay|gpio|pin|output pin|switch|button)\\w*", {"gpio-configure", "gpio-write", "gpio-read"}},
        {"\\b(battery|input|supply)( pack)? voltage|\\bvin\\b", {"get-vin"}},
        {"\\b(battery level|state of charge|soc)\\b", {"get-batt"}},
        {"\\bmotor temp", {"get-temp-mot"}},
        {"\\b(mosfet|fet|controller|esc) temp", {"get-temp-fet"}},
        {"\\b(speed|km/?h|mph)\\b", {"get-speed"}},
        {"\\be?rpm\\b", {"get-rpm"}},
        {"\\bduty\\b", {"get-duty"}},
        {"\\bmotor current\\b", {"get-current"}},
        {"\\b(battery|input) current\\b", {"get-current-in"}},
        {"\\b(distance|odometer|trip)\\b", {"get-dist", "get-dist-abs"}},
        {"\\b(amp|watt)[- ]?hours?\\b|\\b[aw]h\\b", {"get-ah", "get-wh"}},
        {"\\b(send|transmit|broadcast)(ing)?\\b.*\\b(can\\b|(standard|extended) id\\b)|\\bcan\\b.*\\bsend(ing)?\\b",
         {"can-send-sid", "can-send-eid", "bufcreate", "bufset-i16"}},
        {"\\b(own|its|my|local) (can[- ])?id\\b|\\bid of (this|the|my) (controller|vesc|esc|device|unit|motor)\\b",
         {"can-local-id"}},
        {"\\b(eeprom|stor(e|ed|ing)|sav(e|ed|ing)|remember\\w*|persist\\w*|power ?cycles?|power(ed)? off|reboots?|"
         "non-?volatile)\\b", {"eeprom-store-i", "eeprom-read-i", "eeprom-store-f", "eeprom-read-f"}},
        {"\\badc", {"get-adc", "get-adc-decoded"}},
        {"\\b(drive|relative|percent of the|control) .*current|\\bmotor current from\\b", {"set-current-rel"}},
        {"\\bbrak(e|ing)\\b", {"set-brake", "set-brake-rel"}},
        {"\\bppm\\b(?!-)", {"get-ppm"}},
        {"\\b(uart|serial)\\b", {"uart-start", "uart-write", "uart-read"}},
        {"\\bi2c\\b", {"i2c-start", "i2c-tx-rx"}},
        {"\\b(imu|pitch|roll|lean|tilt)\\b", {"get-imu-rpy"}},
        {"\\b(servo)\\b", {"set-servo"}},
        {"\\b(beep|sound|tone|horn)\\b", {"foc-beep"}},
        {"\\b(plot\\w*|graphs?|charts?)\\b", {"plot-init", "plot-add-graph", "plot-set-graph", "plot-send-points"}},
        {"\\b(seconds?|time|elapsed|timer|once every|at most)\\b", {"systime", "secs-since"}},
    };

    QStringList res;
    for (const auto &t: topics) {
        if (QRegularExpression(t.first, QRegularExpression::CaseInsensitiveOption).match(request).hasMatch()) {
            res += t.second;
        }
    }
    if (drawsOnDisplay(request)) {
        res += QStringList({"img-buffer", "disp-render", "img-text"});
    }
    res.removeDuplicates();
    return res;
}

// Short examples that run, for what is often asked. Small models follow them closely, while pieces of packages that
// only share words with the request lead them astray. Each file starts with its title and when to use it, as a
// regular expression for the request and the ID of the task.
struct Recipe {
    QString title;
    QRegularExpression when;
    QString code;
    // A function to use in code and not a way to do something, from a file with util_ at the start of its name
    bool helper = false;
    // For drawing on a display, from a file with disp_ at the start of its name
    bool display = false;
    QString file;
    // The same in C, from a file with the same name that ends with .c, for requests that are answered in C
    QString c;
};

const QVector<Recipe> &recipes()
{
    static const QVector<Recipe> list = []() {
        QVector<Recipe> res;
        QDir dir(":/res/LispBM/Assistant");
        for (const auto &name: dir.entryList({"*.lisp"}, QDir::Files, QDir::Name)) {
            QFile f(dir.filePath(name));
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            QString text = QString::fromUtf8(f.readAll());
            Recipe r;
            r.title = text.section('\n', 0, 0).mid(2);
            r.when = QRegularExpression(text.section('\n', 1, 1).section("when: ", 1),
                                        QRegularExpression::CaseInsensitiveOption);
            r.code = text.section('\n', 2).trimmed();
            r.helper = name.startsWith("util_");
            r.display = name.startsWith("disp_");
            r.file = name;
            QFile c(dir.filePath(QString(name).replace(".lisp", ".c")));
            if (c.open(QIODevice::ReadOnly)) {
                r.c = QString::fromUtf8(c.readAll()).trimmed();
            }
            res.append(r);
        }
        return res;
    }();
    return list;
}

// If one of the recipes has the name as a symbol
bool recipeHasSymbol(const QString &name)
{
    return std::any_of(recipes().begin(), recipes().end(), [&](const Recipe &r) {
        return r.code.contains("'" + name) || r.code.contains("'(" + name);
    });
}

// The functions of the helper recipes by their names
QVector<QPair<QString, QString>> helperFunctions()
{
    QVector<QPair<QString, QString>> res;
    for (const auto &r: recipes()) {
        for (const auto &f: r.helper ? Reader(r.code).readAll() : QVector<Node>()) {
            if (symbolAt(f, 0) == "defun") {
                res.append({symbolAt(f, 1), textOf(r.code, f)});
            }
        }
    }
    return res;
}

QString recipesFor(const QString &request, const QString &taskId, int num, const QString &platform, bool inC = false)
{
    // Those that match the most of the request
    QVector<QPair<int, const Recipe*>> found;
    for (const auto &r: recipes()) {
        if (inC && r.c.isEmpty()) {
            continue;
        }
        int score = r.when.match(taskId).hasMatch() ? 5 : 0;
        QSet<QString> words;
        auto it = r.when.globalMatch(request);
        while (it.hasNext()) {
            QString w = it.next().captured().toLower();
            // Several words in order say more than one
            score += words.contains(w) ? 0 : (w.contains(' ') ? 8 : 2);
            words.insert(w);
        }
        if (score > 0) {
            found.append({score, &r});
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });

    // An example for a display has all of a program, so the best one comes first. Next to it comes an example for what
    // the display shows when more than one word of the request asks for it, and else a second one for a display.
    // Not the example for another VESC: those for a display read its values themselves, and its handling of a VESC
    // that is offline got mixed in. And no helper functions, as a display is on a VESC Express, which does not have
    // the settings of the motor that the one for the speed reads.
    for (int i = 0; i < found.size(); i++) {
        if (found.at(i).second->display) {
            found.move(i, 0);
            for (int j = found.size() - 1; j > 0; j--) {
                const Recipe &r = *found.at(j).second;
                if (r.file == "can_other_esc.lisp" || (!r.display && (r.helper || found.at(j).first < 4))) {
                    found.remove(j);
                }
            }
            std::stable_sort(found.begin() + 1, found.end(), [](const auto &a, const auto &b) {
                return !a.second->display && b.second->display;
            });
            break;
        }
    }

    // Helper functions come on top of the examples, as they are short and code often needs one of each. Not one
    // for what an example has a function for, as two versions of a function end up mixed in the answer.
    static const QRegularExpression defunRx("\\(defun\\s+([^\\s()]+)");
    QString res;
    QSet<QString> defined;
    int helpers = 0;
    for (const bool helper: {false, true}) {
        for (const auto &f: found) {
            const Recipe &r = *f.second;
            QSet<QString> names;
            auto it = defunRx.globalMatch(r.code);
            while (it.hasNext()) {
                names.insert(it.next().captured(1));
            }
            if (r.helper != helper || (helper ? helpers >= 2 || names.intersects(defined) : num <= 0)) {
                continue;
            }
            // The pins of VESC Express are numbers. It does not have the names of the pins of the motor controllers,
            // which end up in its code otherwise.
            QString code = inC ? r.c : r.code;
            if (platform == "Express") {
                code.replace(inC ? "PIN_RX" : "'pin-rx", "3");
            }
            // Or the model calls the function as if LispBM had it
            res += "### " + r.title + (!helper ? "" : inC ? ". Not a function of the device, so code that uses it has "
                                                            "to define it like this" :
                                                      ". Not a part of LispBM, so code that uses it has to define it "
                                                      "like this") +
                    (inC ? "\n```c\n" : "\n```lisp\n") + code + "\n```\n\n";
            (helper ? helpers : num) += helper ? 1 : -1;
            defined += names;
        }
    }
    return res;
}

// Speeds in a request in the unit of get-speed, percent, what a curve is and the sizes of values in buffers, for the
// same reason as the times below. code is what the request is about.
QString unitsOf(const QString &request, const QString &code)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression speed("(\\d+(?:\\.\\d+)?)\\s*(km/?h|kph|mph)\\b", opt);
    static const QRegularExpression cubic("\\b(cubic|quadratic|squared?)\\b", opt);
    QStringList res;
    auto it = speed.globalMatch(request);
    // Not for a display, which shows the speed in the unit of the request
    while (it.hasNext() && !drawsOnDisplay(request)) {
        auto m = it.next();
        double v = m.captured(1).toDouble() / (m.captured(2).startsWith('m', Qt::CaseInsensitive) ? 2.23694 : 3.6);
        res.append("(get-speed) is in m/s, so " + m.captured(0) + " is " + QString::number(v, 'f', 3) + " there");
    }
    auto m = cubic.match(request);
    if (m.hasMatch()) {
        bool c = m.captured(1).toLower() == "cubic";
        res.append(QString("a %1 curve is %2 with x from 0.0 to 1.0, after the deadband if there is one")
                   .arg(c ? "cubic" : "square", c ? "(* x x x)" : "(* x x)"));
    }
    static const QRegularExpression percent("(\\bpercent\\b|%)", opt);
    static const QRegularExpression steps("\\bsteps of (\\d+(?:\\.\\d+)?) ?(percent|%)", opt);
    m = steps.match(request);
    if (m.hasMatch()) {
        res.append(m.captured(0) + " means that the number times " + QString::number(m.captured(1).toDouble() / 100.0) +
                   " is the value from 0.0 to 1.0");
    }
    // Only what the request names, as small models use all that they read
    static const QRegularExpression number("(\\d+(?:\\.\\d+)?) ?(percent|%)", opt);
    static const QRegularExpression duty("\\bduty\\b", opt);
    static const QRegularExpression throttle("\\bthrottle\\b", opt);
    if (!m.hasMatch() && percent.match(request).hasMatch()) {
        auto num = number.match(request);
        if (num.hasMatch()) {
            res.append(num.captured(0) + " is " + QString::number(num.captured(1).toDouble() / 100.0) +
                       " for values that go to 1.0");
        } else if (duty.match(request).hasMatch()) {
            res.append("(* 100.0 (get-duty)) is the duty cycle in percent");
        } else if (throttle.match(request).hasMatch()) {
            res.append("a throttle from 0.0 to 1.0 times 100.0 is percent");
        }
    }
    if (code.contains("bufget-") || code.contains("bufset-")) {
        res.append("bufget- and bufset- end with the type: u8 and i8 are one byte, u16 and i16 two, u32, i32 and f32 "
                   "four. i is signed. Big endian is the default, and 'little-endian at the end changes that, as in "
                   "(bufget-i16 data 0 'little-endian)");
    }
    return res.isEmpty() ? QString() : "Note: " + res.join("; ") + ".";
}

// The times in a request in seconds, as small models get them wrong
QString timingOf(const QString &request)
{
    static const QHash<QString, double> words = {{"once", 1.0}, {"twice", 2.0}, {"two", 2.0}, {"three", 3.0},
        {"four", 4.0}, {"five", 5.0}, {"ten", 10.0}, {"half", 0.5}, {"one", 1.0}};
    static const QString number = "(\\d+(?:\\.\\d+)?|once|twice|one|two|three|four|five|ten|half)";
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression perSecond("\\b" + number + "(?:\\s+times)?\\s+(?:per|a|every|each)\\s+second\\b", opt);
    static const QRegularExpression hz("\\b(\\d+(?:\\.\\d+)?)\\s*hz\\b", opt);
    static const QRegularExpression every("\\b(?:every|each)\\s+(?:" + number + "\\s*)?(ms|milliseconds?|s|seconds?|minutes?)\\b", opt);
    static const QRegularExpression blink("\\b(blink|flash|toggl)", opt);
    static const QRegularExpression filter("\\b(low|high|band)[- ]?pass\\b|\\bcut-?off", opt);
    // The frequency of a sound or of a signal is not how often a loop runs either
    static const QRegularExpression tone("\\b(beep\\w*|tones?|sounds?|buzz\\w*|notes?|pwm|switching|frequency of)\\b"
                                         "[^.;]*$", opt);

    auto value = [](const QString &s) {
        return s.isEmpty() ? 1.0 : words.value(s.toLower(), s.toDouble());
    };
    QStringList res;
    static const QRegularExpression limit("\\b(at most|(no|not) more (often )?than|max(imum)?)\\s+(\\w+\\s+)?$", opt);
    auto secs = [](double v) {
        QString t = QString::number(v, 'g', 4);
        if (t.contains('e')) {
            t = QString::number(v, 'f', 7);
            while (t.endsWith('0')) {
                t.chop(1);
            }
        }
        return t.contains('.') ? t : t + ".0";
    };
    auto add = [&](const QRegularExpressionMatch &match, double period) {
        QString what = match.captured(0);
        QString t = secs(period);
        // A limit on how often something happens says nothing about how often the loop runs
        if (limit.match(request.left(match.capturedStart())).hasMatch()) {
            res.append("\"" + what + "\" is a limit, so at least " + t + " seconds from one to the next, while the "
                       "loop checks more often");
            return;
        }
        QString half = secs(period / 2.0);
        res.append("\"" + what + "\" is a period of " + t + " seconds" +
                   (blink.match(request).hasMatch() ? ", so on for " + half + " and off for " + half + " seconds" :
                                                      ", which is (sleep " + t + ")"));
    };

    QString rest = request;
    auto m = every.match(rest);
    // Every second is the same as once per second, which is found below when there is a number of times
    while (m.hasMatch()) {
        if (!perSecond.match(request).hasMatch() || !m.captured(1).isEmpty()) {
            QString unit = m.captured(2).toLower();
            double f = unit.startsWith("ms") || unit.startsWith("milli") ? 0.001 : (unit.startsWith("min") ? 60.0 : 1.0);
            add(m, value(m.captured(1)) * f);
        }
        m = every.match(rest, m.capturedEnd());
    }
    m = perSecond.match(rest);
    while (m.hasMatch()) {
        if (value(m.captured(1)) > 0.0) {
            add(m, 1.0 / value(m.captured(1)));
        }
        m = perSecond.match(rest, m.capturedEnd());
    }
    m = hz.match(rest);
    // The frequency of a filter is not how often it runs
    while (m.hasMatch() && !filter.match(request).hasMatch()) {
        const double f = m.captured(1).toDouble();
        if (f > 0.0 && f <= 1000.0 && !tone.match(request.left(m.capturedStart())).hasMatch()) {
            add(m, 1.0 / f);
        }
        m = hz.match(rest, m.capturedEnd());
    }
    return res.isEmpty() ? QString() : "Timing: " + res.join("; ") + ".";
}

// Without a device the code is for an ESC, unless the request is about what only Express has
QString docPlatform(const QString &platform, const QString &request, const QString &code)
{
    static const QRegularExpression rx("\\b(express|esp32|esp-?now|wi-?fi|ble|bluetooth|display|nvs|rgb\\w*)\\b",
                                       QRegularExpression::CaseInsensitiveOption);
    if (!platform.isEmpty()) {
        return platform;
    }
    return rx.match(request + " " + code).hasMatch() ? QString() : QString("ESC");
}

QString codeBlock(QString code)
{
    if (code.size() > 8000) {
        code = code.left(8000) + "\n; ... (the rest is left out)";
    }
    return "```lisp\n" + code + "\n```\n\n";
}

// The most of the file that goes in a prompt
int fileChars()
{
    return qEnvironmentVariableIsSet("LISPAI_FILE_CHARS") ? qEnvironmentVariableIntValue("LISPAI_FILE_CHARS") : 4000;
}

QString fileMessage(const LispAiEdit &edit, const QString &view)
{
    if (!edit.hasSelection()) {
        return "The file in the editor:\n" + codeBlock(view);
    }
    return (view == "<selected code>" ? QString() : "The file in the editor, with <selected code> in place of the "
                                                   "selected code:\n" + codeBlock(view)) +
            "The selected code in the editor:\n" + codeBlock(edit.selection());
}

// The definitions in imported files of what the code uses, with the comments above them, as F1 shows in the editor, and
// of what those use. Short functions are whole, as the model does not see those files otherwise.
QString importedDefinitions(QStringList names, const QString &context, int maxChars)
{
    const int begin = context.indexOf(LispAiCheck::fileMark());
    if (begin < 0) {
        return QString();
    }

    const QString code = context.mid(begin);
    const auto forms = formsOf(code);
    QHash<QString, int> defs;
    for (int i = forms.size() - 1; i >= 0; i--) {
        defs.insert(definedName(forms.at(i)), i);
    }
    defs.remove(QString());

    QString res;
    QStringList others;
    QSet<QString> have;
    const int direct = names.size();
    for (int i = 0; i < names.size(); i++) {
        const QString name = names.at(i);
        if (have.contains(name) || !defs.contains(name)) {
            continue;
        }
        have.insert(name);

        const Node &f = forms.at(defs.value(name));
        int start = lineStart(code, f.start);
        QString text = code.mid(start, f.end - start);
        if (text.size() > 600) {
            text = text.section('\n', 0, 2) + "\n    ; ... (the rest is left out)";
        }
        const QString uses = text;
        while (start > 0) {
            int prev = lineStart(code, start - 1);
            QString line = code.mid(prev, start - prev - 1);
            if (!line.trimmed().startsWith(';') || line.startsWith(LispAiCheck::fileMark())) {
                break;
            }
            text.prepend(line + "\n");
            start = prev;
        }

        const int mark = code.lastIndexOf(LispAiCheck::fileMark(), f.start) + LispAiCheck::fileMark().size();
        const QString file = code.mid(mark, code.indexOf('\n', mark) - mark);
        text = "; In " + file + "\n" + text + "\n\n";
        if (res.size() + text.size() <= maxChars) {
            res += text;
            if (i < direct) {
                names += LispAiIndex::symbols(uses);
            }
        } else if (others.size() < 30) {
            others.append(name + " (" + file + ")");
        }
    }

    if (!res.isEmpty()) {
        res = "Definitions from the files that are imported:\n```lisp\n" + res.trimmed() + "\n```\n\n";
    }
    if (!others.isEmpty()) {
        res += (res.isEmpty() ? "Defined in the files that are imported: " : "Also defined in them: ") +
                others.join(", ") + ".\n\n";
    }
    return res;
}

// What the check says about the code to explain, as the model cannot know from the reference which functions exist
QString checkResult(const LispAiEdit &edit, const QString &context, const QString &platform, const QString &firmware)
{
    QString found;
    QStringList outside;
    for (const auto &i: edit.problems(context, platform, firmware, &outside)) {
        found += "- " + i.text + "\n";
    }
    QString res = "Result of the check by VESC Tool, which the user sees below your answer: ";
    if (found.isEmpty()) {
        res += "no problems. All functions exist, the brackets match and every endless loop sleeps.";
    } else {
        res += "\n" + found.trimmed();
    }
    if (!outside.isEmpty()) {
        const int num = outside.size();
        res += "\nNot in this file, so probably defined in another file of the project, which is normal and not a problem: " +
                outside.mid(0, 12).join(", ") + (num > 12 ? QString(" and %1 more").arg(num - 12) : QString()) + ".";
    }
    return res + "\n\n";
}

QString editInstruction(const LispAiEdit &edit)
{
    bool loop = edit.isInLoop();
    if (edit.hasSelection()) {
        return QString("\n\nGive the complete new version of the selected code, with this change in it. It replaces the "
                       "selected code, so leave out the rest of the file.") +
                (loop ? " The selected code is inside a loop that runs all the time, so it needs no loop." : "");
    }
    return QString("\n\nGive only the new code for the place marked with <new code goes here>.") +
            (loop ? " That place is inside a loop that runs all the time, so write what one iteration of it does, "
                    "without a loop. New globals can come first, with def." :
                    " Code that runs all the time needs its own (loopwhile-thd 150 t { ... (sleep x) }), as the file has "
                    "its own loops.") +
            " To change something that is in the file already, give the complete new version of that function, global or "
            "loop instead, which replaces the old one.";
}

}

// If a request asks for no more than an explanation of the code, as "Explain this code." or "What does it do?". Such a
// request has no word that tells what it is about. One that names a part, as "What does this function do?", is a
// question about that part.
static bool asksOnlyToExplain(const QString &request)
{
    static const QSet<QString> plain = {"please", "can", "could", "you", "explain", "describe", "summarize", "summarise",
                                        "what", "how", "does", "do", "is", "this", "that", "the", "my", "it", "code",
                                        "script", "file", "program", "work", "works", "doing", "for", "me", "to",
                                        "here", "lisp", "lispbm"};
    static const QRegularExpression wordRx("[\\w'\\-]+");
    auto words = wordRx.globalMatch(request);
    while (words.hasNext()) {
        if (!plain.contains(words.next().captured(0).toLower())) {
            return false;
        }
    }
    return true;
}

QString LispAiPrompt::userMessage(const LispAiTask &task, const QString &request, const QString &code,
                                  const LispAiEdit &edit, const QString &target, const QString &platform,
                                  const QString &firmware, int budgetChars, QStringList *usedDocs,
                                  const QString &context, const QString &facts, bool *inC)
{
    auto &index = LispAiIndex::instance();
    QString file = edit.isAbout(request) ? edit.view(fileChars(), request) : QString();
    // The file takes a part of the room for the reference, so that the prompt does not grow with all of it
    Reference ref(budgetChars - (edit.isInside() ? qMin(int(file.size()), budgetChars / 3) : 0), usedDocs,
                  docPlatform(platform, request, code + edit.file), firmware,
                  target + " " + request + " " + code + edit.file);

    for (const auto &s: task.sections) {
        for (const auto &h: index.search(s, {LispAiIndex::Section}, 1)) {
            ref.add(h.chunk, 1500);
        }
    }
    for (const auto &s: task.symbols) {
        ref.add(index.function(s), 700);
    }

    ref.addHardware(request, code + edit.file);
    ref.addLibraries(request);
    ref.addTopics(topicFunctions(request));
    // An answer in C would have to write the examples of a controller or a library again in C, and the lists that
    // their functions take have no form there
    if (inC && ref.lispOnly) {
        *inC = false;
    }
    const bool asC = inC && *inC;
    const bool inFile = !file.isEmpty() && task.writesCode;
    const bool editing = inFile && edit.isInside();

    // The functions that the code uses, shortly. The model knows the basic ones from the system prompt. An explanation
    // needs all that there is room for, and the result of the check says that the others exist too.
    static const QSet<QString> basic = {"def", "define", "defun", "setq", "var", "let", "if", "cond", "progn", "t", "nil",
                                        "loopwhile", "loopwhile-thd", "sleep", "print", "and", "or", "not", "+", "-",
                                        "*", "/", "<", ">", "<=", ">=", "="};
    int fromCode = 0;
    for (const auto &s: LispAiIndex::symbols(code + " " + edit.selection() + " " + edit.enclosing())) {
        auto f = (editing || !task.writesCode) && basic.contains(s) ? nullptr : index.function(s);
        if (f && (fromCode < 15 || !task.writesCode)) {
            ref.add(f, task.writesCode ? 350 : 250);
            fromCode++;
        }
    }

    // What the search finds is only partly useful, so there is less of it when there is something better
    // Selected code is the example for its new version.
    QString examples = task.writesCode && !edit.hasSelection() ?
                recipesFor(request, task.id, editing ? 1 : 2, platform, asC) : QString();
    if (!task.writesCode) {
        // Only for what the request asks about, as examples from other files end up in the explanation
        if (!request.trimmed().isEmpty()) {
            ref.search(request, 2, 0, false);
        }
    } else if (examples.isEmpty() && !editing) {
        ref.search(request, 8, 2);
    } else {
        // What the selected code uses and what the topics have is nearly always enough
        ref.search(request, edit.hasSelection() ? 1 : (editing ? 2 : 3), 0, false);
    }

    QString msg;
    if (!ref.text.isEmpty()) {
        msg += "Reference from the VESC Tool documentation:\n\n" + ref.text.trimmed() + "\n\n";
    }
    if (!examples.isEmpty()) {
        msg += (editing ? "An example of the way to do things, from another file. Use only the parts that the request needs:"
                          "\n\n" :
                          "Examples that work. Follow their way of doing things, with the values, pins, IDs and signals "
                          "of the request:\n\n") + examples;
    }

    msg += "Target: " + (target.isEmpty() ? QString("not connected, so write code for a VESC motor controller "
                                                    "unless the request says otherwise") : target) + ".\n\n";

    if (!file.isEmpty()) {
        msg += fileMessage(edit, file);
    }
    if (!code.trimmed().isEmpty()) {
        msg += QString(task.id == "dbc" ? "Code made from the DBC file" : "The file in the editor") + ":\n" +
                codeBlock(code);
    }

    msg += importedDefinitions(LispAiIndex::symbols(request + " " + code + " " + edit.selection() + " " +
                                                    edit.enclosing()), context, budgetChars / 3);
    if (!task.writesCode) {
        msg += checkResult(edit.hasSelection() ? edit : LispAiEdit(code, 0, 0), context, platform, firmware);
    }
    msg += facts;

    if (!task.writesCode && !asksOnlyToExplain(request)) {
        // How to explain a whole file does not apply to a question, and makes the answer long
        msg += "Task: Answer the request about the code in a few sentences. Take numbers and units from the code, and "
               "leave out what the request does not ask about.\n\n";
    } else if (!task.instruction.isEmpty()) {
        msg += "Task: " + (asC ? proseInC(QString(task.instruction).remove(" made with def")) : task.instruction) +
                "\n\n";
    }

    if (!request.trimmed().isEmpty()) {
        msg += "Request: " + request.trimmed();
        QString timing = task.writesCode ? timingOf(request) : QString();
        if (!timing.isEmpty()) {
            msg += "\n" + (asC ? proseInC(timing) : timing);
        }
        QString units = task.writesCode ? unitsOf(request, edit.selection()) : QString();
        if (!units.isEmpty()) {
            msg += "\n" + (asC ? proseInC(units) : units);
        }
    }

    // Only when the request is to drive the motor, as small models otherwise add it to code that only reads
    // values. The recipes of the throttle and hill hold tasks have it already. And only for input that arrives and
    // can stop to do so, as models make up a time for a voltage on a pin too, which is there all the time.
    static const QRegularExpression drivesRe("\\b(throttle|brak\\w*|driv\\w*|spin|set-(current|duty|rpm|brake|handbrake)"
                                             "\\S*|(use|take|as) .*\\b(current|duty|speed|rpm))\\b",
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression arrivesRe("\\b(can|uart|serial|frames?|messages?|receiv\\w*|arriv\\w*|remote|ble|"
                                              "bluetooth|esp-?now|wifi|app|qml|phone|ppm)\\b",
                                              QRegularExpression::CaseInsensitiveOption);
    if (task.id == "ask" && !editing && drivesRe.match(request).hasMatch() && arrivesRe.match(request).hasMatch() &&
            !drawsOnDisplay(request)) {
        msg += "\n\nThe code drives the motor, so command zero current when the input is gone or older than "
               "0.5 seconds.";
    }

    if (inFile) {
        msg += editInstruction(edit);
    }

    return msg.trimmed();
}

bool LispAiPrompt::asksForFunction(const LispAiTask &task, const QString &request, const LispAiEdit &edit)
{
    // Only new code that stands by itself. A change follows the code that is there.
    if (task.id != "ask" || edit.hasSelection() || edit.isInside()) {
        return false;
    }

    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression functionRx("\\bfunctions?\\b", opt);
    // What the translation does not have, and what is more than a calculation: something that takes time or that
    // the function does to the device
    static const QRegularExpression otherRx("\\b(lists?|strings?|texts?|symbols?|print\\w*|threads?|events?|forever|"
                                            "continuous\\w*|periodic\\w*|background|every [\\d.]+ ?\\w+|each time|"
                                            "whenever|waits?|blinks?|beeps?|(turn|switch)(s|es)? (\\w+ )*(on|off)|"
                                            "(sends?|sets?|logs?|stores?|saves?|starts?|stops?|drives?|plays?|shows?|"
                                            "displays?|draws?|toggles?|enables?|disables?) (the|an?|it|them|all))\\b", opt);
    if (!functionRx.match(request).hasMatch() || otherRx.match(request).hasMatch()) {
        return false;
    }

    // A function of LispBM or of the firmware in the request means code that works with it
    static const QRegularExpression nameRx("[a-z][a-z0-9]*(?:-[a-z0-9]+)+");
    auto names = nameRx.globalMatch(request);
    while (names.hasNext()) {
        if (LispAiIndex::instance().function(names.next().captured())) {
            return false;
        }
    }
    return true;
}

bool LispAiPrompt::isHelper(const QString &code, const QString &request)
{
    const QVector<Node> forms = Reader(code).readAll();
    const int ind = requestedForm(request, code, forms);
    if (ind < 0) {
        return false;
    }

    const QString body = bodyOf(code, forms.at(ind));
    for (const auto &r: recipes()) {
        if (!r.helper) {
            continue;
        }
        for (const Node &f: Reader(r.code).readAll()) {
            if (symbolAt(f, 0).startsWith("defun") && bodyOf(r.code, f) == body) {
                return true;
            }
        }
    }
    return false;
}

bool LispAiPrompt::asksForCProgram(const LispAiTask &task, const QString &request, const QString &code,
                                   const LispAiEdit &edit)
{
    // Only a new program. A change follows the code that is there, which is LispBM.
    if (!task.writesCode || task.usesCode || !edit.isEmpty() || !code.trimmed().isEmpty()) {
        return false;
    }
    if (task.id == "ask" && drawsOnDisplay(request)) {
        return true;
    }
    // Not what is about LispBM itself or what it has that C does not, and not a single function, which has a step
    // through C of its own
    static const QRegularExpression lispRx("\\b(lists?|macros?|lambdas?|closures?|symbols?|assoc\\w*|"
                                           "quoted?|mailbox\\w*|recv|foldl)\\b",
                                           QRegularExpression::CaseInsensitiveOption);
    return !lispRx.match(request).hasMatch() && !asksForFunction(task, request, edit);
}

QString LispAiPrompt::cProgramSystemPrompt()
{
    return "You are an assistant in VESC Tool, the configuration tool for VESC motor controllers. You write C code "
           "for scripts that run on VESC motor controllers (ESC) and on VESC Express. VESC Tool translates the C "
           "code to LispBM, the language of the scripts, so use only this subset of C:\n"
           "- Globals, functions and void main(void), which runs once when the script starts. A script that keeps "
           "running has an endless loop in main. Every endless loop must sleep. sleep takes seconds: sleep(1.0) "
           "runs the loop once per second and sleep(0.01) at 100 Hz. sleep only pauses the script, the motor "
           "control continues.\n"
           "- The types int, float, bool, uint32_t for what systime() gives and char * for a text. Bytes, as CAN "
           "frames and the UART have them, are an array: uint8_t tx[8]; Any other value of the device, such as an "
           "image or a font, is an lbm_value, which is NULL where the reference says nil. A list is an array of "
           "them: lbm_value colors[] = {0x000000, 0xffffff};\n"
           "- if, else, for, while, switch, return and the usual operators. 1 is an integer and 1.0 is a float. "
           "Division of integers truncates, so use floats for math.\n"
           "- The functions of the device are those of LispBM, which the reference shows in the form of LispBM. In C "
           "the name has _ for - and the arguments are in ( ) with commas: (canget-rpm 10) is canget_rpm(10) and "
           "(img-clear img) is img_clear(img).\n"
           "- A name that the reference writes with ' is a symbol, which is in capitals in C: 'indexed4 is INDEXED4 "
           "and 'pin-mode-in-pu is PIN_MODE_IN_PU. An option such as '(thickness 3) is THICKNESS(3), and '(filled) "
           "is FILLED.\n"
           "- A text with a number in it is made with sprintf: char txt[16]; sprintf(txt, \"%.1f V\", volts); "
           "strlen(txt) is its length, and printf prints a line.\n"
           "- The functions of math.h for float, such as sinf, cosf, sqrtf, fabsf, powf and floorf.\n"
           "- A second loop that has to keep a rate of its own is a function with an endless loop, which main "
           "starts as a thread with spawn(150, name); where 150 is the size of its stack.\n"
           "- What arrives is given to a function with a fixed name, which you define when the code needs it: "
           "void on_can_sid(int id, uint8_t *data) for each CAN frame with a standard ID, on_can_eid for those "
           "with an extended ID and void on_data_rx(uint8_t *data) for data from a QML page.\n"
           "- No includes, no structs, no pointers other than char * and uint8_t *, and no malloc.\n"
           "- Comments are one short line. They say what the code does, never what you consider or doubt.\n\n" +
           // The signals of a motor controller as the other prompt has them, in the form of C
           proseInC(commonSignals()).replace("(* get_vin() get_current_in())", "get_vin() * get_current_in()")
               .replace("canget- and canset-", "canget_ and canset_").trimmed() + "\n"
           "- VESC Express does not have these. It gets the values of a motor controller from its status messages on "
           "the CAN-bus, with its CAN ID: canget_rpm(id) is the ERPM, canget_current(id) the motor current and "
           "canget_current_in(id) the battery current in A, canget_vin(id) the battery voltage, canget_duty(id) the "
           "duty cycle from -1.0 to 1.0, canget_temp_fet(id) the temperature of the controller and "
           "canget_temp_motor(id) that of the motor in degrees C.\n\n"
           "Only use functions that are in this text, in the reference that you get or that the code defines. If "
           "something cannot be done with them, say so instead of making up a function.\n"
           "When you write code, first say in two to four short lines which signals in which units, which numbers "
           "and which timing the request needs. Then give the complete code in one ```c block, and nothing after it. "
           "Write the shortest code that does what is asked, without extra features.";
}

QString LispAiPrompt::cSystemPrompt()
{
    return "You write C functions for a VESC motor controller. VESC Tool translates the C code to LispBM, so use only "
           "this subset of C:\n"
           "- Functions, local variables, if, else, for, while, return and the usual operators.\n"
           "- The types float, int, int32_t, uint32_t, uint8_t and bool. Byte arrays are uint8_t pointers as "
           "parameters.\n"
           "- The functions of math.h for float, such as sinf, cosf, sqrtf, fabsf, powf, logf, expf, floorf and fmodf.\n"
           "- No includes, no main, no structs, no globals, no static and no malloc.\n"
           "Give the function the name of the request, with _ where the request has -. Its parameters are in the order "
           "of the request.\n"
           "Answer with the code in one ```c block and nothing else.";
}

QString LispAiPrompt::cMessage(const QString &request, const QString &name, const QStringList &params)
{
    // The function as LispBM has it, in the form of C
    QString msg = request.trimmed();
    if (!name.isEmpty()) {
        msg += "\n\nIn C that is " + QString(name).replace('-', '_') + "(" + params.join(", ").replace('-', '_') + ").";
    }
    return msg;
}

QString LispAiPrompt::followUpMessage(const LispAiTask &task, const QString &request, const LispAiEdit &edit,
                                      bool withFile, const QString &platform, const QString &firmware, int budgetChars,
                                      QStringList *usedDocs, const QString &context, const QString &facts)
{
    Reference ref(budgetChars, usedDocs, docPlatform(platform, request, edit.file), firmware, request + " " + edit.file);
    if (!task.writesCode) {
        for (const auto &s: LispAiIndex::symbols(request + " " + (withFile ? edit.selection() : QString()))) {
            ref.add(LispAiIndex::instance().function(s), 250);
        }
    }
    ref.addHardware(request, edit.file);
    ref.addTopics(topicFunctions(request));
    ref.search(request + " " + edit.selection(), 4, 1);

    QString msg;
    if (!ref.text.isEmpty()) {
        msg += "More reference:\n\n" + ref.text.trimmed() + "\n\n";
    }
    msg += importedDefinitions(LispAiIndex::symbols(request + " " + (withFile ? edit.selection() : QString())), context,
                               budgetChars / 3);
    if (withFile && !edit.isEmpty()) {
        msg += fileMessage(edit, edit.view(fileChars() / 2, request));
        if (!task.writesCode) {
            return msg + checkResult(edit, context, platform, firmware) + facts + "Request: " + request.trimmed();
        }
        return msg + facts + "Request: " + request.trimmed() + editInstruction(edit);
    }
    return msg + facts + request.trimmed();
}

// ---------------------------------------------------------------------------------------------------------------
// Log
// ---------------------------------------------------------------------------------------------------------------

bool LispAiLog::enabled()
{
    // LISPAI_LOG without a value turns it off for a run
    return qEnvironmentVariableIsSet("LISPAI_LOG") ? !qEnvironmentVariable("LISPAI_LOG").isEmpty() :
                                                     QSettings().value("lispAi/log", false).toBool();
}

void LispAiLog::setEnabled(bool on)
{
    QSettings().setValue("lispAi/log", on);
}

QString LispAiLog::dir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/lispai_logs";
}

// Their names start with the time, so the oldest is first
static QStringList logFiles()
{
    return QDir(LispAiLog::dir()).entryList({"*.jsonl"}, QDir::Files, QDir::Name);
}

QString LispAiLog::file()
{
    const QString env = qEnvironmentVariable("LISPAI_LOG");
    if (!env.isEmpty()) {
        return env;
    }

    static QString path;
    if (path.isEmpty() || QFileInfo(path).size() > 20 * 1024 * 1024) {
        path = dir() + "/" + QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss") + "_" +
               QString::number(QCoreApplication::applicationPid()) + ".jsonl";
        // The oldest ones go when there is more than 200 MB of them
        QStringList files = logFiles();
        qint64 bytes = 0;
        count(&bytes);
        while (bytes > 200 * 1024 * 1024 && !files.isEmpty()) {
            const QString oldest = dir() + "/" + files.takeFirst();
            bytes -= QFileInfo(oldest).size();
            QFile::remove(oldest);
        }
    }
    return path;
}

void LispAiLog::add(const QString &kind, QJsonObject entry)
{
    if (!enabled()) {
        return;
    }
    const QString path = file();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return;
    }
    entry.insert("time", QDateTime::currentDateTime().toString(Qt::ISODate));
    entry.insert("kind", kind);
    f.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + "\n");
}

int LispAiLog::count(qint64 *bytes)
{
    const QFileInfoList files = QDir(dir()).entryInfoList({"*.jsonl"}, QDir::Files);
    if (bytes) {
        *bytes = 0;
        for (const auto &f: files) {
            *bytes += f.size();
        }
    }
    return files.size();
}

void LispAiLog::clear()
{
    for (const auto &name: logFiles()) {
        QFile::remove(dir() + "/" + name);
    }
}

// The checksum that zip files have for each file in them
static quint32 zipCrc(const QByteArray &data)
{
    static quint32 table[256];
    if (table[1] == 0) {
        for (quint32 i = 0; i < 256; i++) {
            quint32 c = i;
            for (int k = 0; k < 8; k++) {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            table[i] = c;
        }
    }
    quint32 crc = 0xFFFFFFFFu;
    for (const char ch: data) {
        crc = table[(crc ^ quint8(ch)) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

// Qt has no class for writing zip files that a program may use, and what a zip file with a few files needs is
// little: for each file a header and its data, compressed as qCompress does it, then the list of the files.
bool LispAiLog::exportZip(const QString &path)
{
    QFile zip(path);
    if (!zip.open(QIODevice::WriteOnly)) {
        return false;
    }

    // Numbers are written with the low byte first
    auto put = [](QByteArray &to, quint32 value, int bytes) {
        for (int i = 0; i < bytes; i++) {
            to.append(char((value >> (8 * i)) & 0xFF));
        }
    };

    QByteArray list;
    int num = 0;
    for (const auto &name: logFiles()) {
        QFile f(dir() + "/" + name);
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray data = f.readAll();
        if (data.isEmpty()) {
            continue;
        }
        // What qCompress gives has the size in 4 bytes and a header of 2 bytes before the compressed data, and a
        // checksum of 4 bytes after it, which a zip file does not have
        const QByteArray packed = qCompress(data, 9);
        const QByteArray compressed = packed.mid(6, packed.size() - 10);
        const QDateTime changed = QFileInfo(f).lastModified();
        const QByteArray nameBytes = name.toUtf8();

        // The part that the header before the data and the entry in the list share: version 2.0, a name in UTF-8,
        // compressed with deflate, the time and date as MS-DOS had them, checksum, sizes and length of the name
        QByteArray about;
        put(about, 20, 2);
        put(about, 0x0800, 2);
        put(about, 8, 2);
        put(about, (changed.time().hour() << 11) | (changed.time().minute() << 5) | (changed.time().second() / 2), 2);
        put(about, ((changed.date().year() - 1980) << 9) | (changed.date().month() << 5) | changed.date().day(), 2);
        put(about, zipCrc(data), 4);
        put(about, compressed.size(), 4);
        put(about, data.size(), 4);
        put(about, nameBytes.size(), 2);
        put(about, 0, 2);

        // In the list also: no comment, the first disk, no attributes, and where the header of the file is
        put(list, 0x02014b50, 4);
        put(list, 20, 2);
        list += about;
        put(list, 0, 2);
        put(list, 0, 2);
        put(list, 0, 2);
        put(list, 0, 4);
        put(list, zip.pos(), 4);
        list += nameBytes;

        QByteArray header;
        put(header, 0x04034b50, 4);
        zip.write(header + about + nameBytes + compressed);
        num++;
    }

    // The end says how many files there are, and how long the list is and where it starts
    QByteArray end;
    put(end, 0x06054b50, 4);
    put(end, 0, 2);
    put(end, 0, 2);
    put(end, num, 2);
    put(end, num, 2);
    put(end, list.size(), 4);
    put(end, zip.pos(), 4);
    put(end, 0, 2);
    zip.write(list + end);
    return zip.error() == QFile::NoError && zip.flush();
}

// ---------------------------------------------------------------------------------------------------------------
// Client
// ---------------------------------------------------------------------------------------------------------------

LispAiClient::LispAiClient(QObject *parent) : QObject(parent)
{
    mHealthTimer.setInterval(500);
    connect(&mHealthTimer, &QTimer::timeout, this, &LispAiClient::checkHealth);
    connect(LispAiLocal::instance(), &LispAiLocal::changed, this, [this]() {
        mNoGpu = false;
        if (mModelsReply) {
            mModelsReply->abort();
        }
    });
    connect(LispAiLocal::instance(), &LispAiLocal::stopServers, this, [this](const QString &reason) {
#ifndef Q_OS_IOS
        if (isBusy() && mServer && mServer->state() != QProcess::NotRunning) {
            // The request that runs would only say that the connection was closed
            abort();
            stopServer();
            fail(reason);
            return;
        }
#endif
        stopServer();
    });
}

void LispAiClient::checkHealth()
{
    if (!mWaitingForServer) {
        mHealthTimer.stop();
        return;
    }

    if (mServerStarted.elapsed() > 300000) {
        fail(tr("llama-server did not get ready in 5 minutes.\n\n%1").arg(mServerLog.right(2000)));
        return;
    }

    if (mHealthReply) {
        // The question before this one has no answer yet
        return;
    }

    QNetworkRequest req(QUrl(settingUrl() + "/health"));
    mHealthReply = mNet.get(req);
    connect(mHealthReply, &QNetworkReply::finished, this, [this]() {
        auto reply = mHealthReply;
        mHealthReply = nullptr;
        reply->deleteLater();
        if (!mWaitingForServer) {
            return;
        }
        if (reply->error() == QNetworkReply::NoError) {
            mWaitingForServer = false;
            mHealthTimer.stop();
            send();
        } else if (!reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid()) {
            // Nothing answers there. A server that is loading its model answers with an error, and is waited for.
#ifndef Q_OS_IOS
            if (!mServer || mServer->state() == QProcess::NotRunning) {
                startServerAndSend();
            }
#endif
        }
    });
}

LispAiClient::~LispAiClient()
{
    stopServer();
}

QString LispAiClient::settingUrl()
{
    if (!LispAiLocal::used().id.isEmpty()) {
        return LispAiLocal::url();
    }

    // The environment can override the settings, for running evaluations from the command line
    QString url = qEnvironmentVariable("LISPAI_URL", QSettings().value("lispAi/url", "http://127.0.0.1:8080")
                                       .toString()).trimmed();
    while (url.endsWith('/')) {
        url.chop(1);
    }
    if (url.endsWith("/v1")) {
        url.chop(3);
    }
    return url;
}

bool LispAiClient::settingStartServer()
{
    return !LispAiLocal::used().id.isEmpty() ||
            (!qEnvironmentVariableIsSet("LISPAI_URL") && QSettings().value("lispAi/startServer", false).toBool());
}

void LispAiClient::checkAvailable()
{
    if (mModelsReply) {
        return;
    }

    const auto model = LispAiLocal::used();
    if (!model.id.isEmpty()) {
        emit available(model.name, true);
        return;
    }

    QSettings s;
    const QUrl url(settingUrl());
    const bool here = url.host() == "127.0.0.1" || url.host() == "localhost";
    const QString file = QFileInfo(s.value("lispAi/modelPath").toString().trimmed()).completeBaseName();
    if (settingStartServer() && here && !file.isEmpty()) {
        emit available(file, true);
        return;
    }

    QNetworkRequest req(QUrl(settingUrl() + "/v1/models"));
    req.setTransferTimeout(3000);
    const QString key = qEnvironmentVariable("LISPAI_KEY", s.value("lispAi/apiKey").toString()).trimmed();
    if (!key.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    }
    mModelsReply = mNet.get(req);
    connect(mModelsReply, &QNetworkReply::finished, this, [this, here]() {
        auto reply = mModelsReply;
        mModelsReply = nullptr;
        reply->deleteLater();

        // Something else can answer on the address, so it has to be a list of models
        const auto models = QJsonDocument::fromJson(reply->readAll()).object()["data"].toArray();
        QString name;
        if (reply->error() == QNetworkReply::NoError && !models.isEmpty()) {
            name = qEnvironmentVariable("LISPAI_MODEL", QSettings().value("lispAi/model").toString()).trimmed();
            if (name.isEmpty()) {
                // llama-server has the path of the file as name
                name = models.first().toObject()["id"].toString().section('/', -1).section('\\', -1);
                if (name.endsWith(".gguf")) {
                    name.chop(5);
                }
            }
            if (name.isEmpty()) {
                name = tr("Language model");
            }
        }
        emit available(name, here);
    });
}

void LispAiClient::chat(const QJsonArray &messages, double temperature, double frequencyPenalty)
{
    abort();
    mPending = messages;
    mTemperature = temperature;
    mFrequencyPenalty = frequencyPenalty;
    mText.clear();
    mInThink = false;
    mThought = false;
    mBuffer.clear();
    mOther.clear();
    mStats.clear();
    mCutOff = false;
    mStreamError.clear();

    QUrl url(settingUrl());
    bool local = url.host() == "127.0.0.1" || url.host() == "localhost";
    if (settingStartServer() && local) {
        // Something may already answer on the address, such as a server that was started before
        mWaitingForServer = true;
        mServerStarted.start();
        emit status(tr("Connecting to the server..."));
        mHealthTimer.start();
        checkHealth();
    } else {
        send();
    }
}

void LispAiClient::startServerAndSend()
{
#ifndef Q_OS_IOS
    QSettings s;
    const bool local = !LispAiLocal::used().id.isEmpty();
    QString program = local ? LispAiLocal::program() :
                              s.value("lispAi/serverPath", "llama-server").toString().trimmed();
    QString model = s.value("lispAi/modelPath").toString().trimmed();

    if (model.isEmpty() && !local) {
        fail(tr("No model file is set for starting llama-server. Choose a GGUF file in the settings."));
        return;
    }

    if (!mServer) {
        mServer = new QProcess(this);
        mServer->setProcessChannelMode(QProcess::MergedChannels);
        connect(mServer, &QProcess::readyRead, this, [this]() {
            mServerLog += QString::fromUtf8(mServer->readAll());
            if (mServerLog.size() > 50000) {
                mServerLog = mServerLog.right(30000);
            }
        });
        connect(mServer, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart && mWaitingForServer) {
                fail(tr("Could not start llama-server: %1").arg(mServer->errorString()));
            }
        });
        connect(mServer, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus) {
            if (mWaitingForServer && !mNoGpu && LispAiLocal::useGpu() && !LispAiLocal::used().id.isEmpty()) {
                // Too little memory or a problem of the driver, which the processor does not have
                mNoGpu = true;
                emit status(tr("The model did not start on the graphics card. Trying the processor..."));
                QTimer::singleShot(0, this, [this]() {
                    if (mWaitingForServer) {
                        startServerAndSend();
                    }
                });
                return;
            }
            if (mWaitingForServer) {
                fail(tr("llama-server stopped with code %1.\n\n%2").arg(code).arg(mServerLog.right(2000)));
            }
        });
    }

    if (mServer->state() != QProcess::NotRunning) {
        return;
    }

    QUrl url(settingUrl());
    QStringList args = {"-m", model, "--host", "127.0.0.1", "--port", QString::number(url.port(8080))};
    args += QProcess::splitCommand(s.value("lispAi/serverArgs", "-c 8192").toString());
    if (local) {
        args = LispAiLocal::arguments(LispAiLocal::useGpu() && !mNoGpu);
    }
    mServer->setProcessEnvironment(local ? LispAiLocal::environment() : QProcessEnvironment::systemEnvironment());

    mServerLog.clear();
    if (!mNoGpu) {
        emit status(tr("Starting llama-server and loading the model..."));
    }
    mServer->start(program, args);
#endif
}

void LispAiClient::stopServer()
{
#ifndef Q_OS_IOS
    if (mServer && mServer->state() != QProcess::NotRunning) {
#ifdef Q_OS_WIN
        // Programs without a window do not get the request to close there
        mServer->kill();
#else
        mServer->terminate();
#endif
        if (!mServer->waitForFinished(3000)) {
            mServer->kill();
            mServer->waitForFinished(1000);
        }
    }
#endif
}

void LispAiClient::send()
{
    QSettings s;
    QJsonObject body;
    body["messages"] = mPending;
    body["stream"] = true;
    body["temperature"] = mTemperature >= 0.0 ? mTemperature : s.value("lispAi/temperature", 0.2).toDouble();
    if (mFrequencyPenalty != 0.0) {
        body["frequency_penalty"] = mFrequencyPenalty;
    }
    body["max_tokens"] = qEnvironmentVariableIsSet("LISPAI_MAX_TOKENS") ?
                qEnvironmentVariableIntValue("LISPAI_MAX_TOKENS") : s.value("lispAi/maxTokens", 1500).toInt();

    const bool local = !LispAiLocal::used().id.isEmpty();
    QString model = qEnvironmentVariable("LISPAI_MODEL", s.value("lispAi/model").toString()).trimmed();
    if (!model.isEmpty() && !local) {
        body["model"] = model;
    }

    // Answers come faster without thinking first, which models such as Qwen 3 do by default
    bool think = !s.value("lispAi/noThinking", true).toBool() || qEnvironmentVariableIsSet("LISPAI_THINK");
    body["chat_template_kwargs"] = QJsonObject({{"enable_thinking", think}});

    QNetworkRequest req(QUrl(settingUrl() + "/v1/chat/completions"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QString key = local ? LispAiLocal::key() :
                          qEnvironmentVariable("LISPAI_KEY", s.value("lispAi/apiKey").toString()).trimmed();
    if (!key.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    }

    emit status(tr("Waiting for the model..."));
    mRequestTime.start();
    mReply = mNet.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));

    connect(mReply, &QNetworkReply::readyRead, this, [this]() {
        mBuffer += mReply->readAll();
        int nl;
        while ((nl = mBuffer.indexOf('\n')) >= 0) {
            QByteArray line = mBuffer.left(nl).trimmed();
            if (line.startsWith("data:")) {
                processLine(line);
            } else {
                // An answer that is not a stream, such as an error, which is read when it is complete
                mOther += mBuffer.left(nl + 1);
            }
            mBuffer.remove(0, nl + 1);
        }
    });

    connect(mReply, &QNetworkReply::finished, this, [this]() {
        auto reply = mReply;
        mReply = nullptr;
        reply->deleteLater();

        QByteArray rest = mOther + mBuffer + reply->readAll();
        mBuffer.clear();
        mOther.clear();

        // A server that does not stream answers with one JSON object
        auto json = QJsonDocument::fromJson(rest.trimmed()).object();
        if (mText.isEmpty() && json.contains("choices")) {
            auto choice = json["choices"].toArray().first().toObject();
            mText = choice["message"].toObject()["content"].toString();
            mCutOff = choice["finish_reason"].toString() == "length";
            emit token(mText);
        } else {
            for (const auto &line: rest.split('\n')) {
                processLine(line.trimmed());
            }
        }

        if (reply->error() != QNetworkReply::NoError && reply->error() != QNetworkReply::OperationCanceledError) {
            QString msg = json["error"].toObject()["message"].toString();
            if (msg.isEmpty()) {
                msg = json["error"].toString();
            }
            fail(reply->errorString() + (msg.isEmpty() ? QString() : "\n\n" + msg));
            return;
        }

        if (!mStreamError.isEmpty()) {
            fail(mStreamError);
            return;
        }

        if (mCutOff && mThought && mText.trimmed().isEmpty()) {
            fail(tr("The model used the whole answer for thinking and did not get to the code. Ask it not to think in "
                    "the settings, or allow longer answers."));
            return;
        }

        if (mCutOff) {
            fail(tr("The answer was cut off at the longest answer in the settings, or the context of the model is "
                    "full. Ask for less at a time or allow longer answers."));
            return;
        }

        if (mText.trimmed().isEmpty()) {
            fail(mThought ? tr("The model only thought and gave no answer. Send the request again, or ask it not to "
                               "think in the settings.") : tr("The model gave an empty answer. Send the request again."));
            return;
        }

        if (!mStats.isEmpty()) {
            emit status(mStats);
        } else {
            double secs = mRequestTime.elapsed() / 1000.0;
            emit status(tr("Done in %1 s").arg(secs, 0, 'f', 1));
        }
        log(QString());
        emit finished(mText, QString());
    });
}

void LispAiClient::log(const QString &error) const
{
    if (!LispAiLog::enabled()) {
        return;
    }
    const QString local = LispAiLocal::used().id;
    LispAiLog::add("model", {
                       {"model", !local.isEmpty() ? local : qEnvironmentVariable(
                        "LISPAI_MODEL", QSettings().value("lispAi/model").toString()).trimmed()},
                       {"messages", mPending},
                       {"reply", mText},
                       {"error", error},
                       {"seconds", mRequestTime.isValid() ? mRequestTime.elapsed() / 1000.0 : 0.0},
                       {"speed", mStats}
                   });
}

void LispAiClient::processLine(const QByteArray &line)
{
    if (!line.startsWith("data:")) {
        return;
    }

    QByteArray payload = line.mid(5).trimmed();
    if (payload == "[DONE]" || payload.isEmpty()) {
        return;
    }

    auto obj = QJsonDocument::fromJson(payload).object();
    if (obj.contains("error")) {
        auto e = obj["error"];
        mStreamError = e.isObject() ? e.toObject()["message"].toString() : e.toString();
        if (mStreamError.isEmpty()) {
            mStreamError = tr("The server reported an error while it was answering.");
        }
        return;
    }

    auto choice = obj["choices"].toArray().first().toObject();
    auto delta = choice["delta"].toObject();
    mCutOff = mCutOff || choice["finish_reason"].toString() == "length";
    QString text = delta["content"].toString();

    if (!delta["reasoning_content"].toString().isEmpty()) {
        mThought = true;
        emit status(tr("The model is thinking..."));
    }

    // Thinking in the text of the answer is left out
    QString out;
    while (!text.isEmpty()) {
        if (mInThink) {
            int end = text.indexOf("</think>");
            if (end < 0) {
                text.clear();
            } else {
                text = text.mid(end + 8);
                mInThink = false;
            }
        } else {
            int start = text.indexOf("<think>");
            if (start < 0) {
                out += text;
                text.clear();
            } else {
                out += text.left(start);
                text = text.mid(start + 7);
                mInThink = true;
                mThought = true;
                emit status(tr("The model is thinking..."));
            }
        }
    }

    if (!out.isEmpty()) {
        if (mText.isEmpty()) {
            emit status(tr("Writing..."));
        }
        mText += out;
        emit token(out);
    }

    auto timings = obj["timings"].toObject();
    if (!timings.isEmpty()) {
        mStats = tr("Prompt %1 tokens at %2 t/s, answer %3 tokens at %4 t/s")
                .arg(timings["prompt_n"].toInt())
                .arg(timings["prompt_per_second"].toDouble(), 0, 'f', 0)
                .arg(timings["predicted_n"].toInt())
                .arg(timings["predicted_per_second"].toDouble(), 0, 'f', 1);
    }
}

void LispAiClient::abort()
{
    mWaitingForServer = false;
    mHealthTimer.stop();
    for (auto r: {&mReply, &mHealthReply}) {
        if (*r) {
            auto reply = *r;
            *r = nullptr;
            disconnect(reply, nullptr, this, nullptr);
            reply->abort();
            reply->deleteLater();
        }
    }
}

void LispAiClient::fail(const QString &error)
{
    abort();
    emit status(tr("Error"));
    log(error);
    emit finished(mText, error);
}

// ---------------------------------------------------------------------------------------------------------------
// Conversation
// ---------------------------------------------------------------------------------------------------------------

LispAiConversation::LispAiConversation(QObject *parent) : QObject(parent)
{
    mClient = new LispAiClient(this);
    // While the model writes a function in C, its answer in LispBM stays the one that shows
    connect(mClient, &LispAiClient::status, this, [this](QString text) {
        if (!mInC) {
            emit status(text);
        }
    });
    connect(mClient, &LispAiClient::token, this, [this](QString text) {
        if (!mInC) {
            emit token(text);
        }
    });
    connect(mClient, &LispAiClient::finished, this, &LispAiConversation::clientFinished);

    mTrial = new LispAiTrial(this);
    connect(mTrial, &LispAiTrial::finished, this, &LispAiConversation::trialFinished);

    // What the user gets, for the log
    connect(this, &LispAiConversation::answered, this, [](const Answer &a) {
        if (!LispAiLog::enabled()) {
            return;
        }
        QJsonArray issues;
        for (const auto &i: a.issues) {
            issues.append(QJsonObject({{"line", i.line}, {"text", i.text}, {"error", i.error}}));
        }
        LispAiLog::add("answer", {{"code", a.code}, {"issues", issues}, {"askedToFix", a.fixing},
                                  {"attempt", a.attempt}, {"tried", a.tried}, {"fromC", a.fromC}, {"where", a.where}});
    });
    connect(this, &LispAiConversation::failed, this, [](const QString &, const QString &error) {
        LispAiLog::add("failed", {{"error", error}});
    });
}

int LispAiConversation::budget()
{
    return qEnvironmentVariableIsSet("LISPAI_CONTEXT_CHARS") ? qEnvironmentVariableIntValue("LISPAI_CONTEXT_CHARS") :
                                                               QSettings().value("lispAi/contextChars", 6000).toInt();
}

int LispAiConversation::maxFixAttempts()
{
    return qEnvironmentVariableIsSet("LISPAI_FIX_ATTEMPTS") ? qEnvironmentVariableIntValue("LISPAI_FIX_ATTEMPTS") :
                                                              QSettings().value("lispAi/fixAttempts", 2).toInt();
}

bool LispAiConversation::cPrograms()
{
    return qEnvironmentVariableIsSet("LISPAI_CPROG") ? qEnvironmentVariableIntValue("LISPAI_CPROG") > 0 :
                                                       QSettings().value("lispAi/cPrograms", true).toBool();
}

bool LispAiConversation::cFunctions()
{
    return qEnvironmentVariableIsSet("LISPAI_C") ? qEnvironmentVariableIntValue("LISPAI_C") > 0 :
                                                   QSettings().value("lispAi/cFunctions", true).toBool();
}

void LispAiConversation::start(const LispAiTask &task, const QString &request, const QString &code,
                               const LispAiEdit &edit, const QString &context, const QString &target,
                               const QString &platform, const QString &firmware)
{
    mTriedC = false;
    mTriedLisp = false;
    mCFailed = false;
    mLastInC = false;
    mAgain = [this, task, request, code, edit, context, target, platform, firmware]
            (Way way, const QString &hint) {
        begin(task, request, code, edit, context, target, platform, firmware, way, hint);
    };
    mAgain(AsSet, QString());
}

// What the user says about an answer that was not right goes after the request that is asked again
static QString withHint(const QString &message, const QString &hint)
{
    return hint.trimmed().isEmpty() ? message : message + "\n\nAn earlier answer to this request was not right. The "
                                                          "user says about it: " + hint.trimmed();
}

void LispAiConversation::retry(const QString &hint)
{
    if (canRetry()) {
        // A new program the other way than the answer that the user has, unless C gave no program that could be
        // used for this request
        mAgain(mLastInC || mCFailed ? InLisp : InC, hint);
    }
}

void LispAiConversation::begin(const LispAiTask &task, const QString &request, const QString &code,
                               const LispAiEdit &edit, const QString &context, const QString &target,
                               const QString &platform, const QString &firmware, Way way, const QString &hint)
{
    // Until the request is sent, which can wait for a trial run of the file
    mMessages = QJsonArray();
    mTask = LispAiPrompt::taskFor(task, request, edit);
    mTaskId = task.id;
    mPlatform = platform;
    mFirmware = firmware;
    mDbcCode = task.id == "dbc" ? code + "\n" : QString();
    mUsedDocs.clear();
    mRequest = request.trimmed();
    mFileShown = !task.writesCode || (!edit.isEmpty() && edit.isAbout(request));
    LispAiLog::add("request", {{"task", mTask.id}, {"request", mRequest}, {"target", target}, {"platform", platform},
                               {"firmware", firmware}, {"inFile", !edit.isEmpty()}, {"again", way != AsSet},
                               {"hint", hint}});
    setEdit(edit, context);
    mCProgram = (way == InC || (way == AsSet && cPrograms())) &&
            LispAiPrompt::asksForCProgram(mTask, request, code, edit);
    mAsksC = !mCProgram && cFunctions() && LispAiPrompt::asksForFunction(mTask, request, edit);
    mInC = false;
    mFromC = false;
    mCAttempt = 0;
    mLispReply.clear();
    if (!task.writesCode && edit.isEmpty()) {
        // A follow-up only gets the file again when it changed
        mEdit = LispAiEdit(code, 0, 0);
    }

    mSend = [this, task, request, code, edit, context, target, hint]() {
        QString user = withHint(LispAiPrompt::userMessage(mTask, request, code, edit, target, mPlatform, mFirmware,
                                                          budget(), &mUsedDocs, context, fileFacts(mEdit.file),
                                                          &mCProgram), hint);
        review(mEdit, context);
        QString system = mCProgram ? LispAiPrompt::cProgramSystemPrompt() :
                                     LispAiPrompt::systemPrompt(mInFile && edit.isInside(), !task.writesCode);
        if (mCProgram) {
            mLispUser = withHint(LispAiPrompt::userMessage(mTask, request, code, edit, target, mPlatform, mFirmware,
                                                           budget(), nullptr, context, fileFacts(mEdit.file)), hint);
        }
        // Asked the same way as before, the answer has to vary more to be another one
        const bool vary = mCProgram ? mTriedC : mTriedLisp;
        (mCProgram ? mTriedC : mTriedLisp) = true;
        mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                                QJsonObject({{"role", "user"}, {"content", user}})});
        mClient->chat(mMessages, vary ? 0.7 : -1.0, mTask.writesCode ? 0.0 : 0.5);
    };
    send(mEdit.file);
}

void LispAiConversation::followUp(const QString &request, const LispAiEdit &edit, const QString &context)
{
    // Asked again it starts from the conversation as it is now
    const QJsonArray messages = mMessages;
    const QStringList docs = mUsedDocs;
    const LispAiTask task = mTask;
    const bool shown = mFileShown;
    mAgain = [this, messages, docs, task, shown, request, edit, context](Way, const QString &hint) {
        mMessages = messages;
        mUsedDocs = docs;
        mTask = task;
        mFileShown = shown;
        follow(request, edit, context, true, hint);
    };
    follow(request, edit, context, false, QString());
}

void LispAiConversation::follow(const QString &request, const LispAiEdit &edit, const QString &context, bool again,
                                const QString &hint)
{
    // The model has seen the file, but not what changed in it since. For code it also needs the place as it is now,
    // and the file when this request is the first that is about it.
    bool withFile = edit.hasSelection() || edit.file != mEdit.file ||
            (mTask.writesCode && !edit.isEmpty() && (mFileShown ? edit.from != mEdit.from : edit.isAbout(request)));
    mFileShown = mFileShown || (withFile && !edit.isEmpty());
    mRequest = request.trimmed();
    if (mTaskId == "ask") {
        // What the trial run expects, which goes on until the request is about something else
        static const QRegularExpression ends("\\b(instead|rather than|without|remove|no longer|any ?more|stop)\\b",
                                             QRegularExpression::CaseInsensitiveOption);
        auto t = LispAiPrompt::taskFor(LispAiPrompt::task(mTaskId), mRequest, edit);
        if (t.id != mTaskId || edit.isInside() || ends.match(mRequest).hasMatch()) {
            mTask = t;
        }
    }
    LispAiLog::add("request", {{"task", mTask.id}, {"request", mRequest}, {"followUp", true},
                               {"inFile", !edit.isEmpty()}, {"again", again}, {"hint", hint}});
    setEdit(edit, context);

    mSend = [this, request, edit, context, withFile, again, hint]() {
        QString user = LispAiPrompt::followUpMessage(mTask, request, edit, withFile, mPlatform, mFirmware, budget() / 2,
                                                     &mUsedDocs, context, fileFacts(edit.file));
        review(withFile ? edit : LispAiEdit(), context);
        mMessages.append(QJsonObject({{"role", "user"}, {"content", withHint(user, hint)}}));
        mClient->chat(mMessages, again ? 0.7 : -1.0, mTask.writesCode ? 0.0 : 0.5);
    };
    send(edit.file);
}

// If a request is about something that does not work. An explanation is asked that in more ways.
static bool asksAboutFault(const QString &request, bool writes)
{
    static const QRegularExpression rx("\\b(why|wrong|bugs?|errors?|fix|fail\\w*|broken|crash\\w*|mistakes?|stuck|hangs?|"
                                       "(does|do|did|is|are|was)( not|n't) work\\w*|not working|no longer works?|"
                                       "nothing (happens|is \\w+|gets \\w+|comes)|stops? (with|after|working|right)|"
                                       "never (runs?|gets|prints?|sends?|works?))\\b",
                                       QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression more("\\b(correct|problems?|should|supposed|expected|instead)\\b",
                                         QRegularExpression::CaseInsensitiveOption);
    return rx.match(request).hasMatch() || (!writes && more.match(request).hasMatch());
}

// Sends the request that is prepared. One about something that does not work waits for the trial run of the file.
void LispAiConversation::send(const QString &file)
{
    mFixesFile = mTask.id != "dbc" && !file.trimmed().isEmpty() && asksAboutFault(mRequest, mTask.writesCode);
    if (mFixesFile) {
        tryFile(file);
        if (mTrialOf == FileTrial) {
            emit status(tr("Trial run of the file in the simulation..."));
            return;
        }
    }
    auto send = mSend;
    mSend = nullptr;
    send();
}

// Runs the file as it is in the simulation, once for each version of it
void LispAiConversation::tryFile(const QString &file)
{
    if (file == mTriedFile) {
        return;
    }
    if (mTrialOf == FileTrial) {
        // Of a version that the file had before
        mTrial->stop();
        mTrialOf = NoTrial;
    }
    mOldTrialProblems.clear();
    mFileFacts.clear();
    mTriedFile.clear();
    if (mTrialOf == NoTrial && canTry(file) && mTrial->start(file, LispAiTrial::defaultScenario(file, mTask.id))) {
        mTriedFile = file;
        mTrialOf = FileTrial;
    }
}

// What VESC Tool knows about the file, for a request about something that does not work
QString LispAiConversation::fileFacts(const QString &file) const
{
    QStringList found;
    // An explanation gets the result of the check in any case
    for (const auto &i: mFixesFile && mTask.writesCode ? LispAiCheck::check(file, mContext, mPlatform, mFirmware) :
                                                         QList<LispAiCheck::Issue>()) {
        if (i.error && found.size() < 4) {
            found.append(i.text);
        }
    }
    if (mFixesFile && file == mTriedFile) {
        found += mFileFacts;
    }
    return found.isEmpty() ? QString() : "VESC Tool has checked the file as it is and run it in its simulation, and found "
                                         "this:\n- " + found.join("\n- ") + "\n\n";
}

void LispAiConversation::review(const LispAiEdit &edit, const QString &context)
{
    mReview.clear();
    mReviewed = !mTask.writesCode && !edit.isEmpty();
    if (!mReviewed) {
        return;
    }

    QStringList outside;
    mReview = edit.problems(context, mPlatform, mFirmware, &outside);
    for (const auto &f: mFixesFile && edit.file == mTriedFile ? mFileFacts : QStringList()) {
        mReview.append({0, f, true});
    }
    if (!outside.isEmpty()) {
        const int num = outside.size();
        mReview.append({0, tr("Not found in this file, its imports or the documentation, so another file has to define: %1.")
                           .arg(outside.mid(0, 12).join(", ") + (num > 12 ? tr(" and %1 more").arg(num - 12) : QString())),
                        false});
    }
}

// Prepares to check code in the file, for which the problems that the file has without it are needed
void LispAiConversation::setEdit(const LispAiEdit &edit, const QString &context)
{
    mFixAttempt = 0;
    mLostAttempt = -1;
    mContext = context;
    mInFile = !edit.isEmpty() && mTask.writesCode && mTask.id != "dbc";
    mEdit = edit;

    if (!mInFile) {
        mContext += "\n" + edit.file;
        return;
    }

    auto issues = LispAiCheck::check(edit.file, context, mPlatform, mFirmware);
    if (LispAiCheck::isSyntaxError(issues)) {
        // Not finished, so the code is checked without the rest of the file
        mInFile = false;
        mContext += "\n" + edit.file;
        return;
    }

    if (mCheckedFile != edit.file) {
        mCheckedFile = edit.file;
        mOldProblems.clear();
        for (const auto &i: issues) {
            mOldProblems.insert(problemKey(i.text));
        }
    }
    tryFile(edit.file);
}

// A problem without the numbers, which are different when lines were added
QString LispAiConversation::problemKey(const QString &text)
{
    static const QRegularExpression numbers("(?<![\\w-])-?\\d+(\\.\\d+)?(?![\\w-])");
    return QString(text).remove(numbers);
}

bool LispAiConversation::canTry(const QString &code) const
{
    return LispAiTrial::isAvailable() && !LispAiCheck::needsContext(code, mContext);
}

// What runs in the trial of an answer: the file with the code in it, or the code with what it uses
QString LispAiConversation::runCode() const
{
    return mInFile ? mAnswer.file : mDbcCode + mAnswer.code;
}

void LispAiConversation::startTrial()
{
    if (mTrialOf == FileTrial) {
        // Starts when that one is done
        mTrialWaits = true;
        return;
    }

    const QString all = runCode();
    if (mTrial->start(all, LispAiTrial::defaultScenario(all, mTask.id))) {
        mTrialOf = AnswerTrial;
    } else {
        finishAnswer();
    }
}

// A function of VESC that the simulation does not have stops the trial run there, which says nothing about the code
static bool isMissingInSimulation(const QString &error)
{
    static const QRegularExpression rx("^variable_not_bound, In: ([^,\\s]+)");
    auto m = rx.match(error);
    return m.hasMatch() && LispAiIndex::instance().function(m.captured(1));
}

// What the errors of LispBM usually come from
static QString errorHint(const QString &error)
{
    // The form of the function that got something wrong says more than the kind of the error
    static const QRegularExpression inRx("\\bIn: ([^,\\s]+)");
    static const QRegularExpression formRx("The form of an? `[^`]+` expression is `(\\([^`]+\\))`");
    auto f = LispAiIndex::instance().function(inRx.match(error).captured(1));
    QString form = f ? (f->signature.isEmpty() ? formRx.match(f->text).captured(1) : f->signature) : QString();
    if (!form.isEmpty()) {
        form = " " + QObject::tr("The form of `%1` is `%2`.").arg(f->name, form);
    }

    if (error.contains("In: str-from-n")) {
        return QObject::tr("`str-from-n` takes a number and a format with one place for it, such as "
                           "`(str-from-n x \"%.1f V\")`. For a float without decimals the format is \"%.0f\", and "
                           "\"%d\" is only for a whole number such as `(to-i x)`.");
    } else if (error.contains("In: str-join") || error.contains("In: str-merge")) {
        return QObject::tr("`str-merge` only takes text. Make text of a number with `(to-str x)`, or with "
                           "`(str-from-n x \"%.1f\")` for one decimal.");
    } else if (error.contains("In: hw-set-out")) {
        return QObject::tr("`hw-set-out` takes two numbers: the output 1, 2 or 3, and 1 for on or 0 for off. It does not "
                           "take t or nil, so write `(hw-set-out 1 (if condition 1 0))`.");
    } else if (error.startsWith("out_of_stack")) {
        return QObject::tr("A thread ran out of stack. Give it a larger one, such as `(loopwhile-thd 150 t ...` or "
                           "`(spawn 150 function)`.");
    } else if (error.contains("not applicable")) {
        return QObject::tr("Something that is not a function is called, often from an extra pair of brackets around a "
                           "value.");
    } else if (error.startsWith("type_error")) {
        return QObject::tr("A function got the wrong type, such as nil or text instead of a number.") + form;
    } else if (error.startsWith("variable_not_bound")) {
        return QObject::tr("Something is used before it is defined. Definitions go to the top.");
    } else if (error.contains("number of arguments")) {
        return QObject::tr("A function was called with too few or too many arguments.") + form;
    }
    return QString();
}

void LispAiConversation::trialFinished(const LispAiTrial::Result &r)
{
    auto trialOf = mTrialOf;
    mTrialOf = NoTrial;
    // The file does not have to do what the request is about
    auto problems = LispAiTrial::problems(r, trialOf == FileTrial ? QString() : mTask.id);
    // Not when the request is to drive without the throttle, or says itself which voltage means that it is released
    static const QRegularExpression restRx("\\b(cruise|constant|hold|keep|without (the )?throttle|invert\\w*|revers\\w*|swap"
                                           "\\w*|opposite|\\d+(\\.\\d+)? ?v(olts?)?)\\b",
                                           QRegularExpression::CaseInsensitiveOption);
    if (r.drivesAtRest && (mInFile || mTask.id == "throttle") && !restRx.match(mRequest).hasMatch()) {
        problems.append(tr("The motor is driven while the throttle is released. The command has to depend on the "
                           "throttle."));
    }

    if (trialOf == FileTrial) {
        for (const auto &e: r.errors + problems) {
            mOldTrialProblems.insert(problemKey(e));
        }
        for (const auto &e: r.incomplete ? QStringList() : r.errors.mid(0, 2)) {
            if (!isMissingInSimulation(e)) {
                mFileFacts.append((tr("It stopped with this error in a trial run: %1.").arg(e) + " " + errorHint(e)).trimmed());
            }
        }
        for (const auto &p: problems) {
            mFileFacts.append(tr("In a trial run: %1").arg(p));
        }
        if (mSend) {
            auto send = mSend;
            mSend = nullptr;
            send();
            return;
        }
        if (mTrialWaits) {
            mTrialWaits = false;
            startTrial();
        }
        return;
    }

    // Errors can come from the simulation when it does not have all that the code uses
    mAnswer.tried = r.ran && r.errors.isEmpty() && !r.incomplete;
    // What the file did already is not from the model, unless the request is to fix it
    const bool excuse = mInFile && !mFixesFile;
    for (const auto &e: r.errors.mid(0, 3)) {
        if (r.incomplete || isMissingInSimulation(e) || (excuse && mOldTrialProblems.contains(problemKey(e)))) {
            continue;
        }
        mAnswer.issues.append({0, (tr("The code stopped with an error in a trial run: %1.").arg(e) + " " +
                                   errorHint(e)).trimmed(), true});
    }
    for (const auto &p: problems) {
        if (!excuse || !mOldTrialProblems.contains(problemKey(p))) {
            mAnswer.issues.append({0, tr("In a trial run: %1").arg(p), true});
            mAnswer.tried = false;
        }
    }
    finishAnswer();
}

// The context of the file, and the code of the packages that an answer imports itself, such as a library, so that
// the functions of those are known too
QString LispAiConversation::contextOf(const QString &code) const
{
    static const QRegularExpression packageRx("\\(\\s*import\\s+\"pkg[^\"]*\"[^()]*\\)");
    QString imports;
    auto it = packageRx.globalMatch(code);
    while (it.hasNext()) {
        imports += it.next().captured() + "\n";
    }
    return imports.isEmpty() ? mContext : mContext + LispAiCheck::importedCode(imports, QString(), 1);
}

// The problems of the code of an answer, with the lines as they are in that code
QList<LispAiCheck::Issue> LispAiConversation::checkCode(const QString &code)
{
    const QString context = contextOf(code);
    if (!mInFile) {
        return LispAiCheck::check(code, context, mPlatform, mFirmware);
    }

    auto parts = mEdit.parts(code, &mAnswer.where);
    mAnswer.file = mEdit.applied(parts);
    if (mAnswer.file == mEdit.file) {
        mAnswer.where = tr("nothing to do, the file has this code already");
    }
    auto issues = LispAiCheck::check(mAnswer.file, context, mPlatform, mFirmware);
    if (LispAiCheck::isSyntaxError(issues)) {
        auto own = LispAiCheck::check(code, context, mPlatform, mFirmware);
        if (LispAiCheck::isSyntaxError(own)) {
            return own;
        }
    }

    const QStringList lines = mAnswer.file.split('\n');
    QList<LispAiCheck::Issue> res;
    for (const auto &name: mEdit.changedGlobals(parts)) {
        res.append({0, tr("`%1` is a global that the rest of the file uses with another value. Leave it as it is and use a "
                          "new name or the number itself in the selected code.").arg(name), true});
    }
    // What a new version of code in the file no longer does, which is seldom meant when the request does not say so.
    // Asked once, as it can be what the request needs.
    static const QRegularExpression commandRx("^(set-|canset-|can-send|canmsg-send|gpio-write|pwm-set|eeprom-store|"
                                              "uart-write|conf-set|foc-beep|foc-play|send-data|plot-send|rgbled-|"
                                              "esp-now-send|app-)");
    static const QRegularExpression removesRx("\\b(instead|replac\\w*|remov\\w*|without|no longer|not|never|stop\\w*|"
                                              "delet\\w*|drop|only|rewrit\\w*|simpl\\w*|disabl\\w*|off)\\b|n't",
                                              QRegularExpression::CaseInsensitiveOption);
    // How often code calls a function, without the comments
    auto calls = [](QString text, const QString &name) {
        static const QRegularExpression comments(";[^\n]*");
        return text.remove(comments).count(QRegularExpression("\\(\\s*" + QRegularExpression::escape(name) + "(?![\\w-])"));
    };
    QString replaced;
    for (const auto &p: parts) {
        replaced += mEdit.file.mid(p.from, p.to - p.from) + "\n";
    }
    // An output that the new code switches with a function that only the controller has, such as hw-set-out on the
    // VESC Minim, is moved there and not lost
    static const QRegularExpression outputRx("^(gpio-write|set-aux|pwm-set)");
    bool movedOutput = false;
    for (const auto &name: LispAiIndex::symbols(code)) {
        auto f = LispAiIndex::instance().function(name);
        if (f && !f->hardware.isEmpty() && calls(code, name) > 0 && calls(replaced, name) == 0) {
            movedOutput = true;
        }
    }
    QStringList lost;
    for (const auto &name: LispAiIndex::symbols(replaced)) {
        if (name.contains(commandRx) && !mRequest.contains(name) && LispAiIndex::instance().function(name) &&
                !(movedOutput && name.contains(outputRx))) {
            const int before = calls(replaced, name);
            const int now = calls(code, name);
            if (now == 0) {
                lost.append(tr("calls `%1`, and the new code does not").arg(name));
            } else if (now < before) {
                lost.append(tr("calls `%1` %2 times, and the new code only %3").arg(name).arg(before)
                            .arg(now == 1 ? tr("once") : tr("%1 times").arg(now)));
            }
        }
    }
    if (!lost.isEmpty() && !mFixesFile && !removesRx.match(mRequest).hasMatch()) {
        if (mLostAttempt < 0) {
            mLostAttempt = mFixAttempt;
        }
        res.append({0, tr("The code that this replaces %1. Keep all that the request does not ask to change.")
                    .arg(lost.join(tr(". It also "))), mLostAttempt == mFixAttempt});
    }

    // A question can be answered with the code as it is
    static const QRegularExpression question("^\\s*(why|what|how|where|which|explain)\\b|\\bwhy\\b[^.]*\\?\\s*$|"
                                             "^\\s*(does|do|did|is|are|was|were|when|should|will|can|could)\\b"
                                             "(?! (you|we|i|not)\\b)[^?]*\\?\\s*$",
                                             QRegularExpression::CaseInsensitiveOption);
    if (mAnswer.file == mEdit.file && !question.match(mRequest).hasMatch()) {
        res.append({0, tr("This is the code that the file has already, without a change. Write the code that does this: "
                          "%1").arg(mRequest), true});
    }
    for (auto i: issues) {
        const bool old = mOldProblems.contains(problemKey(i.text));
        // What the file had already is not from the model, except for a name that LispBM does not have and that is in
        // the new code again, which then does not run either
        if (old && !mFixesFile && !i.text.endsWith(" instead.")) {
            continue;
        }
        if (mEdit.isInLoop() && (i.text.contains("this endless loop is inside") || i.text.contains("starts a new thread"))) {
            i.text = QString("Line %1: %2 is already inside a loop that runs all the time. Leave out the loop and the "
                             "sleep, and write only the expression that goes there, such as (if condition a b).")
                    .arg(i.line).arg(mEdit.hasSelection() ? "the selected code" : "the marked place");
        }

        bool found = i.line <= 0;
        int moved = 0;
        for (const auto &p: parts) {
            int first = mEdit.file.left(p.from).count('\n') + 1 + moved;
            int num = p.text.count('\n');
            if (!found && i.line >= first && i.line <= first + num) {
                int line = qMax(1, i.line - first + p.codeLine);
                i.text.replace(QString("Line %1").arg(i.line), QString("Line %1").arg(line));
                i.line = line;
                found = true;
            }
            moved += num - int(mEdit.file.mid(p.from, p.to - p.from).count('\n'));
        }
        if (!found && old) {
            continue;
        }
        if (!found) {
            i.text.replace(QString("Line %1:").arg(i.line), tr("In the rest of the file, at `%1`:")
                           .arg(lines.value(i.line - 1).trimmed().left(60)));
            i.line = 0;
        }
        res.append(i);
    }
    return res;
}

void LispAiConversation::stop()
{
    // The messages stay requests with their answers, as the next request follows them
    if (mClient->isBusy() && !mMessages.isEmpty()) {
        // Without the request that got no answer, which can be sent again
        mMessages.removeLast();
        if (mMessages.size() <= 1) {
            mMessages = QJsonArray();
        }
    } else if (mTrialOf == AnswerTrial || mTrialWaits) {
        // The answer is shown already, and only its trial run is missing
        mMessages.append(QJsonObject({{"role", "assistant"}, {"content", mAnswer.text}}));
    }

    mClient->abort();
    mTrial->stop();
    if (mTrialOf == FileTrial) {
        // What is wrong with the file is not known then
        mTriedFile.clear();
    }
    mTrialOf = NoTrial;
    mTrialWaits = false;
    mSend = nullptr;
    mInC = false;
    mAsksC = false;
}

void LispAiConversation::clear()
{
    stop();
    mAgain = nullptr;
    mMessages = QJsonArray();
    mTask = LispAiTask();
    mTaskId.clear();
    mEdit = LispAiEdit();
}

void LispAiConversation::clientFinished(const QString &reply, const QString &error)
{
    QString text = reply;
    bool bad = !error.isEmpty();
    if (mAsksC && !bad) {
        // The answer in LispBM shows what the function needs. One that reads a value of the device or works with
        // lists or text stays as it is, as the model would write C that only looks like it. So does a helper
        // function that the model took from its examples, which is right as it is.
        mAsksC = false;
        const QString code = LispAiCheck::fixBrackets(LispAiCheck::extractCode(LispAiCheck::withCodeBlock(reply)));
        if (LispAiCheck::onlyCalculates(code, mRequest) && !LispAiPrompt::isHelper(code, mRequest)) {
            mInC = true;
            mLispReply = reply;
            // In C it is the same function, with the parameters of the request or else of this answer
            mCName = LispAiCheck::requestedFunction(mRequest, code, &mCParams);
            mCMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::cSystemPrompt()}}),
                                     QJsonObject({{"role", "user"}, {"content", LispAiPrompt::cMessage(mRequest, mCName, mCParams)}})});
            emit status(tr("Writing the function in C too..."));
            mClient->chat(mCMessages, -1.0, 0.0);
            return;
        }
    } else if (mInC) {
        QString reason;
        const QString lisp = bad ? QString() : LispAiCheck::translateC(reply, mCName, mCParams, &reason);
        if (lisp.isEmpty() && mCAttempt < 1 && !bad) {
            mCAttempt++;
            mCMessages.append(QJsonObject({{"role", "assistant"}, {"content", reply}}));
            mCMessages.append(QJsonObject({{"role", "user"}, {"content", "VESC Tool cannot translate this C code to "
                                           "LispBM. " + reason + "\n\nGive the complete code again without that."}}));
            mClient->chat(mCMessages, -1.0, 0.0);
            return;
        }
        // Without a translation the answer in LispBM is the answer, as without this step
        mInC = false;
        bad = false;
        mFromC = !lisp.isEmpty();
        text = mFromC ? "```lisp\n" + lisp + "```" : mLispReply;
        if (mFromC) {
            // In place of the answer that shows
            emit discarded();
            emit token(text);
        }
    }
    mAsksC = false;

    if (mCProgram && bad && mClient->cutOff()) {
        // A program in C that the model did not end
        askInLisp("The answer was cut off");
        return;
    }
    if (mCProgram && !bad && mFixAttempt == 0 && !reply.contains("```") && !reply.contains("main(")) {
        // An answer without code, as to a question, is shown as it is. What follows is asked as if the request
        // had been answered in LispBM.
        mCProgram = false;
        mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::systemPrompt()}}),
                                QJsonObject({{"role", "user"}, {"content", mLispUser}})});
    }
    if (mCProgram && !bad) {
        // The model goes on with its code in C, and its translation is what is checked, tried and shown
        QString reason;
        const QString lisp = LispAiCheck::translateCProgram(reply, &reason);
        mCReply = reply;
        if (lisp.isEmpty() && mFixAttempt < maxFixAttempts()) {
            mFixAttempt++;
            mMessages.append(QJsonObject({{"role", "assistant"}, {"content", reply}}));
            mMessages.append(QJsonObject({{"role", "user"}, {"content", "VESC Tool cannot translate this C code to "
                                          "LispBM. " + reason + "\n\nGive the complete code again without that."}}));
            emit discarded();
            emit status(tr("The C code could not be translated, asking again..."));
            mClient->chat(mMessages, -1.0, 0.0);
            return;
        }
        if (lisp.isEmpty()) {
            askInLisp(reason);
            return;
        }
        mFromC = true;
        // What the model says before its code stays, with the names as LispBM has them, unless it is about the C
        static const QRegularExpression aboutCRx("\\b(main|s?n?printf|u?int\\d+_t|lbm_value|in C|C code)\\b");
        static const QRegularExpression nameRx("\\b[a-z][a-z0-9]*(?:_[a-z0-9]+)+\\b");
        QString said = reply.contains("```") ? reply.section("```", 0, 0).trimmed() : QString();
        if (said.contains(aboutCRx)) {
            said.clear();
        }
        auto names = nameRx.globalMatch(said);
        while (names.hasNext()) {
            const auto m = names.next();
            said.replace(m.capturedStart(), m.capturedLength(), m.captured().replace('_', '-'));
        }
        text = (said.isEmpty() ? QString() : said + "\n\n") + "```lisp\n" + lisp + "```";
        emit discarded();
        emit token(text);
    }

    if (bad) {
        if (text.isEmpty() && !mMessages.isEmpty()) {
            // The request can be sent again
            mMessages.removeLast();
            if (mMessages.size() <= 1) {
                clear();
            }
        } else {
            mMessages.append(QJsonObject({{"role", "assistant"}, {"content", text}}));
        }
        emit failed(text, error);
        return;
    }

    mAnswer = Answer();
    mAnswer.text = mTask.writesCode ? LispAiCheck::withCodeBlock(text) : text;
    QString raw;
    mAnswer.code = LispAiCheck::extractCode(mAnswer.text, &raw);
    mAnswer.attempt = mFixAttempt;
    mAnswer.reviewed = mReviewed;
    mAnswer.fromC = mFromC;
    mAnswer.replaced = mFromC ? mLispReply : QString();
    mAnswer.c = mCProgram ? mCReply : QString();
    mFromC = false;
    mTried = false;
    mAnswer.issues = mReview;

    if (!mAnswer.code.isEmpty() && mTask.writesCode) {
        auto &a = mAnswer;
        auto setCode = [&](const QString &code) {
            a.text.replace(raw, code);
            a.code = raw = code;
            a.issues = checkCode(code);
        };
        auto syntaxError = [&]() {
            return LispAiCheck::isSyntaxError(a.issues);
        };

        setCode(a.code);
        QList<LispAiCheck::Issue> notes;
        if (a.fromC) {
            notes.append({0, mCProgram ? tr("The model wrote this program in C, and VESC Tool translated it to "
                                            "LispBM.") :
                                         tr("The model wrote this function in C, and VESC Tool translated it to "
                                            "LispBM."), false});
        }
        // A name in capitals that the C code does not define became a symbol. One that the documentation and the
        // examples do not have is made up, as a font is that was not imported.
        const QString made = a.fromC && mCProgram ? LispAiCheck::madeUpSymbols(a.code) : QString();
        if (!made.isEmpty()) {
            notes.append({0, made, true});
        }
        if (syntaxError()) {
            QString fixed = LispAiCheck::fixBrackets(a.code);
            if (!fixed.isEmpty() && fixed != a.code) {
                setCode(fixed);
                notes.append({0, tr("Some brackets did not match and were corrected from the indentation, so check "
                                    "that the parts of the code are where they should be."), false});
            }
        }

        // A function without arguments still has the list for them, which small models leave out before a block
        static const QRegularExpression noArgsRx("\\(defun\\s+([^\\s(){}]+)\\s*\\{");
        if (a.code.contains(noArgsRx)) {
            setCode(QString(a.code).replace(noArgsRx, "(defun \\1 () {"));
        }

        bool sleeps = false;
        QString fixed = LispAiCheck::fixBodies(a.code, &sleeps);
        if (fixed != a.code && !syntaxError()) {
            setCode(fixed);
            if (sleeps) {
                notes.append({0, tr("The `sleep` after `recv` was removed, as `recv` waits for the next event by itself and "
                                    "events would be handled late with it."), false});
            }
        }

        QStringList renamed;
        fixed = syntaxError() ? a.code : LispAiCheck::fixNames(a.code, mPlatform, mFirmware, &renamed);
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("`%1` cannot be the name of a variable in LispBM, as it has that itself. It got a 2 at "
                                "its end.").arg(renamed.join("`, `")), false});
        }

        // An import as the value of a definition, which small models write for a font: import defines the name itself
        static const QRegularExpression importRx(
                    "\\(def\\s+([^\\s()]+)\\s+(?:\\(import\\s+(\"[^\"]+\")(?:\\s+'[^\\s()]+)?\\s*\\)|"
                    "(\"pkg(?:::[\\w-]+)?@[^\"]+\"))\\s*\\)");
        fixed = a.code;
        fixed.replace(importRx, "(import \\2\\3 '\\1)");
        if (fixed != a.code && !syntaxError()) {
            setCode(fixed);
            notes.append({0, tr("An import was written as the value of a definition, and was changed to the form of "
                                "`import`, which takes the file and the name to define."), false});
        }

        // A library among the packages that the code uses without the lines that import it, which small models leave
        // out. Only for a whole program, as their place in a file is its start.
        const QString imports = mInFile || syntaxError() ? QString() : LispAiIndex::instance().libraryImports(a.code);
        if (!imports.isEmpty()) {
            setCode(imports + "\n" + a.code);
            notes.append({0, tr("The lines that import the library were added, as the code uses its functions."), false});
        }

        QStringList added;
        QString shown;
        for (const auto &m: std::as_const(mMessages)) {
            shown += m.toObject().value("role").toString() == "user" ? m.toObject().value("content").toString() : QString();
        }
        fixed = syntaxError() ? a.code : LispAiCheck::fixCalls(a.code, contextOf(a.code) + "\n" +
                                                               (mInFile ? mEdit.file : QString()), &added, shown);
        if (fixed != a.code) {
            setCode(fixed);
            if (!added.isEmpty()) {
                notes.append({0, tr("LispBM has no `%1`, so a function for it was added.").arg(added.join("`, `")), false});
            }
        }

        // A long name with one letter wrong, such as disp-load-ss1306, when only one function is that close to it
        static const QRegularExpression unknownRx("`([^`]+)` is not a LispBM or VESC function and it is not defined");
        fixed = a.code;
        QStringList spelled;
        for (const auto &i: std::as_const(a.issues)) {
            const QString name = unknownRx.match(i.text).captured(1);
            const QString close = name.size() < 8 || syntaxError() ? QString() :
                                      LispAiIndex::instance().oneLetterFrom(name, mPlatform, mFirmware);
            if (!close.isEmpty() && !spelled.contains(close)) {
                fixed.replace(QRegularExpression("\\(" + QRegularExpression::escape(name) + "(?=[\\s)])"), "(" + close);
                spelled.append(close);
            }
        }
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("The name of a function was one letter off, and was changed to `%1`.")
                          .arg(spelled.join("`, `")), false});
        }

        // An endless loop at the top level would stop the rest of the file from running
        fixed = mInFile && !syntaxError() ? mEdit.withThreads(a.code) : a.code;
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("The loop runs in a thread of its own, so that the rest of the file runs too."), false});
        }
        a.issues += notes;

        if (!LispAiCheck::hasErrors(a.issues) && canTry(runCode())) {
            emit status(tr("Trial run in the simulation..."));
            mTried = true;
            startTrial();
            return;
        }
    }

    finishAnswer();
}

// The request again in LispBM, when the program in C could not be translated or still has errors after the repairs.
// It starts over without the C, which the model would otherwise keep repairing. Needed for a few requests in a
// hundred.
void LispAiConversation::askInLisp(const QString &why)
{
    LispAiLog::add("inLisp", {{"why", why}});
    mCProgram = false;
    mCFailed = true;
    mTriedLisp = true;
    mFixAttempt = 0;
    mLostAttempt = -1;
    mFailedCode.clear();
    mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::systemPrompt()}}),
                            QJsonObject({{"role", "user"}, {"content", mLispUser}})});
    emit discarded();
    emit status(tr("The program in C did not work, asking for it in LispBM..."));
    mClient->chat(mMessages, -1.0, 0.0);
}

void LispAiConversation::finishAnswer()
{
    mMessages.append(QJsonObject({{"role", "assistant"}, {"content", mCProgram ? mCReply : mAnswer.text}}));

    // Another object, as the receiver can start the next answer
    Answer a = mAnswer;
    if (LispAiCheck::hasErrors(a.issues) && mTask.writesCode && mFixAttempt < maxFixAttempts()) {
        mFixAttempt++;
        a.fixing = true;
        a.attempt = mFixAttempt;
        emit answered(a);
        QString request = LispAiCheck::repairRequest(a.issues);
        if (mCProgram) {
            request = LispAiCheck::inCTerms(request.replace("```lisp", "```c").replace(
                                                "I checked your code with the LispBM compiler",
                                                "I translated your code to LispBM, ran it and checked it with the "
                                                "LispBM compiler"));
        }
        // The same code again means that the model is stuck, so let it vary more
        bool stuck = mFixAttempt > 1 && a.code.simplified() == mFailedCode.simplified();
        if (stuck) {
            request += " This is the same code as before the last fix, so solve it in a different and simpler way.";
        }
        mFailedCode = a.code;
        mMessages.append(QJsonObject({{"role", "user"}, {"content", request}}));
        mClient->chat(mMessages, stuck ? 0.7 : -1.0);
        return;
    }

    if (mCProgram && mTask.writesCode && LispAiCheck::hasErrors(a.issues)) {
        a.fixing = true;
        emit answered(a);
        askInLisp("Errors after the repairs");
        return;
    }

    mLastInC = mCProgram;
    if (mCProgram) {
        // What follows is about the code in LispBM that the user has, so the conversation goes on as if it had
        // been in LispBM
        mCProgram = false;
        mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::systemPrompt()}}),
                                QJsonObject({{"role", "user"}, {"content", mLispUser}}),
                                QJsonObject({{"role", "assistant"}, {"content", a.text}})});
    }

    if (mTried) {
        // In place of that of the trial run
        emit status(tr("Done"));
    }
    emit answered(a);
}
