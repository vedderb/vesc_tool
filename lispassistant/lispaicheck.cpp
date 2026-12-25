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

#include "lispaicheck.h"
#include "codeloader.h"
#include "lispbytecode.h"
#include "ctolisp.h"
#include "lispaiindex.h"
#include "lispaiparser.h"
#include "lispairecipes.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QVector>
#include <algorithm>
#include <functional>

using namespace LispAiParser;
using namespace LispAiRecipes;

namespace {

// The index of the first expression of the body in forms that only run one expression there, or 0
int bodyIndex(const Node &n)
{
    static const QHash<QString, int> forms = {
        {"defun", 3}, {"fn", 2}, {"lambda", 2}, {"let", 2}, {"loopwhile", 2}, {"loopwhile-thd", 3},
        {"looprange", 4}, {"loopforeach", 3}, {"loopfor", 5}};
    return n.type == Node::List && !n.kids.isEmpty() && n.kids.first().type == Node::Symbol ?
                forms.value(n.kids.first().text) : 0;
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
                     LispAiIndex::compareVersions(firmware, f->firmware) >= 0);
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

        if (!firmware.isEmpty() && !f->firmware.isEmpty() && LispAiIndex::compareVersions(firmware, f->firmware) < 0) {
            issue(head.line, "firmware " + name,
                  QString("Line %1: `%2` needs firmware %3, but the device has firmware %4.")
                  .arg(head.line).arg(name, f->firmware, firmware), true);
        }

        // Only simple signatures: optional arguments start with opt, and those that only VESC Express has with express
        if (!f->signature.isEmpty()) {
            static const QRegularExpression special("[\\[\\]|.&]|rest");
            QStringList params = f->signature.mid(1, f->signature.size() - 2).split(' ', Qt::SkipEmptyParts).mid(1);
            // Arguments after ... or a rest marker are not counted
            bool variadic = false;
            int required = 0;
            for (const auto &p: params) {
                if (special.match(p).hasMatch()) {
                    variadic = true;
                } else if (!variadic && !p.startsWith("opt") && (platform == "Express" || !p.startsWith("express"))) {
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
    std::function<bool(const Node&)> isTime = [&](const Node &n) {
        return (n.type == Node::Symbol && times.contains(n.text)) || (n.type == Node::List && (symbolAt(n, 0) == "systime" ||
                (symbolAt(n, 0) == "to-float" && n.kids.size() == 2 && isTime(n.kids.at(1)))));
    };
    auto isTimeDiff = [&](const Node &n) {
        const Node &d = n.type == Node::List && n.kids.size() == 2 && symbolAt(n, 0) == "to-float" ? n.kids.at(1) : n;
        return d.type == Node::List && d.kids.size() == 3 && symbolAt(d, 0) == "-" && isTime(d.kids.at(1)) && isTime(d.kids.at(2));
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
                    if (isTimeDiff(d) && num.type == Node::Atom && isNum && limit > 0.0 && limit < 100.0) {
                        c.issue(n.line, "ticks " + QString::number(n.start),
                                QString("Line %1: `%2` is in the ticks of systime and not in seconds. "
                                        "Use `(secs-since start)`, where start is the earlier time from `(systime)`.")
                                .arg(n.line).arg(textOf(code, d).simplified()), true);
                    }
                }
            }
            // The same as if it was in microseconds, which it is on no device
            if (h == "/" && n.kids.size() == 3 && (isTime(a) || isTimeDiff(a)) && n.kids.at(2).text.toDouble() >= 1.0e5) {
                c.issue(n.line, "ticks " + QString::number(n.start),
                        QString("Line %1: `%2` is not in microseconds. Use `(secs-since start)`, which is in seconds, where "
                                "start is from `(systime)` once before the loop.")
                        .arg(n.line).arg(textOf(code, a).simplified()), true);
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
            if (h == "secs-since" && symbolAt(a, 0) == "systime") {
                c.issue(n.line, "since now " + QString::number(n.start),
                        QString("Line %1: `(secs-since (systime))` is the time since now, which is always 0. Set a "
                                "variable to `(systime)` once before the loop, and give that to `secs-since`.")
                        .arg(n.line), true);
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

} // namespace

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
