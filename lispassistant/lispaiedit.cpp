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

#include "lispaiedit.h"
#include "lispindex.h"
#include "lispparser.h"
#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QVector>
#include <algorithm>
#include <functional>

using namespace LispParser;

namespace {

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

// The start of the line, or of the comment above it that belongs to it
int withComment(const QString &file, int pos)
{
    pos = lineStart(file, pos);
    while (pos > 0) {
        const int prev = lineStart(file, pos - 1);
        if (!file.mid(prev, pos - prev).trimmed().startsWith(';')) {
            break;
        }
        pos = prev;
    }
    return pos;
}

// The text of the line, without the spaces around it
QString lineAt(const QString &file, int pos)
{
    const int start = lineStart(file, pos);
    return file.mid(start, lineEnd(file, pos) - start).trimmed();
}

// If there is a comment after the last expression
bool endsWithComment(const QString &code)
{
    const auto forms = formsOf(code);
    return code.mid(forms.isEmpty() ? 0 : forms.last().end).trimmed().startsWith(';');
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

} // namespace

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

LispAiEdit::Place LispAiEdit::place(const QString &code) const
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
            res.pos = res.to = withComment(file, f.start);
            res.where = Place::Above;
            res.note = QObject::tr("above the main loop at line %1, as code below it never runs").arg(f.line);
            return res;
        }
    }

    // Code at the top level that uses something further down when it runs goes below that
    const bool inside = std::any_of(forms.begin(), forms.end(), [&](const Node &f) {
        return f.start < pos && pos < f.end;
    });
    const auto codeForms = formsOf(code);
    if (!inside && std::any_of(codeForms.begin(), codeForms.end(), [](const Node &c) {
                                   return symbolAt(c, 0) != "defun"; })) {
        const QStringList used = LispIndex::symbols(code);
        for (const auto &f: forms) {
            if (isEndless(f)) {
                break;
            }
            const QString name = definedName(f);
            if (f.start >= pos && !name.isEmpty() && used.contains(name.toLower())) {
                res.where = Place::Below;
                res.pos = res.to = lineEnd(file, f.end);
                res.note = QObject::tr("below %1 at line %2, which it uses").arg(name).arg(f.line);
            }
        }
        if (res.where == Place::Below) {
            return res;
        }
    }

    // A comment of several lines at the top level is not split. One with code right below it belongs to that.
    const auto isComment = [this](int pos) { return pos < file.size() && lineAt(file, pos).startsWith(';'); };
    int below = lineEnd(file, pos) + 1;
    if (!inside && isComment(pos) && isComment(below)) {
        const int line = file.left(withComment(file, pos)).count('\n') + 1;
        while (isComment(below)) {
            below = lineEnd(file, below) + 1;
        }
        const bool alone = below >= file.size() || lineAt(file, below).isEmpty();
        res.where = alone ? Place::Below : Place::Above;
        res.pos = res.to = alone ? qMin(lineEnd(file, qMin(below, int(file.size()))), int(file.size())) : withComment(file, pos);
        res.note = alone ? QObject::tr("below the comment at line %1").arg(line) :
                           QObject::tr("above the comment at line %1").arg(line);
        return res;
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
        int before = -1; // An expression of the file whose new version uses it, so it has to be above that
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
        // A loop is the new version of the one that calls what the file has to do without, whatever else is new in it
        for (int k = 0; k < forms.size() && best < 0 && name.isEmpty() && !hasSelection() && isEndless(c, true); k++) {
            const QStringList used = LispIndex::symbols(textOf(file, forms.at(k)));
            if (!replaced.contains(k) && isEndless(forms.at(k), true) &&
                    std::any_of(without.begin(), without.end(), [&](const QString &w) { return used.contains(w); })) {
                best = k;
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

    // The place can be further down than what is replaced. A new definition that the new version of an expression or
    // another definition above that uses goes above it then, as it would come too late at the place.
    for (int i = pieces.size() - 1; i >= 0; i--) {
        const QString name = definedName(codeForms.at(i));
        if (pieces.at(i).replaces >= 0 || name.isEmpty()) {
            continue;
        }
        const int goesTo = pieces.at(i).aboveConst ? constStart : codePos;
        for (int k = 0; k < pieces.size(); k++) {
            const int form = pieces.at(k).drop ? -1 : qMax(pieces.at(k).replaces, pieces.at(k).before);
            if (k != i && form >= 0 && forms.at(form).start < goesTo &&
                    (pieces.at(i).before < 0 || form < pieces.at(i).before) &&
                    LispIndex::symbols(pieces.at(k).text).contains(name.toLower())) {
                pieces[i].before = form;
            }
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
    QMap<int, Part> before; // For the expressions that it goes above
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
            const int s = lineStart(file, f.start);
            if (p.text.startsWith(';') && file.mid(s, f.start - s).trimmed().isEmpty()) {
                const int first = withComment(file, f.start);
                part.from = first < s ? first : f.start;
            }
            if (!p.text.endsWith(')') && file.mid(f.end, lineEnd(file, f.end) - f.end).trimmed().startsWith(';')) {
                part.to = lineEnd(file, f.end);
            }
            res.append(part);
            QString name = definedName(f);
            notes.append(name.isEmpty() ? QObject::tr("replaces the %1 at line %2").arg(symbolAt(f, 0)).arg(f.line) :
                                          QObject::tr("replaces %1 at line %2").arg(name).arg(f.line));
        } else if (p.before >= 0) {
            const int pos = withComment(file, forms.at(p.before).start);
            if (!before.contains(p.before)) {
                before.insert(p.before, {pos, pos, QString(), p.line});
                notes.append(QObject::tr("new definitions above line %1, which uses them").arg(file.left(pos).count('\n') + 1));
            }
            before[p.before].text += p.text + (p.text.contains('\n') ? "\n\n" : "\n");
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

    res.append(before.values());

    if (!above.isEmpty()) {
        int pos = withComment(file, forms.at(around).start);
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
            // The indentation of the line stays before the first line. A comment at the end takes the place of the one
            // in the line, and other code after it goes on a line of its own.
            QString text = indented(rest, indentOf(file, from), false);
            const QString after = file.mid(to, lineEnd(file, to) - to).trimmed();
            const bool comment = !after.isEmpty() && endsWithComment(rest);
            if (comment && !after.startsWith(';')) {
                text += "\n" + QString(indentOf(file, from), ' ');
            }
            res.append({from, comment && after.startsWith(';') ? lineEnd(file, to) : to, text, restLine});
            notes.append(QObject::tr("replaces the selected code"));
        } else {
            auto p = place(rest);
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
    const auto used = LispIndex::symbols(selection());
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

QList<LispCheck::Issue> LispAiEdit::problems(const QString &context, const QString &platform, const QString &firmware,
                                               QStringList *outside) const
{
    static const QRegularExpression unknown("`([^`]+)` is (?:used but is not defined in the code or the documentation|not a "
                                            "LispBM or VESC function and it is not defined in the code)");
    static const QRegularExpression similar("Similar functions that exist: \\(?([^ ,.()]+)");
    const int first = hasSelection() ? line() : 0;
    const int last = hasSelection() ? first + selection().count('\n') : INT_MAX;

    QList<LispCheck::Issue> res;
    for (const auto &i: LispCheck::check(file, context, platform, firmware)) {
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
    QStringList wanted = LispIndex::symbols(selection() + " " + enclosing() + " " + QString(request).remove('.'));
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
