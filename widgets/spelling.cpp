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

#include "spelling.h"
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSettings>

Spelling::Mode Spelling::mode()
{
    return Mode(qBound(int(NoCheck), QSettings().value("scripting/spelling", WithModel).toInt(), int(WithModel)));
}

void Spelling::setMode(Mode mode)
{
    QSettings().setValue("scripting/spelling", mode);
}

void Spelling::start(const QVector<Text> &texts, const QSet<QString> &names, bool byUser)
{
    Q_UNUSED(byUser)
    stop();
    mRunning = true;
    emit answered(0, texts.size(), mistakes(texts, names));
    // It can be stopped by what is done with the answer
    if (mRunning) {
        mRunning = false;
        emit done();
    }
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

static void append(Spelling::Text &text, const QString &doc, int start, int end, bool fixed = false)
{
    for (int i = start; i < end; i++) {
        text.text += doc[i];
        text.pos += fixed ? -1 : i;
    }
}

// Lines that belong together are one text, as a sentence can go on in the next line
static void newLine(Spelling::Text &text)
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

static QVector<Spelling::Text> markdownTexts(const QString &doc, QSet<QString> *names)
{
    // Code, images, links, addresses and tags in a line
    static const QRegularExpression partRx("(`+)(.+?)\\1|!\\[[^\\]]*\\]\\([^)]*\\)|\\[([^\\]]*)\\]\\([^)]*\\)|https?://\\S+|<[^>]+>|\\*+");
    static const QRegularExpression fenceRx("^\\s*(```|~~~)");
    static const QRegularExpression startRx("^\\s*(#+|[-*+]|\\d+[.)]|[|>])\\s");
    QVector<Spelling::Text> res(1);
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
                res.append(Spelling::Text());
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
    res.removeIf([](const Spelling::Text &t) {
        return !isText(t.text) || std::all_of(t.pos.begin(), t.pos.end(), [](int p) { return p < 0; });
    });
    return res;
}

QVector<Spelling::Text> Spelling::texts(const QString &doc, Type type, QSet<QString> *names)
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
// The dictionary
// ---------------------------------------------------------------------------------------------------------------

namespace {
// The words of res/spelling, in lowercase. They are only read when something is checked.
class Dictionary
{
public:
    Dictionary()
    {
        QFile words(":/spelling/words.txt"), common(":/spelling/vesc.txt");
        if (words.open(QIODevice::ReadOnly) && common.open(QIODevice::ReadOnly)) {
            mWords = words.readAll();
            for (const auto &w: common.readAll().split('\n')) {
                mCommon.insert(w, mCommon.size());
            }
        }
    }

    bool isWord(const QByteArray &word) const { return mCommon.contains(word) || isInWords(word); }
    // Also a form that is made from another word, such as plurals, reconnect and waveform
    bool isForm(const QByteArray &word) const;
    // The word that was most likely meant, or nothing when there is none that is nearly the same
    QByteArray nearest(const QByteArray &word) const;

private:
    // One in each line and sorted, which takes much less memory than a set
    QByteArray mWords;
    // Those of the texts about VESC, with the place in the order of how common they are
    QHash<QByteArray, int> mCommon;

    bool isInWords(const QByteArray &word) const;
};
}

bool Dictionary::isInWords(const QByteArray &word) const
{
    qsizetype from = 0, to = mWords.size();
    while (from < to) {
        const qsizetype middle = (from + to) / 2;
        const qsizetype start = middle > 0 ? mWords.lastIndexOf('\n', middle - 1) + 1 : 0;
        const qsizetype end = mWords.indexOf('\n', start);
        const int order = QByteArrayView(mWords).sliced(start, end - start).compare(word);
        if (order == 0) {
            return true;
        }
        if (order < 0) {
            from = end + 1;
        } else {
            to = start;
        }
    }
    return false;
}

bool Dictionary::isForm(const QByteArray &word) const
{
    if (word.endsWith("'s") && isWord(word.chopped(2))) {
        return true;
    }
    if (word.size() > 4 && word.endsWith('s') && isWord(word.chopped(1))) {
        return true;
    }
    for (const char *prefix: {"un", "re", "pre", "non", "sub", "de", "over", "under", "auto", "multi", "micro", "inter"}) {
        const QByteArray rest = word.startsWith(prefix) ? word.mid(qstrlen(prefix)) : QByteArray();
        if (rest.size() > 4 && isWord(rest)) {
            return true;
        }
    }
    for (int i = 4; i <= word.size() - 4; i++) {
        if (isWord(word.left(i)) && isWord(word.mid(i))) {
            return true;
        }
    }
    return false;
}

// With one letter more, less or different, or with two letters swapped
QByteArray Dictionary::nearest(const QByteArray &word) const
{
    QByteArray best;
    int bestPlace = INT_MAX;
    auto look = [&](const QByteArray &other) {
        // The first letter is seldom wrong. Those that are as good as others were looked at in the order of how likely
        // the mistake is.
        const int place = mCommon.value(other, mCommon.size()) + (other.at(0) == word.at(0) ? 0 : 3000);
        if (other.size() > 2 && place < bestPlace && other != word && isWord(other)) {
            best = other;
            bestPlace = place;
        }
    };

    for (int i = 0; i + 1 < word.size(); i++) {
        QByteArray other = word;
        std::swap(other[i], other[i + 1]);
        look(other);
    }
    if (word.size() < 4) {
        // Nearly all short words are like another one, so this is only for those such as teh
        return bestPlace < 200 ? best : QByteArray();
    }
    for (int i = 0; i < word.size(); i++) {
        look(QByteArray(word).remove(i, 1));
    }
    for (int i = 0; i <= word.size(); i++) {
        for (char c = 'a'; c <= 'z'; c++) {
            look(QByteArray(word).insert(i, c));
        }
    }
    for (int i = 0; i < word.size(); i++) {
        for (char c = 'a'; c <= 'z'; c++) {
            QByteArray other = word;
            other[i] = c;
            look(other);
        }
    }
    return best;
}

QVector<Spelling::Suggestion> Spelling::mistakes(const QVector<Text> &texts, const QSet<QString> &names)
{
    // Not a part of a name, a path, an address or a number with a unit
    static const QRegularExpression wordRx("(?<![\\w.@/\\\\'&#%$-])[A-Za-z][a-z']*[a-z](?![\\w/\\\\@]|[.:-]\\w|\\()",
                                           QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression twiceRx("(?<![\\w-])([A-Za-z][a-z]+)\\s+\\1(?![\\w-])");
    static const QRegularExpression startRx("[.!?:]\\s+$");
    static const Dictionary dictionary;

    QVector<Suggestion> res;
    for (int i = 0; i < texts.size(); i++) {
        const Text &text = texts[i];
        QVector<Suggestion> found;
        auto add = [&](int start, int end, const QString &right) {
            // Not over two lines, and not in what stays as it is
            const int from = text.pos[start], to = text.pos[end - 1] + 1;
            if (from >= 0 && to - from == end - start && !text.pos.mid(start, end - start).contains(-1)) {
                found.append({i, from, to, right});
            }
        };

        int num = 0;
        QVector<QRegularExpressionMatch> unknown;
        for (const auto &m: wordRx.globalMatch(text.text)) {
            const QString word = m.captured();
            const QByteArray lower = word.toLower().toLatin1();
            num++;
            // No word is longer than 30 letters, and to look for similar ones takes too long then
            if (lower.size() >= 3 && lower.size() <= 30 && !dictionary.isWord(lower) && !dictionary.isForm(lower) &&
                    !names.contains(word)) {
                unknown.append(m);
            }
        }
        if (unknown.size() >= 3 && unknown.size() * 3 > num) {
            continue; // Another language
        }
        for (const auto &m: std::as_const(unknown)) {
            // With a capital letter in a sentence it is a name
            const QString word = m.captured(), before = text.text.mid(qMax(0, m.capturedStart() - 10), qMin(10, m.capturedStart()));
            const bool isCapital = word.at(0).isUpper();
            if (isCapital && !before.isEmpty() && !startRx.match(before).hasMatch()) {
                continue;
            }
            QString right = QString::fromLatin1(dictionary.nearest(word.toLower().toLatin1()));
            if (!right.isEmpty()) {
                if (isCapital) {
                    right[0] = right.at(0).toUpper();
                }
                add(m.capturedStart(), m.capturedEnd(), right);
            }
        }
        for (const auto &m: twiceRx.globalMatch(text.text)) {
            const QString word = m.captured(1);
            if (word != "that" && word != "had" && dictionary.isWord(word.toLower().toLatin1())) {
                add(m.capturedStart(), m.capturedEnd(), word);
            }
        }
        res += found;
    }
    return res;
}
