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

#include "lispaifix.h"
#include "lispbytecode.h"
#include "lispindex.h"
#include "lispparser.h"
#include "lispairecipes.h"
#include <QHash>
#include <QMap>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QVector>
#include <algorithm>
#include <functional>

using namespace LispParser;
using namespace LispAiRecipes;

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

} // namespace

QString LispAiFix::fixBrackets(const QString &code)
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

QString LispAiFix::fixBodies(const QString &code, bool *sleeps)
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

QString LispAiFix::fixNames(const QString &code, const QString &platform, const QString &firmware, QStringList *renamed)
{
    const auto forms = hasCBlock(code) ? QVector<Node>() : Reader(code).readAll();
    QVector<Binding> bindings;
    for (const auto &f: forms) {
        findBindings(f, nullptr, bindings);
    }

    const QStringList used = LispIndex::symbols(code);
    QHash<QString, QString> names;
    QSet<QString> functions;
    QSet<int> places;
    for (const auto &b: bindings) {
        if (!LispIndex::instance().isReserved(b.name, platform, firmware) || b.name == "nil" || (b.function && b.guarded) || b.assigns) {
            continue;
        }
        places.insert(b.start);
        if (b.function) {
            functions.insert(b.name);
        }
        if (!names.contains(b.name)) {
            int num = 2;
            while (used.contains(b.name + QString::number(num)) ||
                   LispIndex::instance().isKnown(b.name + QString::number(num))) {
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

QString LispAiFix::fixCalls(const QString &code, const QString &context, QStringList *added, const QString &shown)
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
        collectNames(f, defined, native);
    }

    QMap<int, QPair<int, QString>> renames; // Start, length and the name that LispBM has
    QHash<QString, int> calls; // Name and number of arguments, -1 when they differ
    std::function<void(const Node&)> find = [&](const Node &n) {
        if (n.type == Node::Quote && n.text == "'") {
            return;
        }
        if (n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol) {
            const Node &h = n.kids.first();
            const QString other = LispIndex::otherName(h.text);
            if (!defined.contains(h.text) && !LispIndex::instance().isKnown(h.text)) {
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

QString LispAiFix::fixImports(const QString &code)
{
    // The import of a library and what loads it, such as (read-eval-program io-39p)
    QVector<Node> lines;
    QSet<QString> names;
    // What runs before all of them have run. A function that is only defined there can use the library later.
    QString before, skipped;
    for (const auto &f: hasCBlock(code) ? QVector<Node>() : Reader(code).readAll()) {
        const QString head = symbolAt(f, 0);
        const bool import = head == "import" && textOf(code, f).contains("/vesc_packages/lib_");
        if (import || (names.contains(symbolAt(f, 1)) && head != "def" && head != "setq")) {
            names.insert(symbolAt(f, import ? 2 : 1));
            lines.append(f);
            before += skipped;
            skipped.clear();
        } else if (head != "defun") {
            skipped += textOf(code, f) + "\n";
        }
    }
    if (before.isEmpty() || LispIndex::instance().libraryImports(before).isEmpty()) {
        return code;
    }

    QString imports, rest = code;
    for (int i = lines.size() - 1; i >= 0; i--) {
        imports.prepend(textOf(code, lines.at(i)) + "\n");
        const bool own = lines.at(i).end < code.size() && code.at(lines.at(i).end) == '\n';
        rest.remove(lines.at(i).start, lines.at(i).end - lines.at(i).start + (own ? 1 : 0));
    }
    return imports + "\n" + rest.trimmed() + "\n";
}

QString LispAiFix::fixDash(const QString &code, const QString &dash)
{
    const QStringList parts = LispAiRecipes::dashCode(dash);
    const auto symbols = LispIndex::symbols(code);
    QString add;
    if (symbols.contains("disp-render") && !symbols.contains("disp-reset") && !symbols.contains("disp-init")) {
        add = parts.value(0) + "\n\n";
    }
    if (symbols.contains("button-read") && !code.contains("(defun button-read")) {
        add += parts.value(1) + "\n\n";
    }
    int start = 0;
    for (const auto &f: add.isEmpty() ? QVector<Node>() : Reader(code).readAll()) {
        if (symbolAt(f, 0) == "import" || symbolAt(f, 0) == "read-eval-program") {
            const int end = code.indexOf('\n', f.end);
            start = end < 0 ? code.size() : end + 1;
        }
    }
    return add.isEmpty() ? code : code.left(start) + (start > 0 ? "\n" : "") + add + code.mid(start).trimmed();
}

QString LispAiFix::repairRequest(const QList<LispCheck::Issue> &issues)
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

QString LispAiFix::extractCode(const QString &answer, QString *raw)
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

QString LispAiFix::withCodeBlock(const QString &answer)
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
