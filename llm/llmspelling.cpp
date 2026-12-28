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

#include "llmspelling.h"
#include "llmclient.h"
#include "lisptools/lispindex.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>

// How much text the model gets at a time. It finds less in long lists, and short ones take more time.
static const int kMaxChars = 1200;
// How long to wait after the model did not answer before it is asked again without a click, in ms
static const int kRetryTime = 60000;

static QPointer<LlmSpelling> runningCheck;
// If there was a model at the last try, and when there was none
static bool isThere = false;
static QElapsedTimer noModel;

LlmSpelling::LlmSpelling(QObject *parent) : QObject(parent)
{
}

LlmSpelling::~LlmSpelling()
{
    stop();
}

bool LlmSpelling::isEnabled()
{
    return QSettings().value("lispAi/spelling", true).toBool();
}

// One for all, as a client stops the model on this computer when it is deleted. It gives way to the others.
LlmClient *LlmSpelling::client()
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

// If a line of a comment is text. Code that is commented out and lines of dashes are not.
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
    if (words == 1) {
        static const QRegularExpression aloneRx("^[A-Za-z][a-z']{3,}[.:!?]?$");
        return aloneRx.match(line).hasMatch();
    }
    if (words == 0 || line.startsWith('@')) {
        return false;
    }
    if (words >= 8) {
        return true;
    }
    const auto num = std::count_if(line.begin(), line.end(), [](QChar c) { return symbols.contains(c); });
    return num * 6 < line.size() && !codeRx.match(line).hasMatch();
}

static void append(LlmSpelling::Text &text, const QString &doc, int start, int end, bool fixed = false)
{
    for (int i = start; i < end; i++) {
        text.text += doc[i];
        text.pos += fixed ? -1 : i;
    }
}

// Lines that belong together are one text, as a sentence can go on in the next line
static void newLine(LlmSpelling::Text &text)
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

static QVector<LlmSpelling::Text> markdownTexts(const QString &doc, QSet<QString> *names)
{
    // Code, images, links, addresses and tags in a line
    static const QRegularExpression partRx("(`+)(.+?)\\1|!\\[[^\\]]*\\]\\([^)]*\\)|\\[([^\\]]*)\\]\\([^)]*\\)|https?://\\S+|<[^>]+>|\\*+");
    static const QRegularExpression fenceRx("^\\s*(```|~~~)");
    static const QRegularExpression startRx("^\\s*(#+|[-*+]|\\d+[.)]|[|>])\\s");
    QVector<LlmSpelling::Text> res(1);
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
                res.append(LlmSpelling::Text());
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
    res.removeIf([](const LlmSpelling::Text &t) {
        return !isText(t.text) || std::all_of(t.pos.begin(), t.pos.end(), [](int p) { return p < 0; });
    });
    return res;
}

QVector<LlmSpelling::Text> LlmSpelling::texts(const QString &doc, Type type, QSet<QString> *names)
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
    auto isAt = [&](int pos, QLatin1String what) { return QStringView(doc).mid(pos).startsWith(what); };
    auto newLineAt = [&](int pos) {
        line++;
        lineStart = pos + 1;
    };
    while (i < size) {
        const QChar c = doc[i];
        if (c == '\n') {
            newLineAt(i++);
        } else if (type == LispBM && c == '@' && isAt(i, QLatin1String("@VESC_C_BEGIN"))) {
            isC = true;
            i += 13;
        } else if (type == LispBM && c == '@' && isAt(i, QLatin1String("@VESC_C_END"))) {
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
        } else if (!isC && c == '\\' && isAt(i + 1, QLatin1String("#"))) {
            i += 3; // A character, such as \#;
        } else if (isC ? isAt(i, QLatin1String("//")) : c == ';') {
            addNames(names, doc.mid(codeStart, i - codeStart));
            int end = doc.indexOf('\n', i);
            end = end < 0 ? size : end;
            add(i, end);
            i = codeStart = end;
        } else if (isC && isAt(i, QLatin1String("/*"))) {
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

QString LlmSpelling::systemMessage()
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

QString LlmSpelling::userMessage(const QVector<Text> &texts)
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

namespace {
struct Correction {
    int text;
    QString wrong;
    QString right;
};
}

// The model writes some of its corrections in one line, such as 1: tset -> test, chekc -> check
static QVector<Correction> corrections(const QString &answer)
{
    static const QRegularExpression lineRx("^\\s*(\\d+)\\s*[:.]\\s*(.+)$");
    static const QRegularExpression arrowRx("->|→");
    static const QRegularExpression nextRx("[,;]\\s+(?=[^,;]*(->|→))");
    static const QRegularExpression pairRx("^\\s*(.+?)\\s*(?:->|→)\\s*(.+?)\\s*$");
    QVector<Correction> res;
    for (const auto &line: answer.split('\n')) {
        const auto m = lineRx.match(line);
        const QString all = m.captured(2);
        for (const auto &part: all.count(arrowRx) > 1 ? all.split(nextRx) : QStringList(all)) {
            const auto pair = pairRx.match(part);
            QString wrong = pair.captured(1), right = pair.captured(2);
            if (!pair.hasMatch()) {
                continue;
            }
            if (wrong.size() > 2 && right.size() > 2 && wrong.startsWith('"') && wrong.endsWith('"') &&
                    right.startsWith('"') && right.endsWith('"')) {
                wrong = wrong.mid(1, wrong.size() - 2);
                right = right.mid(1, right.size() - 2);
            }
            res.append({m.captured(1).toInt() - 1, wrong, right});
        }
    }
    return res;
}

QVector<LlmSpelling::Suggestion> LlmSpelling::suggestions(const QString &answer, const QVector<Text> &texts,
                                                          const QSet<QString> &names)
{
    static const QRegularExpression spaceRx("\\s+");
    QVector<Suggestion> res;

    for (const auto &[num, from, to]: corrections(answer)) {
        if (num < 0 || num >= texts.size()) {
            continue;
        }
        const Text &text = texts[num];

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
        const int index = num;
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
                    return s.text == index && s.start < end && start < s.end;
                });
                if (isWhole && isNew) {
                    res.append({index, start, end, other});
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

// ---------------------------------------------------------------------------------------------------------------
// The run
// ---------------------------------------------------------------------------------------------------------------

bool LlmSpelling::isBusy()
{
    return runningCheck || LlmClient::isAnyBusy();
}

void LlmSpelling::start(const QVector<Text> &texts, const QSet<QString> &names, bool onlyIfThere)
{
    stop();
    if (runningCheck) {
        runningCheck->end(Stopped);
    }
    if (LlmClient::isAnyBusy()) {
        emit done(Busy, QString());
        return;
    }
    if (onlyIfThere && !isThere && noModel.isValid() && noModel.elapsed() < kRetryTime) {
        emit done(Failed, QString());
        return;
    }

    mTexts = texts;
    mNames = names;
    mFirst = mNum = 0;
    runningCheck = this;
    client()->setStartsServer(!onlyIfThere);
    connect(client(), &LlmClient::token, this, [this](const QString &text) {
        mAnswer += text;
        if (mAnswer.size() > 3 * kMaxChars || (text.contains('\n') && isEnough())) {
            client()->abort();
            answer(mAnswer);
        }
    });
    connect(client(), &LlmClient::finished, this, [this](const QString &text, const QString &error) {
        if (!error.isEmpty() && (!client()->cutOff() || text.trimmed().isEmpty())) {
            isThere = false;
            noModel.start();
            end(Failed, error);
        } else {
            isThere = true;
            answer(text);
        }
    });
    connect(client(), &LlmClient::gaveWay, this, [this]() {
        end(GaveWay);
    });

    if (!onlyIfThere || isThere) {
        next();
        return;
    }
    // Nothing is sent before it is known that there is a model at the address
    connect(client(), &LlmClient::available, this, [this](const QString &name) {
        disconnect(client(), &LlmClient::available, this, nullptr);
        if (name.isEmpty()) {
            noModel.start();
            end(Failed);
        } else if (LlmClient::isAnyBusy()) {
            end(Busy);
        } else {
            next();
        }
    });
    client()->checkAvailable();
}

void LlmSpelling::stop()
{
    if (runningCheck == this) {
        client()->disconnect(this);
        client()->abort();
        runningCheck = nullptr;
        mTexts.clear();
        mNames.clear();
    }
}

bool LlmSpelling::isRunning() const
{
    return runningCheck == this;
}

int LlmSpelling::percent() const
{
    return mTexts.isEmpty() ? 100 : int(100 * mFirst / mTexts.size());
}

// Asks about the next texts
void LlmSpelling::next()
{
    mFirst += mNum;
    mNum = 0;
    if (mFirst >= mTexts.size()) {
        end(Finished);
        return;
    }

    emit progress(percent());
    int size = 0;
    do {
        size += mTexts[mFirst + mNum].text.size();
        mNum++;
    } while (mFirst + mNum < mTexts.size() && size + mTexts[mFirst + mNum].text.size() < kMaxChars);
    mAnswer.clear();
    client()->chat({QJsonObject({{"role", "system"}, {"content", systemMessage()}}),
                    QJsonObject({{"role", "user"}, {"content", userMessage(mTexts.mid(mFirst, mNum))}})}, 0.0);
}

// When there are no mistakes left to tell, a model can go on with words that are right, with the example or with thinking
bool LlmSpelling::isEnough() const
{
    auto lines = mAnswer.split('\n');
    lines.removeLast();
    lines.removeAll(QString());
    const auto asked = mTexts.mid(mFirst, mNum);
    return std::count_if(lines.begin(), lines.end(), [&](const QString &line) {
        return suggestions(line, asked, mNames).isEmpty();
    }) > 3;
}

void LlmSpelling::answer(const QString &text)
{
    auto found = suggestions(text, mTexts.mid(mFirst, mNum), mNames);
    for (auto &f: found) {
        f.text += mFirst;
    }
    emit answered(mFirst, mNum, found);
    // It can be stopped by what is done with the answer
    if (runningCheck == this) {
        next();
    }
}

void LlmSpelling::end(Result result, const QString &error)
{
    stop();
    emit done(result, error);
}
