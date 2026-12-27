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

#include "spellcheck.h"
#include "llm/llmclient.h"
#include "llm/llmmodels.h"
#include "lisptools/lispindex.h"
#include "utility.h"
#include <QCoreApplication>
#include <QHash>
#include <QHelpEvent>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSettings>
#include <QTextDocument>
#include <QTimer>
#include <QToolTip>

// How much text the model gets at a time. It finds less in long lists, and short ones take more time.
static const int kMaxChars = 1200;
// Underlines are applied again on every cursor move
static const int kMaxFound = 100;

static QPointer<SpellCheck> runningCheck;

SpellCheck::SpellCheck(QPlainTextEdit *edit, Type type) : QObject(edit), mEdit(edit), mType(type)
{
    edit->installEventFilter(this);
    edit->viewport()->installEventFilter(this);
    // A suggestion is gone when its words were changed
    connect(edit, &QPlainTextEdit::textChanged, this, [this]() {
        const int before = mFound.size();
        mFound.removeIf([](const Found &f) { return f.cursor.selectedText() != f.wrong; });
        if (mFound.size() != before) {
            emit markersChanged();
        }
    });
}

SpellCheck::~SpellCheck()
{
    if (runningCheck == this) {
        client()->abort();
    }
}

bool SpellCheck::isEnabled()
{
    return QSettings().value("lispAi/spelling", true).toBool();
}

// One for all editors, as a client stops the model on this computer when it is deleted. It gives way to the others.
LlmClient *SpellCheck::client()
{
    static QPointer<LlmClient> client;
    if (!client) {
        client = new LlmClient(QCoreApplication::instance());
        client->setGivesWay(true);
    }
    return client;
}

// ---------------------------------------------------------------------------------------------------------------
// What is checked
// ---------------------------------------------------------------------------------------------------------------

// If a line of a comment is text. Code that is commented out, names alone and lines of dashes are not.
static bool isText(const QString &line)
{
    static const QRegularExpression wordRx("(?<![\\w-])[A-Za-z][a-z']+(?![\\w-])");
    static const QRegularExpression codeRx("[;{}]\\s*$|^[)}\\]]|^\\([\\w-]+ .*\\)$|\\w\\(.*\\)\\s*$|^\\w+(\\.\\w+)* *[=:] *\\S+$|"
                                           "^(var|let|property|import|function|return|if ?\\() ?");
    static const QString symbols("(){}[]=<>;|_&*#\\");
    int words = 0;
    for (auto it = wordRx.globalMatch(line); it.hasNext(); it.next()) {
        words++;
    }
    if (words < 2 || line.startsWith('@')) {
        return false;
    }
    if (words >= 8) {
        return true;
    }
    const auto num = std::count_if(line.begin(), line.end(), [](QChar c) { return symbols.contains(c); });
    return num * 6 < line.size() && !codeRx.match(line).hasMatch();
}

static void append(SpellCheck::Text &text, const QString &doc, int start, int end, bool fixed = false)
{
    for (int i = start; i < end; i++) {
        text.text += doc[i];
        text.pos += fixed ? -1 : i;
    }
}

// Lines that belong together are one text, as a sentence can go on in the next line
static void newLine(SpellCheck::Text &text)
{
    if (!text.text.isEmpty()) {
        text.text += ' ';
        text.pos += -1;
    }
}

static void addNames(QSet<QString> *names, const QString &code)
{
    static const QRegularExpression nameRx("[A-Za-z_][\\w-]*");
    for (auto it = nameRx.globalMatch(code); it.hasNext();) {
        names->insert(it.next().captured());
    }
}

static QVector<SpellCheck::Text> markdownTexts(const QString &doc, QSet<QString> *names)
{
    // Code, images, links, addresses and tags in a line
    static const QRegularExpression partRx("(`+)(.+?)\\1|!\\[[^\\]]*\\]\\([^)]*\\)|\\[([^\\]]*)\\]\\([^)]*\\)|https?://\\S+|<[^>]+>|\\*+");
    static const QRegularExpression fenceRx("^\\s*(```|~~~)");
    static const QRegularExpression startRx("^\\s*(#+|[-*+]|\\d+[.)]|[|>])\\s");
    QVector<SpellCheck::Text> res(1);
    bool fence = false, list = false;
    int start = 0;
    for (const auto &line: doc.split('\n')) {
        const int lineStart = start;
        start += line.size() + 1;
        const bool isFence = fenceRx.match(line).hasMatch();
        const auto first = startRx.match(line);
        const bool isEmpty = line.trimmed().isEmpty();
        // Four spaces are code after an empty line, but not in a list
        const bool isCode = fence || (res.last().text.isEmpty() && !list && !first.hasMatch() && line.startsWith("    "));
        if (isFence || isCode || isEmpty || first.hasMatch()) {
            if (!res.last().text.isEmpty()) {
                res.append(SpellCheck::Text());
            }
        }
        if (isFence) {
            fence = !fence;
        }
        if (isFence || isCode || isEmpty) {
            addNames(names, line);
            continue;
        }
        list = first.hasMatch() || (list && line.startsWith(' '));

        newLine(res.last());
        int from = first.hasMatch() ? first.capturedEnd() : line.size() - line.trimmed().size() - (line.endsWith(' ') ? 1 : 0);
        from = qBound(0, from, int(line.size()));
        for (auto it = partRx.globalMatch(line, from); it.hasNext();) {
            const auto m = it.next();
            append(res.last(), doc, lineStart + from, lineStart + m.capturedStart());
            if (m.hasCaptured(3)) {
                append(res.last(), doc, lineStart + m.capturedStart(3), lineStart + m.capturedEnd(3));
            } else if (m.hasCaptured(1) || m.captured().startsWith("http")) {
                append(res.last(), doc, lineStart + m.capturedStart(), lineStart + m.capturedEnd(), true);
                addNames(names, m.captured(2));
            }
            from = m.capturedEnd();
        }
        append(res.last(), doc, lineStart + from, lineStart + line.size());
    }
    res.removeIf([](const SpellCheck::Text &t) {
        return !isText(t.text) || std::all_of(t.pos.begin(), t.pos.end(), [](int p) { return p < 0; });
    });
    return res;
}

QVector<SpellCheck::Text> SpellCheck::texts(const QString &doc, Type type, QSet<QString> *names)
{
    if (type == Markdown) {
        return markdownTexts(doc, names);
    }

    QVector<Text> res;
    int lastLine = -2, line = 0, lineStart = 0, codeStart = 0;
    const int size = doc.size();

    // A line of a comment, from its marker to its end
    auto add = [&](int start, int end) {
        static const QString around(" \t\r*;/!-=#");
        const bool alone = QStringView(doc).mid(lineStart, start - lineStart).trimmed().isEmpty();
        int from = start;
        while (from < end && around.contains(doc[from])) {
            from++;
        }
        while (end > from && QStringLiteral(" \t\r*/-=").contains(doc[end - 1])) {
            end--;
        }
        const QString text = doc.mid(from, end - from);
        // The last word of a sentence can be alone in its line
        static const QRegularExpression endRx("^[A-Za-z' ]+[.!?)]*$");
        const bool goesOn = alone && lastLine == line - 1;
        if (!isText(text) && !(goesOn && endRx.match(text).hasMatch())) {
            lastLine = -2;
            return;
        }
        if (!goesOn) {
            res.append(Text());
        }
        newLine(res.last());
        append(res.last(), doc, from, end);
        lastLine = alone ? line : -2;
    };

    // C code in LispBM has the comments of QML
    bool isC = type == Qml;
    int i = 0;
    auto newLineAt = [&](int pos) {
        line++;
        lineStart = pos + 1;
    };
    while (i < size) {
        const QChar c = doc[i];
        if (c == '\n') {
            newLineAt(i++);
        } else if (type == LispBM && c == '@' && doc.mid(i, 13) == "@VESC_C_BEGIN") {
            isC = true;
            i += 13;
        } else if (type == LispBM && c == '@' && doc.mid(i, 11) == "@VESC_C_END") {
            isC = false;
            i += 11;
        } else if (c == '"' || (isC && (c == '\'' || c == '`'))) {
            addNames(names, doc.mid(codeStart, i - codeStart));
            for (i++; i < size && doc[i] != c; i++) {
                if (doc[i] == '\n') {
                    if (isC && c != '`') {
                        break; // Not closed, or an apostrophe
                    }
                    newLineAt(i);
                } else if (doc[i] == '\\') {
                    i++;
                }
            }
            if (i < size && doc[i] == c) {
                i++;
            }
            i = codeStart = qMin(i, size);
        } else if (!isC && c == '\\' && doc.mid(i + 1, 1) == "#") {
            i += 3; // A character, such as \#;
        } else if (isC ? doc.mid(i, 2) == "//" : c == ';') {
            addNames(names, doc.mid(codeStart, i - codeStart));
            int end = doc.indexOf('\n', i);
            end = end < 0 ? size : end;
            add(i, end);
            i = codeStart = end;
        } else if (isC && doc.mid(i, 2) == "/*") {
            addNames(names, doc.mid(codeStart, i - codeStart));
            int end = doc.indexOf("*/", i + 2);
            end = end < 0 ? size : end;
            while (i < end) {
                int lineEnd = doc.indexOf('\n', i);
                lineEnd = lineEnd < 0 || lineEnd > end ? end : lineEnd;
                add(i, lineEnd);
                i = lineEnd;
                if (i < end) {
                    newLineAt(i++);
                }
            }
            i = codeStart = qMin(end + 2, size);
        } else {
            i++;
        }
    }
    addNames(names, doc.mid(codeStart));
    return res;
}

// ---------------------------------------------------------------------------------------------------------------
// The model
// ---------------------------------------------------------------------------------------------------------------

QString SpellCheck::systemMessage()
{
    return "You check the spelling and grammar of comments in program code. Each line is a number and a comment.\n"
           "Answer with one line for each mistake: the number, the wrong words as they are in the comment, and the right "
           "words, in this format:\n"
           "3: recieve -> receive\n"
           "Only report words that are misspelled and clear grammar mistakes, such as a wrong or missing word. Comments are "
           "often short notes without a verb, a capital letter or a full stop, which is right. Names of functions, "
           "variables, products and units are right as they are. Do not improve the style. If there are no mistakes, "
           "answer: none";
}

QString SpellCheck::userMessage(const QVector<Text> &texts)
{
    QStringList res;
    for (const auto &t: texts) {
        res.append(QString("%1: %2").arg(res.size() + 1).arg(t.text));
    }
    return res.join('\n');
}

// A word without the punctuation around it
static QStringView core(QStringView word)
{
    static const QString around(".,:;!?()\"'`");
    while (!word.isEmpty() && around.contains(word.first())) {
        word = word.mid(1);
    }
    while (!word.isEmpty() && around.contains(word.last())) {
        word.chop(1);
    }
    return word;
}

// Small words that are mixed up are in the same group. The others have 0.
static int smallWordGroup(const QString &word)
{
    static const QHash<QString, int> groups = []() {
        QHash<QString, int> res;
        int num = 0;
        for (const auto &group: {"a an the", "am is are was were be been", "has have had", "do does did", "than then",
                                 "to too", "its it's", "there their they're", "this these", "that those", "of off",
                                 "no not", "in on"}) {
            num++;
            for (const auto &w: QString(group).split(' ')) {
                res.insert(w, num);
            }
        }
        return res;
    }();
    return groups.value(word.toLower());
}

// If it is a plain word, and not a name or a number
static bool isWord(const QString &word)
{
    static const QRegularExpression rx("^[A-Za-z][a-z']*$");
    return rx.match(word).hasMatch();
}

// If the model can be right that one word should be the other. Another word that is not alike is a change of the
// style or the meaning, and what is not a plain word is a name or a number.
static bool canBeWrong(const QString &wrong, const QString &right, const QSet<QString> &names)
{
    if (!isWord(wrong) || !isWord(right)) {
        return false;
    }
    const int group = smallWordGroup(wrong), other = smallWordGroup(right);
    if (group && other) {
        return group == other;
    }
    if (names.contains(wrong)) {
        return false;
    }
    QString a = wrong.toLower(), b = right.toLower();
    // Another form of a word, such as press for pressed, was nearly always right as it was
    static const QRegularExpression endRx("^(e?s|e?d|e?st|e?r|ing)$");
    if (a.startsWith(b) && endRx.match(a.mid(b.size())).hasMatch()) {
        return false;
    }
    const int size = qMax(a.size(), b.size());
    const int distance = LispIndex::editDistance(a, b);
    // The same letters in another order also count, such as teh
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b || (distance <= qMax(2, size / 4) && distance * 2 <= size);
}

QVector<SpellCheck::Suggestion> SpellCheck::suggestions(const QString &answer, const QVector<Text> &texts,
                                                        const QSet<QString> &names)
{
    static const QRegularExpression lineRx("^\\s*(\\d+)\\s*[:.]\\s*(.+?)\\s*(?:->|→)\\s*(.+?)\\s*$");
    static const QRegularExpression spaceRx("\\s+");
    QVector<Suggestion> res;

    for (const auto &line: answer.split('\n')) {
        const auto m = lineRx.match(line);
        const int num = m.captured(1).toInt() - 1;
        if (!m.hasMatch() || num < 0 || num >= texts.size()) {
            continue;
        }

        const Text &text = texts[num];
        QString from = m.captured(2), to = m.captured(3);
        if (from.size() > 2 && to.size() > 2 && from.startsWith('"') && from.endsWith('"') && to.startsWith('"') &&
                to.endsWith('"')) {
            from = from.mid(1, from.size() - 2);
            to = to.mid(1, to.size() - 2);
        }

        // The words that are not the same in both
        QStringList wrong = from.split(spaceRx), right = to.split(spaceRx);
        auto same = [](const QString &a, const QString &b) { return core(a).compare(core(b), Qt::CaseInsensitive) == 0; };
        QString before, after;
        while (!wrong.isEmpty() && !right.isEmpty() && same(wrong.first(), right.first())) {
            before = wrong.takeFirst();
            right.removeFirst();
        }
        while (!wrong.isEmpty() && !right.isEmpty() && same(wrong.last(), right.last())) {
            after = wrong.takeLast();
            right.removeLast();
        }
        for (auto list: {&wrong, &right}) {
            for (auto &w: *list) {
                w = core(w).toString();
            }
        }

        // Where the words of the model are in the text
        QStringList escaped;
        for (const auto &w: from.split(spaceRx)) {
            escaped.append(QRegularExpression::escape(w));
        }
        QVector<int> places;
        for (auto it = QRegularExpression("(?<![\\w-])" + escaped.join("\\s+") + "(?![\\w-])").globalMatch(text.text); it.hasNext();) {
            places.append(it.next().capturedStart());
        }

        // Suggests other words for some of those at the places
        auto add = [&](const QStringList &words, const QString &other) {
            QStringList rx;
            for (const auto &w: words) {
                rx.append(QRegularExpression::escape(w));
            }
            for (int place: std::as_const(places)) {
                const auto at = QRegularExpression("(?<![\\w-])" + rx.join("\\s+") + "(?![\\w-])").match(text.text, place);
                if (!at.hasMatch()) {
                    continue;
                }
                const int start = text.pos[at.capturedStart()], end = text.pos[at.capturedEnd() - 1] + 1;
                // Not over two lines, and not in what stays as it is
                const bool isWhole = start >= 0 && end - start == at.capturedLength() &&
                        !text.pos.mid(at.capturedStart(), at.capturedLength()).contains(-1);
                const bool isNew = std::none_of(res.begin(), res.end(), [&](const Suggestion &s) {
                    return s.start < end && start < s.end;
                });
                if (isWhole && isNew) {
                    res.append({start, end, other});
                }
            }
        };

        // A small word alone can be any of them
        if (places.isEmpty() || (places.size() > 1 && escaped.size() == 1 && (from.size() < 3 || smallWordGroup(from)))) {
            continue;
        }

        if (wrong.size() == right.size()) {
            bool ok = !wrong.isEmpty();
            for (int i = 0; i < wrong.size(); i++) {
                ok = ok && (same(wrong[i], right[i]) || canBeWrong(wrong[i], right[i], names));
            }
            for (int i = 0; ok && i < wrong.size(); i++) {
                if (!same(wrong[i], right[i])) {
                    add({wrong[i]}, right[i]);
                }
            }
        } else if (right.isEmpty() && wrong.size() == 1) {
            // A word that is there twice. The model also adds words to short notes, which do not need them.
            if (!before.isEmpty() && same(wrong[0], before)) {
                add({core(before).toString(), wrong[0]}, core(before).toString());
            } else if (!after.isEmpty() && same(wrong[0], after)) {
                add({wrong[0], core(after).toString()}, core(after).toString());
            }
        } else if (wrong.size() == 2 && right.size() == 1) {
            // Two words that should be one
            const QString joined = wrong.join(QString());
            if (joined.compare(right[0], Qt::CaseInsensitive) == 0 && isWord(joined)) {
                add(wrong, right[0]);
            }
        }
    }
    return res;
}

void SpellCheck::start()
{
    stop();
    if (runningCheck) {
        runningCheck->stop();
    }

    const auto selected = mEdit->textCursor();
    const bool all = !selected.hasSelection();
    mNames.clear();
    mTexts = texts(mEdit->toPlainText(), mType, &mNames);
    if (mType == LispBM) {
        LispIndex::instance().update();
        for (const auto &n: LispIndex::instance().names()) {
            mNames.insert(n);
        }
    }

    // The place moves when something before it is changed
    for (auto &t: mTexts) {
        const auto notCode = [](int p) { return p >= 0; };
        const int start = *std::find_if(t.pos.begin(), t.pos.end(), notCode);
        const int end = *std::find_if(t.pos.rbegin(), t.pos.rend(), notCode) + 1;
        t.place = QTextCursor(mEdit->document());
        t.place.setPosition(start);
        t.place.setPosition(end, QTextCursor::KeepAnchor);
        t.start = start;
        t.before = t.place.selectedText();
    }
    mTexts.removeIf([&](const Text &t) {
        return !all && (t.place.selectionEnd() <= selected.selectionStart() || t.start >= selected.selectionEnd());
    });

    // What was found there before is found again
    const int before = mFound.size();
    mFound.removeIf([&](const Found &f) {
        return all || (f.cursor.selectionStart() < selected.selectionEnd() && f.cursor.selectionEnd() > selected.selectionStart());
    });
    if (mFound.size() != before) {
        emit markersChanged();
    }

    if (mTexts.isEmpty()) {
        done(mType == Markdown ? tr("There is no text to check") : tr("There are no comments to check"));
        return;
    }
    if (LlmClient::isAnyBusy()) {
        done(tr("The language model is busy. Try again when it is done."));
        return;
    }

    mTotal = mTexts.size();
    runningCheck = this;
    connect(client(), &LlmClient::token, this, [this](const QString &text) {
        mAnswer += text;
        if (mAnswer.size() > 3 * kMaxChars || (text.contains('\n') && isEnough())) {
            client()->abort();
            answered(mAnswer);
        }
    });
    connect(client(), &LlmClient::finished, this, [this](const QString &text, const QString &error) {
        if (!error.isEmpty() && (!client()->cutOff() || text.trimmed().isEmpty())) {
            done(error.toHtmlEscaped().replace('\n', "<br>") + QString(" <a href=\"settings\">%1</a>").arg(tr("Settings")));
        } else {
            answered(text);
        }
    });
    connect(client(), &LlmClient::gaveWay, this, [this]() {
        done(tr("The spelling check was stopped, as the language model was asked something else"));
    });
    next();
}

void SpellCheck::stop()
{
    if (runningCheck == this) {
        client()->abort();
        done(QString());
    }
}

// Asks about the next texts
void SpellCheck::next()
{
    if (mTexts.isEmpty() || mFound.size() >= kMaxFound) {
        const int num = mFound.size();
        done(num == 0 ? tr("No mistakes found") : num == 1 ? tr("1 suggestion") : tr("%1 suggestions").arg(num));
        return;
    }

    showLabel(tr("Checking the spelling, %1 %").arg(100 * (mTotal - mTexts.size()) / mTotal) +
              QString(" <a href=\"stop\">%1</a>").arg(tr("Stop")));
    mAsked.clear();
    mAnswer.clear();
    int size = 0;
    while (!mTexts.isEmpty() && (mAsked.isEmpty() || size + mTexts.first().text.size() < kMaxChars)) {
        mAsked.append(mTexts.takeFirst());
        size += mAsked.last().text.size();
    }
    client()->chat({QJsonObject({{"role", "system"}, {"content", systemMessage()}}),
                    QJsonObject({{"role", "user"}, {"content", userMessage(mAsked)}})}, 0.0);
}

// When there are no mistakes left to tell, a model can go on with words that are right, with the example or with thinking
bool SpellCheck::isEnough() const
{
    auto lines = mAnswer.split('\n');
    lines.removeLast();
    lines.removeAll(QString());
    return std::count_if(lines.begin(), lines.end(), [this](const QString &line) {
        return suggestions(line, mAsked, mNames).isEmpty();
    }) > 3;
}

void SpellCheck::answered(const QString &text)
{
    const int before = mFound.size();
    for (const auto &s: suggestions(text, mAsked, mNames)) {
        const auto t = std::find_if(mAsked.begin(), mAsked.end(), [&](const Text &t) { return t.pos.contains(s.start); });
        if (t == mAsked.end() || t->place.selectedText() != t->before) {
            continue; // It was changed since the start
        }
        const int moved = t->place.selectionStart() - t->start;
        Found f;
        f.cursor = QTextCursor(mEdit->document());
        f.cursor.setPosition(s.start + moved);
        f.cursor.setPosition(s.end + moved, QTextCursor::KeepAnchor);
        f.wrong = f.cursor.selectedText();
        f.right = s.right;
        mFound.append(f);
    }
    if (mFound.size() != before) {
        emit markersChanged();
    }
    next();
}

// The text is shown for a while, and errors until they are clicked
void SpellCheck::done(const QString &text)
{
    const bool isError = text.contains("<a ");
    if (runningCheck == this) {
        client()->disconnect(this);
        runningCheck = nullptr;
    }
    mTexts.clear();
    mAsked.clear();
    showLabel(text);
    if (!text.isEmpty() && !isError) {
        QTimer::singleShot(8000, mLabel, [this, text]() {
            if (mLabel->text() == text) {
                mLabel->hide();
            }
        });
    }
    emit finished();
}

// ---------------------------------------------------------------------------------------------------------------
// The editor
// ---------------------------------------------------------------------------------------------------------------

void SpellCheck::addToMenu(QMenu *menu, const QPoint &pos)
{
    menu->addSeparator();
    const int i = foundAt(pos);
    if (i >= 0) {
        const auto cursor = mFound[i].cursor;
        const QString right = mFound[i].right;
        menu->addAction(tr("Replace with \"%1\"").arg(right), this, [cursor, right]() {
            QTextCursor(cursor).insertText(right);
        });
        menu->addAction(tr("Ignore Suggestion"), this, [this, cursor]() {
            mFound.removeIf([&](const Found &f) { return f.cursor == cursor; });
            emit markersChanged();
        });
    }
    if (runningCheck == this) {
        menu->addAction(tr("Stop Checking Spelling"), this, &SpellCheck::stop);
    } else {
        menu->addAction(mEdit->textCursor().hasSelection() ? tr("Check Spelling of Selection") : tr("Check Spelling"),
                        this, &SpellCheck::start);
    }
}

QList<QTextEdit::ExtraSelection> SpellCheck::markers() const
{
    QList<QTextEdit::ExtraSelection> res;
    for (const auto &f: mFound) {
        QTextEdit::ExtraSelection m;
        m.cursor = f.cursor;
        m.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        m.format.setUnderlineColor(Utility::getAppQColor("infoText"));
        res.append(m);
    }
    return res;
}

int SpellCheck::foundAt(const QPoint &pos) const
{
    const int p = mEdit->cursorForPosition(pos).position();
    for (int i = 0; i < mFound.size(); i++) {
        if (p >= mFound[i].cursor.selectionStart() && p <= mFound[i].cursor.selectionEnd()) {
            return i;
        }
    }
    return -1;
}

void SpellCheck::showLabel(const QString &text)
{
    if (!mLabel) {
        mLabel = new QLabel(mEdit);
        connect(mLabel, &QLabel::linkActivated, this, [this](const QString &link) {
            if (link == "settings") {
                LlmModels::open(mEdit);
            }
            stop();
            mLabel->hide();
        });
    }
    // As the box of the C code, set here so that it follows theme changes
    mLabel->setStyleSheet(QString("QLabel { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
                                  "padding: 4px 7px; }").arg(Utility::getAppHexColor("raisedBackground"),
                                                             Utility::getAppHexColor("titleText"),
                                                             Utility::getAppHexColor("lineStrongSolid")));
    mLabel->setText(text);
    mLabel->setVisible(!text.isEmpty());
    placeLabel();
}

void SpellCheck::placeLabel()
{
    const QRect view = mEdit->viewport()->geometry();
    const int most = view.width() - 20;
    mLabel->setWordWrap(false);
    QSize size = mLabel->sizeHint();
    if (size.width() > most) {
        mLabel->setWordWrap(true);
        size = QSize(most, mLabel->heightForWidth(most));
    }
    mLabel->resize(size);
    mLabel->move(view.right() - mLabel->width() - 10, view.bottom() - mLabel->height() - 10);
    mLabel->raise();
}

bool SpellCheck::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == mEdit && event->type() == QEvent::Resize && mLabel && mLabel->isVisible()) {
        QTimer::singleShot(0, this, &SpellCheck::placeLabel);
    } else if (obj == mEdit->viewport() && event->type() == QEvent::ToolTip && !mFound.isEmpty()) {
        const auto help = static_cast<QHelpEvent*>(event);
        const int i = foundAt(help->pos());
        if (i >= 0) {
            QToolTip::showText(help->globalPos(), tr("%1 -> %2").arg(mFound[i].wrong, mFound[i].right), mEdit->viewport());
            return true;
        }
    }
    return QObject::eventFilter(obj, event);
}
