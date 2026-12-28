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

#include "lisppart.h"
#include "lispparser.h"
#include "ctolisp.h"
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <climits>
#include <functional>

using namespace LispParser;

namespace {

bool isFunction(const Node &n)
{
    const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
    return (h == "defun" || h == "defunret") && n.kids.size() > 2 && !symbolAt(n, 1).isEmpty();
}

// The file with spaces in place of its C blocks, which are not LispBM. All else stays at its place.
QString withoutC(QString file)
{
    static const QRegularExpression rx("(?ms)^[ \\t]*@VESC_C_BEGIN\\b.*?(@VESC_C_END\\b|\\z)");
    auto it = rx.globalMatch(file);
    while (it.hasNext()) {
        const auto m = it.next();
        for (auto i = m.capturedStart(); i < m.capturedEnd(); i++) {
            if (file.at(i) != '\n') {
                file[i] = ' ';
            }
        }
    }
    return file;
}

// If a function with one of the names is called anywhere in n
bool calls(const Node &n, const QSet<QString> &names)
{
    return (n.type == Node::List && names.contains(symbolAt(n, 0))) ||
            std::any_of(n.kids.begin(), n.kids.end(), [&names](const Node &k) { return calls(k, names); });
}

// What the expressions of a part of the code are. The bindings of a let and the clauses of a cond or match look like
// expressions, but only have some.
enum Kind { Expression, Bindings, Clause, Pattern, Other };

Kind kidKind(const Node &n, Kind kind, int ind)
{
    const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
    if (kind == Bindings) {
        // As in ((a 1) (b 2)), where each of them is like a clause that starts with a name
        return Pattern;
    } else if (kind == Pattern) {
        return ind > 0 ? Expression : Other;
    } else if (kind == Clause || n.type == Node::Block) {
        return Expression;
    } else if (kind == Other || n.type != Node::List || h == "import" || h == "defmacro" || h == "macro") {
        return Other;
    } else if (h == "defun" || h == "defunret") {
        return ind > 2 ? Expression : Other;
    } else if (h == "fn" || h == "lambda" || h == "var" || h == "def" || h == "define" || h == "setq" || h == "looprange" ||
               h == "loopforeach" || h == "loopfor") {
        return ind > 1 ? Expression : Other;
    } else if (h == "let" || h == "loop") {
        return ind == 1 ? Bindings : (ind > 1 ? Expression : Other);
    } else if (h == "cond") {
        return Clause;
    } else if (h == "match" || h == "recv-to") {
        return ind == 1 ? Expression : Pattern;
    } else if (h == "recv") {
        return Pattern;
    }
    return ind > 0 || n.kids.first().type == Node::List ? Expression : Other;
}

// The arguments for a call of a function: the numbers and texts of a call in the file, and else what its names
// say. What the values are is up to the user.
QStringList exampleArguments(const QString &file, const QVector<Node> &forms, const Node &function)
{
    const QString name = symbolAt(function, 1);
    const auto &params = function.kids.at(2).kids;
    QStringList res;
    for (const auto &p: params) {
        static const QRegularExpression whole("^(i|n|k|id|ind|idx|len|num|pin|ch|cnt|count|size|addr)$|-(id|ind|len|num|pin)$");
        static const QRegularExpression bytes("buf|data|frame|bytes|arr");
        static const QRegularExpression list("^l(st|ist)?$|list|points");
        static const QRegularExpression text("str|text|msg|name");
        res.append(p.text.contains(whole) ? "1" : p.text.contains(bytes) ? "[1 2 3 4 5 6 7 8]" :
                   p.text.contains(list) ? "(list 1 2 3)" : p.text.contains(text) ? "\"text\"" : "1.0");
    }

    const Node *call = nullptr;
    std::function<void(const Node&)> find = [&](const Node &n) {
        if (!call && n.type == Node::List && symbolAt(n, 0) == name && n.kids.size() == params.size() + 1) {
            call = &n;
        }
        for (const auto &k: n.kids) {
            find(k);
        }
    };
    for (const auto &f: forms) {
        find(f);
    }
    for (int i = 0; call && i < res.size(); i++) {
        const Node &k = call->kids.at(i + 1);
        if (k.type == Node::Atom || k.type == Node::Quote) {
            res[i] = textOf(file, k);
        }
    }
    return res;
}

} // namespace

LispPart LispPart::at(const QString &fileIn, int selStart, int selEnd)
{
    LispPart res;
    const QString file = withoutC(fileIn);

    if (selStart != selEnd) {
        const QString text = file.mid(selStart, selEnd - selStart);
        const auto forms = formsOf(text);
        if (forms.isEmpty()) {
            return res;
        }
        res.start = selStart + forms.first().start;
        res.end = selStart + forms.last().end;
        res.setupEnd = res.start;
        if (forms.size() > 1) {
            // A comment can be last in the selection
            res.code = "{" + text + "\n}";
            return res;
        } else if (!isFunction(forms.first())) {
            res.code = textOf(text, forms.first());
            return res;
        }
        // A function that is selected as a whole is the same as the cursor behind it
        selEnd = res.end;
    }

    const auto forms = formsOf(file);
    const int pos = selEnd;
    const auto top = std::find_if(forms.begin(), forms.end(), [pos](const Node &f) {
        return f.start <= pos && pos <= f.end; });
    if (top == forms.end()) {
        return res;
    }

    // From the expression at the top level to the smallest one at the place
    struct Step {
        const Node *node;
        Kind kind;
        QSet<QString> patterns; // The names that the clauses of match and recv around it give
    };
    QVector<Step> path = {{&*top, Expression, {}}};
    forever {
        const Node &n = *path.last().node;
        int ind = 0;
        while (ind < n.kids.size() && !(n.kids.at(ind).start <= pos && pos <= n.kids.at(ind).end)) {
            ind++;
        }
        if (n.type == Node::Quote || ind == n.kids.size()) {
            break;
        }
        const Kind kind = kidKind(n, path.last().kind, ind);
        QSet<QString> patterns = path.last().patterns;
        if (path.last().kind == Pattern) {
            bool nativeLib = false;
            collectNames(n.kids.first(), patterns, nativeLib);
        }
        path.append({&n.kids.at(ind), kind, patterns});
    }

    QVector<Binding> bindings;
    findBindings(*top, nullptr, bindings);
    std::function<bool(const Node&, const Node&, const Step&)> usesLocals = [&](const Node &n, const Node &part,
                                                                                const Step &step) {
        if (n.type == Node::Symbol) {
            return step.patterns.contains(n.text) || std::any_of(bindings.begin(), bindings.end(), [&](const Binding &b) {
                const bool local = b.from != 0 || b.to != INT_MAX;
                return local && b.name == n.text && b.from <= n.start && n.start < b.to &&
                        (b.start < part.start || b.start >= part.end); });
        }
        return std::any_of(n.kids.begin(), n.kids.end(), [&](const Node &k) { return usesLocals(k, part, step); });
    };

    for (int i = path.size() - 1; i >= 0; i--) {
        const Node *n = path.at(i).node;
        if (path.at(i).kind != Expression || (n->type != Node::List && n->type != Node::Block) || n->kids.isEmpty()) {
            continue;
        }

        // The body of a function without parameters is the same as a call of it
        if (i > 0 && n->type == Node::Block && isFunction(*path.at(i - 1).node) &&
                path.at(i - 1).node->kids.at(2).kids.isEmpty()) {
            continue;
        }

        const QString h = n->type == Node::List ? symbolAt(*n, 0) : QString();
        if (isFunction(*n)) {
            // A function inside of another one only exists there
            if (i == 0) {
                const QStringList args = exampleArguments(file, forms, *n);
                res.start = n->start;
                res.end = n->end;
                res.code = "(" + (QStringList({symbolAt(*n, 1)}) + args).join(' ') + ")";
                res.example = !args.isEmpty();
                res.setupEnd = INT_MAX;
            }
            return res;
        }

        // Of what gives a variable a value it is the value that is of interest
        if ((h == "def" || h == "define" || h == "var" || h == "setq") && n->kids.size() == 3) {
            n = &n->kids.at(2);
        }
        // Those that do nothing on their own, or that only work at the place where they are
        static const QSet<QString> alone = {"def", "define", "var", "defmacro", "import", "read-eval-program", "break", "return",
                                            "sleep", "yield", "recv", "recv-to", "exit-ok", "exit-error", "fn", "lambda"};
        if ((n->type != Node::List && n->type != Node::Block) || n->kids.isEmpty() || alone.contains(symbolAt(*n, 0)) ||
                usesLocals(*n, *n, path.at(i))) {
            continue;
        }

        res.start = n->start;
        res.end = n->end;
        res.code = textOf(file, *n);
        res.setupEnd = isFunction(*top) ? INT_MAX : top->start;
        return res;
    }

    return res;
}

QString LispPart::setup(const QString &file, int end)
{
    static const QSet<QString> definitions = {"def", "define", "defun", "defunret", "defmacro", "import",
                                              "read-eval-program", "load-native-lib"};
    static const QSet<QString> threads = {"spawn", "spawn-trap", "loopwhile-thd"};
    static const QSet<QString> others = {"loopwhile", "looprange", "loopforeach", "loopfor", "loop", "sleep", "yield",
                                         "print", "puts", "recv", "recv-to", "if", "cond", "match", "let", "progn", "atomic",
                                         "trap", "wait", "reboot", "exit-ok", "exit-error"};
    // C blocks run as the LispBM that they become
    const auto expanded = CToLisp::expandBlocks(file);
    QString res = expanded.error.isEmpty() ? expanded.lisp : file;
    const auto forms = formsOf(res);
    if (forms.isEmpty()) {
        return QString();
    }
    QSet<QString> functions;
    for (const auto &f: forms) {
        if (isFunction(f)) {
            functions.insert(symbolAt(f, 1));
        }
    }

    for (const auto &f: forms) {
        const QString h = f.type == Node::List ? symbolAt(f, 0) : QString();
        const bool starts = !isFunction(f) && h != "defmacro" && calls(f, threads);
        // Not the functions of the file, as those can be anything, such as the main loop
        const bool prepares = !h.isEmpty() && f.end <= end && !others.contains(h) && !functions.contains(h);
        if (starts || !(definitions.contains(h) || prepares)) {
            for (int i = f.start; i < f.end; i++) {
                if (res.at(i) != '\n') {
                    res[i] = ' ';
                }
            }
        }
    }
    return res;
}
