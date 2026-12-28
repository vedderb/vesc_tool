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

#include "lispcheck.h"
#include "codeloader.h"
#include "lispbytecode.h"
#include "ctolisp.h"
#include "lispindex.h"
#include "lispparser.h"
#include "lisptrial.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QVector>
#include <algorithm>
#include <functional>

using namespace LispParser;

namespace {

// The names that code defines, and how many arguments its functions take with their forms. It is -1 for a name that is
// defined more than once or in another way, such as an extension.
struct Names {
    QSet<QString> defined;
    QHash<QString, int> params;
    QHash<QString, QString> forms;
    bool nativeLib = false;
    QSet<QString> macros;

    void add(const QVector<Node> &code);
    void add(const Names &other);
};

class Checker : public Names {
public:
    int inUnknown = 0; // Inside the arguments of something that can be a macro
    int inMacro = 0; // Inside those of one that is a macro
    int inConversion = 0; // Inside * or / with something that the code defines
    QSet<QString> inMacros; // The names there that are not found, which can be a part of a pattern
    QList<LispCheck::Issue> issues;
    // The names in lists of data, such as a list of settings, which the code can define with eval
    QSet<QString> listed;
    QString platform;
    QString firmware;
    const LispIndex &index = LispIndex::instance();
    QSet<QString> reported;

    void issue(int line, const QString &key, const QString &text, bool error, bool unknown = false, bool device = false) {
        if (reported.contains(key)) {
            return;
        }
        reported.insert(key);
        issues.append({line, text, error, unknown, device});
    }

    bool isBound(const QString &s) const {
        static const QSet<QString> constants = {"t", "nil", "true", "false", "_", "."};
        // Without the documentation nothing is known about the functions of the firmware
        return !index.hasDocs() || defined.contains(s) || listed.contains(s) || index.isKnown(s) ||
               LispTrial::functions().contains(s) || constants.contains(s) || s.startsWith('?') || s.startsWith('@') ||
               (nativeLib && s.startsWith("ext-"));
    }

    // Thousands of names, as in a text that is not LispBM, would take many seconds
    bool isManyNames() const {
        return reported.size() >= 100;
    }
    QString misspelled(const QString &name, const QSet<QString> &others) const {
        return isManyNames() ? QString() : index.misspelled(name, others);
    }

    // If a name that is not found is only something that a macro takes, as in (is-state x (paired . _))
    bool isPattern(const QString &name) {
        if (inMacro > 0 && !inMacros.contains(name) && !isMistake(name)) {
            inMacros.insert(name);
        }
        return inMacro > 0 && inMacros.contains(name);
    }

    // If a name that is not found is one that exists with a mistake in it, or one from another language
    bool isMistake(const QString &name) const {
        return !LispIndex::otherName(name).isEmpty() || !misspelled(name, defined).isEmpty() ||
               !misspelled(name, LispTrial::functions()).isEmpty();
    }

    QString suggestions(const QString &name) {
        if (isManyNames()) {
            return QString();
        }

        const QString own = misspelled(name, defined);
        if (defined.contains(own)) {
            return " Did you mean `" + own + "`?";
        }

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
            // The search for similar names takes too long to do it for each use of the name
            if (!isBound(n.text) && !reported.contains("var " + n.text) && !isPattern(n.text)) {
                issue(n.line, "var " + n.text,
                      QString("Line %1: `%2` is used but is not defined in the code or the documentation.")
                      .arg(n.line).arg(n.text) + (defined.contains(misspelled(n.text, defined)) ?
                                                      suggestions(n.text) : QString()), false, !isMistake(n.text));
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
                                            "can-recv-eid", "can2-recv-sid", "can2-recv-eid", "canmsg-recv",
                                            "esp-now-recv", "tcp-recv", "tcp-recv-to-char", "sleep-light"};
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
                QString other = head.text.endsWith('+') || head.text.endsWith('-') ? LispIndex::otherName(head.text) : QString();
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
        const bool macro = macros.contains(h);
        inUnknown += unknown ? 1 : 0;
        // By the size of the wheel or the pole pairs, and not only by a number, as from m to km
        const bool converts = (h == "*" || h == "/") && std::any_of(n.kids.begin() + 1, n.kids.end(), [](const Node &k) {
            return k.type == Node::Symbol || (k.type == Node::List && !k.kids.isEmpty() && k.kids.first().text != "canget-dist");
        });
        inMacro += macro ? 1 : 0;
        inConversion += converts ? 1 : 0;
        from(n, 1);
        inUnknown -= unknown ? 1 : 0;
        inMacro -= macro ? 1 : 0;
        inConversion -= converts ? 1 : 0;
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
            if (reported.contains("call " + name) || isPattern(name)) {
                return;
            }

            // The extensions of the BMS are not in the documentation
            issue(head.line, "call " + name,
                  QString("Line %1: `%2` is not a LispBM or VESC function and it is not defined in the code.%3")
                  .arg(head.line).arg(name, LispIndex::otherName(name).isEmpty() ? suggestions(name) :
                                            QString(" Use %1 instead.").arg(LispIndex::otherName(name))),
                  platform != "BMS", !isMistake(name));
            return;
        }

        auto f = index.function(name, platform);
        if (!f) {
            return;
        }

        // VESC Express does not have the motor and wheel settings, so its firmware gives the ERPM and the tachometer
        // value where the motor controller calculates the speed and the distance. An answer that shows them as km/h
        // on a display looks right and is not.
        if (platform == "Express" && (name == "canget-speed" || (name == "canget-dist" && !inConversion))) {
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
                  .arg(head.line).arg(name, f->platforms, platform, name == "set-servo" && platform == "Express" ?
                       " There a servo gets its pulses from `(pwm-start 50 0.075 channel pin 14)` once before the loop "
                       "and `(pwm-set-duty (/ ms 20.0) channel)`, as a period is 20 ms at 50 Hz." :
                       suggestions(name)), true, false, true);
        }

        if (!firmware.isEmpty() && !f->firmware.isEmpty() && LispIndex::compareVersions(firmware, f->firmware) < 0) {
            issue(head.line, "firmware " + name,
                  QString("Line %1: `%2` needs firmware %3, but the device has firmware %4.")
                  .arg(head.line).arg(name, f->firmware, firmware), true, false, true);
        }

        // A function that differs between the platforms can be any of them when the platform is not known, and break
        // does not need its argument.
        const bool other = platform.isEmpty() && index.function(name, "ESC") != index.function(name, "Express");
        if (!f->signature.isEmpty() && !other && name != "break") {
            // Only simple signatures: optional arguments start with opt, and those that only VESC Express has with express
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

// f for a node and all that is in it, from the outside in
template <typename F> void each(const Node &n, const F &f)
{
    f(n);
    for (const auto &k: n.kids) {
        each(k, f);
    }
}

// The same for what runs, which is not what is quoted
template <typename F> void eachRun(const Node &n, const F &f)
{
    if (n.type == Node::Quote) {
        return;
    }
    f(n);
    for (const auto &k: n.kids) {
        eachRun(k, f);
    }
}

// If a function with the name is called in n
bool has(const Node &n, const QString &name)
{
    return symbolAt(n, 0) == name ||
            std::any_of(n.kids.begin(), n.kids.end(), [&name](const Node &k) { return has(k, name); });
}

void Names::add(const QVector<Node> &code)
{
    for (const auto &f: code) {
        collectNames(f, defined, nativeLib);
        each(f, [this](const Node &n) {
            // As in (defmacro name (args) body) and (define name (macro (args) body))
            if (n.type == Node::List && (symbolAt(n, 0) == "defmacro" ||
                                         (n.kids.size() == 3 && symbolAt(n.kids.at(2), 0) == "macro"))) {
                macros.insert(symbolAt(n, 1));
            }
        });
        if (symbolAt(f, 0) == "defun" && f.kids.size() > 2 && f.kids.at(2).type == Node::List) {
            const QString name = symbolAt(f, 1);
            params.insert(name, params.contains(name) ? -1 : f.kids.at(2).kids.size());
            QStringList form = {name};
            for (const auto &k: f.kids.at(2).kids) {
                form.append(k.text);
            }
            forms.insert(name, "(" + form.join(' ') + ")");
        } else if (!definedName(f).isEmpty()) {
            params.insert(definedName(f), -1);
        }
    }
    defined.remove(QString());
}

void Names::add(const Names &other)
{
    defined.unite(other.defined);
    for (auto it = other.params.constBegin(); it != other.params.constEnd(); ++it) {
        params.insert(it.key(), params.contains(it.key()) ? -1 : it.value());
        forms.insert(it.key(), other.forms.value(it.key()));
    }
    nativeLib = nativeLib || other.nativeLib;
    macros.unite(other.macros);
}

// The names of the code around the one that is checked. While typing that is the same each time, and reading a large
// program takes longer than the rest of the check.
const Names &contextNames(const QString &context)
{
    static QString last;
    static Names names;
    if (context != last) {
        last = context;
        names = Names();
        names.add(Reader(context).readAll());
    }
    return names;
}

// If an expression can give something else than 0 and 1, such as a duty cycle. A variable has what the code sets it to
// anywhere, and a function of the code gives its last expression.
bool isLevel(const Node &n, const QVector<Node> &forms, int depth = 5)
{
    static const QSet<QString> calculates = {"+", "-", "*", "/", "to-i", "to-i32", "to-float", "to-double", "round"};
    static const QSet<QString> sets = {"var", "def", "setq", "define"};
    if (n.type == Node::Quote || n.type == Node::Array || depth == 0) {
        return false;
    }
    if (n.type == Node::Block) {
        return !n.kids.isEmpty() && isLevel(n.kids.last(), forms, depth);
    }

    bool isNum = false;
    const double value = n.text.toDouble(&isNum);
    if (n.kids.isEmpty() && isNum) {
        return value != 0.0 && value != 1.0;
    }

    const QString name = n.type == Node::List ? symbolAt(n, 0) : n.text;
    if (n.type == Node::List && (name == "if" || calculates.contains(name))) {
        return std::any_of(n.kids.begin() + qMin(name == "if" ? 2 : 1, int(n.kids.size())), n.kids.end(),
                           [&](const Node &k) { return isLevel(k, forms, depth); });
    }
    std::function<bool(const Node&)> given = [&](const Node &f) {
        if (f.type == Node::List && symbolAt(f, 1) == name && f.kids.size() > 2 &&
                (n.type == Node::List ? symbolAt(f, 0) == "defun" : sets.contains(symbolAt(f, 0))) &&
                isLevel(f.kids.last(), forms, depth - 1)) {
            return true;
        }
        return std::any_of(f.kids.begin(), f.kids.end(), given);
    };
    return !name.isEmpty() && std::any_of(forms.begin(), forms.end(), given);
}

// The mistakes that are not about a single name or the arguments of a call, which Checker looks at. There is a function
// for each kind. Those that get a node only look at that one, except when they call themselves for what is in it.
class Rules {
public:
    Rules(Checker &checker, const QString &code, const QString &context, const QVector<Node> &forms);
    // The order matters, as of two problems in the same line the first one that is found is shown first
    void check();

private:
    Checker &c;
    const QString &code;
    const QString &context;
    const QVector<Node> &forms;
    QVector<Binding> bindings;
    QHash<QString, int> changed; // The globals that setq changes, and in which line

    // What comes from the packages
    void font();
    void display();
    void packageFiles();
    void libraryInit();

    // Loops and variables
    void varPlaces(const Node &n, bool ok);
    void loops(const Node &n, bool in);
    void belowLoop();
    void neverSet();
    void overwritten();
    void reserved();
    void scopes();
    void flash();

    // Results that nothing uses
    bool isPure(const Node &n);
    void unused(const Node &n, bool used);

    // Mistakes that run, but never do what was meant
    QSet<QString> zeros; // The variables that start as 0
    QSet<QString> times; // Those that hold a time from systime, which counts ticks
    QSet<QString> diffs, noDiffs; // Those that get the difference of two times, and those that get something else
    QHash<QString, double> numbers; // Those that have one number all the time
    void findZeros();
    void findTimes();
    bool isTime(const Node &n);
    bool isTimeDiff(const Node &n);
    void ticks(const Node &n);
    void wrongArguments(const Node &n);
    void conditions(const Node &n);

    // Numbers, text and pins
    QHash<QString, qint64> whole; // The globals that have one whole number all the time
    void findWhole();
    void division(const Node &n);
    void textMerge(const Node &n);
    void messageAge(const Node &n);
    void gpioPin(const Node &n);
    void pwmPin(const Node &n);
    void connectorOutput(const Node &n);
};

Rules::Rules(Checker &checker, const QString &code, const QString &context, const QVector<Node> &forms) :
    c(checker), code(code), context(context), forms(forms)
{
    for (const auto &f: forms) {
        findBindings(f, nullptr, bindings);
    }
    for (const auto &f: forms) {
        each(f, [this](const Node &n) {
            if (n.type == Node::List && symbolAt(n, 0) == "setq" && !changed.contains(symbolAt(n, 1))) {
                changed.insert(symbolAt(n, 1), n.line);
            }
        });
    }
    changed.remove(QString());
    // Not what is also the name of a local variable, as then it is not known which of them is set
    for (const auto &b: bindings) {
        if (b.from != 0 || b.to != INT_MAX) {
            changed.remove(b.name);
        }
    }
}

void Rules::check()
{
    font();
    display();
    packageFiles();
    libraryInit();
    for (const auto &f: forms) {
        varPlaces(f, false);
    }
    for (const auto &f: forms) {
        loops(f, false);
    }

    findZeros();
    findTimes();
    for (const auto &f: forms) {
        eachRun(f, [this](const Node &n) {
            if (n.type == Node::List && n.kids.size() > 1) {
                ticks(n);
                wrongArguments(n);
                conditions(n);
            }
        });
    }

    neverSet();
    overwritten();
    reserved();
    scopes();
    for (const auto &f: forms) {
        // Nothing takes the value of a loop at the top level
        unused(f, !symbolAt(f, 0).startsWith("loop"));
    }
    flash();
    belowLoop();

    findWhole();
    for (const auto &f: forms) {
        eachRun(f, [this](const Node &n) {
            if (n.type == Node::List) {
                division(n);
                textMerge(n);
                messageAge(n);
                gpioPin(n);
                pwmPin(n);
                connectorOutput(n);
            }
        });
    }
}

// A number or a symbol as the font of a text, for which the code has to import a font
void Rules::font()
{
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
}

// A display that the code loads is not started without disp-reset
void Rules::display()
{
    static const QRegularExpression loadRx("\\((disp-load-[\\w-]+)");
    const auto load = loadRx.match(code);
    if (load.hasMatch() && !code.contains("(disp-reset") && !context.contains("(disp-reset")) {
        const int line = code.left(load.capturedStart()).count('\n') + 1;
        c.issue(line, "disp-reset", QString("Line %1: the display is not started. Call `(disp-reset)` once after `%2`.")
                .arg(line).arg(load.captured(1)), true);
    }
}

// A file that a package of VESC Tool does not have, such as a font in another size. The upload stops at it, and so does a
// trial run.
void Rules::packageFiles()
{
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
}

// A library among the packages that is used but never started
void Rules::libraryInit()
{
    const QString init = c.index.libraryInit(code, context);
    if (!init.isEmpty()) {
        c.issue(0, "init " + init,
                QString("The code uses a library without calling `%1`, which the library needs once at the start, "
                        "before its other functions. Its arguments are in the documentation of the library.").arg(init),
                true);
    }
}

// var only works in a block, with more expressions after it. ok is if n is in such a place.
void Rules::varPlaces(const Node &n, bool ok)
{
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
            varPlaces(n.kids.at(i), i < num - 1 || (ok && h != "atomic"));
        }
    } else if (h == "if") {
        for (int i = 1; i < num; i++) {
            varPlaces(n.kids.at(i), ok && i > 1);
        }
    } else if (h == "cond" || h == "match" || h == "recv" || h == "recv-to" || h == "let") {
        for (int i = 1; i < num; i++) {
            const Node &k = n.kids.at(i);
            if (h == "let" ? i == 1 : (k.type == Node::List && (h == "cond" || i > 1 || h == "recv"))) {
                for (const auto &kk: k.kids) {
                    // The bindings of let, or the parts of a clause
                    varPlaces(kk, ok && h != "let" && &kk != &k.kids.first());
                }
            } else {
                varPlaces(k, ok);
            }
        }
    } else if (h != "defmacro" && h != "macro") {
        for (const auto &k: n.kids) {
            varPlaces(k, false);
        }
    }
}

// An endless loop in an endless loop, which then never goes on, or that starts threads all the time
void Rules::loops(const Node &n, bool in)
{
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
                                 "continues. Put what it does directly in the outer loop, without a loop around it.")
                .arg(n.line), true);
    }
    // A loop that starts the PWM again each time and then sets its duty. With other values each time, or when it is
    // stopped in between, it can be meant.
    if (endless && has(n, "pwm-set-duty") && !has(n, "pwm-stop")) {
        for (const auto &k: n.kids.last().type == Node::Block ? n.kids.last().kids : n.kids) {
            if (symbolAt(k, 0) == "pwm-start" && std::all_of(k.kids.begin() + 1, k.kids.end(), [](const Node &a) {
                                                             return a.type == Node::Atom; })) {
                c.issue(k.line, "pwm-start " + QString::number(k.start),
                        QString("Line %1: `pwm-start` runs in every iteration of the loop, which sets the output "
                                "up again each time. Call it once before the loop, and only `pwm-set-duty` in the "
                                "loop.")
                        .arg(k.line), true);
            }
        }
    }
    for (const auto &k: n.kids) {
        // Something decides if and when it is started when it is in an if
        loops(k, (in || endless) && h != "if" && h != "cond" && h != "match" && h != "recv");
    }
}

// The variables that start as 0, except when another one with the same name in another function does not
void Rules::findZeros()
{
    QSet<QString> others;
    for (const auto &f: forms) {
        each(f, [&](const Node &n) {
            if (n.type == Node::List && n.kids.size() == 3 &&
                    (n.kids.first().text == "def" || n.kids.first().text == "define" || n.kids.first().text == "var")) {
                (n.kids.at(2).text == "0" ? zeros : others).insert(n.kids.at(1).text);
            }
        });
    }
    zeros.subtract(others);
}

// Another type of the same value
static bool isConversion(const Node &n)
{
    static const QSet<QString> functions = {"to-float", "to-double", "to-i", "to-u", "to-i32", "to-u32", "to-i64", "to-u64"};
    return n.kids.size() == 2 && functions.contains(symbolAt(n, 0));
}

bool Rules::isTime(const Node &n)
{
    return (n.type == Node::Symbol && times.contains(n.text)) || (n.type == Node::List && (symbolAt(n, 0) == "systime" ||
            (isConversion(n) && isTime(n.kids.at(1)))));
}

// The difference of two times, or a variable that only ever has one
bool Rules::isTimeDiff(const Node &n)
{
    if (n.type == Node::Symbol) {
        return diffs.contains(n.text) && !noDiffs.contains(n.text);
    }
    const Node &d = n.type == Node::List && isConversion(n) ? n.kids.at(1) : n;
    return d.type == Node::List && d.kids.size() == 3 && symbolAt(d, 0) == "-" && isTime(d.kids.at(1)) && isTime(d.kids.at(2));
}

void Rules::findTimes()
{
    // Twice, for those that get it from another variable
    for (int i = 0; i < 2; i++) {
        noDiffs.clear();
        for (const auto &f: forms) {
            each(f, [this](const Node &n) {
                const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
                const bool sets = n.kids.size() == 3 && (h == "def" || h == "define" || h == "var" || h == "setq");
                if (sets && isTime(n.kids.at(2))) {
                    times.insert(n.kids.at(1).text);
                } else if (sets) {
                    (isTimeDiff(n.kids.at(2)) ? diffs : noDiffs).insert(n.kids.at(1).text);
                }
            });
        }
    }
    times.remove(QString());

    // Limits that have a name
    QSet<QString> others;
    for (const auto &f: forms) {
        each(f, [&](const Node &n) {
            const QString h = n.type == Node::List && n.kids.size() == 3 ? symbolAt(n, 0) : QString();
            if (h == "def" || h == "define" || h == "var" || h == "setq") {
                bool isNum = false;
                const double value = n.kids.at(2).text.toDouble(&isNum);
                const QString &name = n.kids.at(1).text;
                if (!isNum || h == "setq" || (numbers.contains(name) && numbers.value(name) != value)) {
                    others.insert(name);
                }
                numbers.insert(name, value);
            }
        });
    }
    for (const auto &name: others) {
        numbers.remove(name);
    }
}

// Ticks of systime that are taken for seconds or microseconds
void Rules::ticks(const Node &n)
{
    const QString &h = n.kids.first().text;
    const Node &a = n.kids.at(1);
    // As if it was in microseconds, which it is on no device, or in milliseconds. part is how many of them are a second.
    auto wrongUnit = [&](const Node &time, double part) {
        if (part >= 1.0e5 || (part == 1000.0 && c.platform == "ESC")) {
            c.issue(n.line, "ticks " + QString::number(n.start),
                    QString("Line %1: `%2` is not in %3. Use `(secs-since start)`, which is in seconds, where "
                            "start is from `(systime)` once before the loop.")
                    .arg(n.line).arg(textOf(code, time).simplified(), part == 1000.0 ? "milliseconds" : "microseconds"), true);
        }
    };
    // The difference of two times compared with a small number, or its remainder, which is meant as seconds
    if ((h == "<" || h == ">" || h == "<=" || h == ">=" || h == "mod") && n.kids.size() == 3) {
        for (int i = 1; i <= 2; i++) {
            const Node &d = n.kids.at(i);
            const Node &num = n.kids.at(3 - i);
            bool isNum = false;
            double limit = num.text.toDouble(&isNum);
            if (!isNum && numbers.contains(num.text)) {
                limit = numbers.value(num.text);
                isNum = true;
            }
            if (isTimeDiff(d) && isNum && limit > 0.0 && limit < 100.0) {
                c.issue(n.line, "ticks " + QString::number(n.start),
                        QString("Line %1: `%2` is in the ticks of systime and not in seconds. "
                                "Use `(secs-since start)`, where start is the earlier time from `(systime)`.")
                        .arg(n.line).arg(textOf(code, d).simplified()), true);
            } else if (isTimeDiff(d) && num.kids.size() == 3 && symbolAt(num, 0) == "*") {
                wrongUnit(d, qMax(num.kids.at(1).text.toDouble(), num.kids.at(2).text.toDouble()));
            }
        }
    }
    // Some seconds after a time, which are a number with decimals, as ticks are whole
    if (h == "+" && n.kids.size() == 3) {
        const double secs = n.kids.at(2).text.toDouble();
        if (isTime(a) && n.kids.at(2).text.contains('.') && secs > 0.0 && secs < 100.0) {
            c.issue(n.line, "ticks " + QString::number(n.start),
                    QString("Line %1: `%2` is in the ticks of systime, so `%3` is not that many seconds later. Keep the time "
                            "of the start, and compare `(secs-since start)` with the seconds.")
                    .arg(n.line).arg(textOf(code, a).simplified(), textOf(code, n).simplified()), true);
        }
    }
    if (h == "/" && n.kids.size() == 3 && (isTime(a) || isTimeDiff(a))) {
        wrongUnit(a, n.kids.at(2).text.toDouble());
    }
}

// Arguments that a function takes, but not in the way that they are meant
void Rules::wrongArguments(const Node &n)
{
    const QString &h = n.kids.first().text;
    const Node &a = n.kids.at(1);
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
}

// Conditions that are always or never true
void Rules::conditions(const Node &n)
{
    const QString &h = n.kids.first().text;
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

// Flags that start as nil and are cleared, but never set to anything else. Those that are only nil can be settings that
// are changed by hand.
void Rules::neverSet()
{
    QSet<QString> cleared;
    QHash<QString, int> flags; // Name and line
    QSet<QString> set;
    for (const auto &f: forms) {
        each(f, [&](const Node &n) {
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
                    auto names = [&](const Node &m) {
                        if (m.type == Node::Symbol && (n.type == Node::Quote || m.start < n.kids.last().start)) {
                            set.insert(m.text);
                        }
                    };
                    if (n.type == Node::Quote) {
                        each(n, names);
                    } else {
                        // Only the parts before the body
                        for (int i = 1; i < qMin(3, int(n.kids.size())); i++) {
                            if (n.kids.at(i).type == Node::List || n.kids.at(i).type == Node::Symbol) {
                                if (i + 1 < n.kids.size()) {
                                    each(n.kids.at(i), names);
                                }
                            }
                        }
                    }
                }
            }
        });
    }

    for (const auto &f: forms) {
        eachRun(f, [&](const Node &n) {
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
        });
    }
}

// Functions are variables too, so assigning to one with the same name removes the function
void Rules::overwritten()
{
    QSet<QString> functions;
    for (const auto &f: forms) {
        if (f.type == Node::List && f.kids.size() > 1 && f.kids.first().text == "defun") {
            functions.insert(f.kids.at(1).text);
        }
    }
    // Not those that also are the name of a local variable
    for (const auto &f: forms) {
        each(f, [&](const Node &n) {
            if (n.type == Node::List && n.kids.size() > 1 && n.kids.first().text == "var") {
                functions.remove(n.kids.at(1).text);
            }
        });
    }
    for (const auto &f: forms) {
        each(f, [&](const Node &n) {
            if (n.type == Node::List && n.kids.size() > 1 && functions.contains(n.kids.at(1).text)) {
                const QString &h = n.kids.first().text;
                if (h == "def" || h == "define" || h == "setq" || h == "set") {
                    c.issue(n.line, "overwrite " + n.kids.at(1).text,
                            QString("Line %1: `%2` is also the name of a function, which this overwrites. Give the "
                                    "variable another name.").arg(n.line).arg(n.kids.at(1).text), true);
                }
            }
        });
    }
}

// Names of LispBM, which cannot be given to anything else
void Rules::reserved()
{
    for (const auto &b: bindings) {
        if (c.index.isReserved(b.name, c.platform, c.firmware) && !(b.function && b.guarded)) {
            c.issue(b.line, "reserved " + b.name,
                    QString("Line %1: `%2` is %3, so it cannot be the name of a %4. Use another name, such as `%2-value`.")
                    .arg(b.line).arg(b.name, b.name == "t" ? "true in LispBM" : (b.name == "nil" ? "false in LispBM" :
                                                                                         "a function of LispBM"),
                                     b.function ? "function" : "variable"), true, false,
                    !c.index.isReserved(b.name, QString(), QString()));
        }
    }
}

// A local variable that is used where it does not exist, such as that of another function or of a let that has
// ended. Not with macros, which can give names in ways that are not known here.
void Rules::scopes()
{
    const auto &elsewhere = contextNames(context).defined;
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
    const Node *top = nullptr;
    std::function<void(const Node&)> look = [&](const Node &n) {
        const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
        // What is not known can be a macro of another file that gives names, such as (with-file (f name) ...)
        if (n.type == Node::Quote || (!h.isEmpty() && !c.isBound(h))) {
            return;
        }
        const int clauses = h == "recv" ? 1 : (h == "match" || h == "recv-to" ? 2 : INT_MAX);
        for (int i = 0; i < n.kids.size(); i++) {
            const Node &k = n.kids.at(i);
            if (k.type == Node::Symbol && !(n.type == Node::List && i == 0) && localLines.contains(k.text) &&
                    !c.listed.contains(k.text) &&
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
                    look(k.kids.at(j));
                }
            } else {
                look(k);
            }
        }
    };
    for (const auto &f: forms) {
        top = &f;
        if (c.macros.isEmpty()) {
            look(f);
        }
    }
}

// If n only calculates something
bool Rules::isPure(const Node &n)
{
    static const QSet<QString> ops = {"+", "-", "*", "/", "mod", "<", ">", "<=", ">=", "=", "!=", "eq", "not-eq",
                                      "not", "and", "or", "abs", "min", "max", "sqrt", "pow", "floor", "ceil",
                                      "round", "to-i", "to-i32", "to-u32", "to-float", "to-byte", "str-merge",
                                      "str-from-n", "str-part", "str-replace", "str-to-upper", "str-to-lower"};
    return n.type == Node::Atom || n.type == Node::Symbol ||
            (n.type == Node::List && ops.contains(symbolAt(n, 0)) && !c.defined.contains(symbolAt(n, 0)) &&
             std::all_of(n.kids.begin() + 1, n.kids.end(), [this](const Node &k) { return isPure(k); }));
}

// Arithmetic or a text that nothing uses, as in (if (> x 180) (- x 360)), which was meant to change x.
// used is if something takes the value of n.
void Rules::unused(const Node &n, bool used)
{
    if (n.type == Node::Quote || n.kids.isEmpty()) {
        return;
    }

    const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
    const int num = n.kids.size();
    if (n.type == Node::List && !used && isPure(n)) {
        const QString text = textOf(code, n).simplified();
        const Node &a = n.kids.value(1);
        const bool changes = (h == "+" || h == "-" || h == "*" || h == "/" || h == "str-merge") && a.type == Node::Symbol;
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
                unused(k.kids.at(j), j == 0 || (used && j == k.kids.size() - 1));
            }
        } else if (h == "if" && i > 1) {
            unused(k, used);
        } else {
            // What a function gives is used where it is called. A loop gives what its last round gave.
            unused(k, i < body || (i == num - 1 && (used || h == "defun" || h == "defunret" || h == "fn" ||
                                                    h == "lambda")));
        }
    }
}

// A value that is moved to the flash memory to keep it without power, which that does not do
void Rules::flash()
{
    for (const auto &f: forms) {
        eachRun(f, [this](const Node &n) {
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
        });
    }
}

// Code below an endless loop at the top level never runs, as the file is run from its top
void Rules::belowLoop()
{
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
}

// Not those that change or that have the same name as something else
void Rules::findWhole()
{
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
}

// A division of two whole numbers leaves out what is after the point, so (/ 1 50) is 0, which is not meant. Other
// results can be, such as a number of pixels.
void Rules::division(const Node &n)
{
    if (n.kids.size() == 3 && symbolAt(n, 0) == "/") {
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
}

// Text that is merged with a number, which stops the code with a type error
void Rules::textMerge(const Node &n)
{
    static const QSet<QString> math = {"+", "-", "*", "/", "mod", "abs", "sqrt", "to-i", "to-i32", "to-u", "to-u32",
                                       "to-float", "round", "floor", "ceil", "secs-since", "systime", "length"};
    for (int i = 1; symbolAt(n, 0) == "str-merge" && i < n.kids.size(); i++) {
        const Node &k = n.kids.at(i);
        const QString h = k.type == Node::List ? symbolAt(k, 0) : QString();
        bool isNum = false;
        k.text.toDouble(&isNum);
        if ((k.kids.isEmpty() && isNum) || math.contains(h) ||
                ((h.startsWith("get-") || h.startsWith("canget-")) && c.index.function(h))) {
            const QString arg = textOf(code, k).simplified();
            c.issue(k.line, "merge " + QString::number(k.start),
                    QString("Line %1: `str-merge` only takes text, and `%2` is a number. Write `(to-str %2)`, or "
                            "`(str-from-n %2 \"%.1f\")` for one decimal.").arg(k.line).arg(arg), true);
        }
    }
}

// The status messages have the numbers 1 to 6, and another one stops the code with an error
void Rules::messageAge(const Node &n)
{
    if (symbolAt(n, 0) == "can-msg-age" && n.kids.size() == 3) {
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
}

// A pin of a motor controller is one of a few names, and a number or a made-up one stops the code with an error. On VESC
// Express a pin is its number.
void Rules::gpioPin(const Node &n)
{
    if (n.kids.size() >= 2 && c.platform != "Express" &&
            QStringList({"gpio-configure", "gpio-write", "gpio-read"}).contains(symbolAt(n, 0))) {
        const Node &pin = n.kids.at(1);
        const QString name = pin.type == Node::Quote && pin.text == "'" && pin.kids.size() == 1 &&
                pin.kids.first().type == Node::Symbol ? pin.kids.first().text : QString();
        bool isNum = false;
        pin.text.toInt(&isNum);
        const bool number = isNum && pin.kids.isEmpty() && c.platform == "ESC";
        if (number || (!name.isEmpty() && !c.index.isPin(name))) {
            c.issue(n.line, "pin " + textOf(code, pin),
                    QString("Line %1: `%2` is not a pin. The pins of a VESC motor controller are 'pin-rx, 'pin-tx, "
                            "'pin-swdio, 'pin-swclk, 'pin-hall1, 'pin-hall2, 'pin-hall3, 'pin-adc1, 'pin-adc2 and "
                            "'pin-ppm.").arg(n.line).arg(textOf(code, pin)), true);
        }
    }
}

// A PWM output on the pin that an ADC input reads. Not on all boards, so not as an error.
void Rules::pwmPin(const Node &n)
{
    if (symbolAt(n, 0) == "pwm-start" && n.kids.size() > 4 && c.platform == "Express") {
        QString pin = n.kids.at(4).text;
        for (const auto &f: forms) {
            if (f.kids.size() == 3 && symbolAt(f, 0).startsWith("def") && symbolAt(f, 1) == pin) {
                pin = f.kids.at(2).text;
                break;
            }
        }
        if (!pin.isEmpty() && code.contains("(get-adc " + pin + ")")) {
            c.issue(n.line, "pwm pin " + pin,
                    QString("Line %1: this output is on GPIO %2, which on many boards is the pin that `(get-adc %2)` "
                            "reads. Use another pin if it is like that on yours.").arg(n.line).arg(pin), false);
        }
    }
}

// io-write of the library for the 39-pin connector turns an output fully on for all that is above 0, so a calculated
// brightness is lost in it
void Rules::connectorOutput(const Node &n)
{
    if (symbolAt(n, 0) == "io-write" && n.kids.size() == 3 &&
            (code.contains("lib_io_39p") || context.contains("lib_io_39p")) && isLevel(n.kids.at(2), forms)) {
        c.issue(n.line, "io-write " + QString::number(n.start),
                QString("Line %1: `io-write` only turns a pin on or off, and all above 0 is fully on. For a part of "
                        "the power use `(io-pwm %2 500 duty)` with a duty cycle from 0.0 to 1.0.")
                .arg(n.line).arg(textOf(code, n.kids.at(1))), true);
    }
}

// Puts the files of the programs together that a file is part of
class ProgramReader {
public:
    ProgramReader(const QStringList &others, const QHash<QString, QString> &open) :
        others(others.mid(0, maxFiles)), open(open) {}

    // A file with what it imports, the hardware that its comments name and the files that load it. The first one is the
    // file itself. depth is for files that load one that loads the file.
    void add(const QString &code, const QFileInfo &file, int depth = 3);
    LispCheck::Program program() const { return res; }

private:
    // A folder with a lot of scripts is not one program
    static const int maxFiles = 200;
    static const qint64 maxSize = 50000000;
    static const qint64 maxFileSize = 1000000;
    LispCheck::Program res;
    QStringList others;
    const QHash<QString, QString> &open;
    QStringList seen; // The files that are in the program
    QHash<QString, QString> texts;
    qint64 size = 0; // Of the files that were read
    QSet<QString> platforms; // Those of the programs, empty for one that does not say it

    // Empty for a file without word
    QString text(const QFileInfo &file, const QByteArray &word = QByteArray());
    QFileInfoList loaders(const QFileInfo &file);
    QSet<QString> hardware(const QString &code, const QFileInfo &file, bool own);
    bool extensions(const QFileInfo &file, QSet<QString> &read, QSet<QString> &found);
};

void ProgramReader::add(const QString &code, const QFileInfo &file, int depth)
{
    const bool own = seen.isEmpty();
    seen.append(file.canonicalFilePath());
    const auto named = hardware(code, file, own);
    // Not when a file that loads it lacks an import, such as an old test, as all of a program would go without the check
    res.code += LispCheck::importedCode(code, file.path(), 3, own ? &res.missing : nullptr, &seen, open);

    // One that others load is not a program of its own, so it does not have to say what it is for
    const auto from = depth > 0 ? loaders(file) : QFileInfoList();
    platforms.unite(named);
    if (named.isEmpty() && from.isEmpty()) {
        platforms.insert(QString());
    }
    for (const auto &f: from) {
        if (!seen.contains(f.canonicalFilePath())) {
            res.code += "\n" + text(f) + "\n";
            add(text(f), f, depth - 1);
        }
    }

    // A file that programs for different platforms load is for all of them
    if (own) {
        res.code.prepend(res.extensions);
        const auto &all = named.isEmpty() ? platforms : named;
        res.platform = all.size() == 1 ? *all.constBegin() : QString();
        res.isForBoth = all.size() == 2 && !all.contains(QString());
        // Not those in packages, which are not files
        for (const auto &f: seen.mid(1)) {
            const QFileInfo fi(f);
            if (fi.isFile() && fi.size() < maxFileSize) {
                res.files.append(f);
            }
        }
    }
}

QString ProgramReader::text(const QFileInfo &file, const QByteArray &word)
{
    const auto it = open.isEmpty() ? open.constEnd() : open.constFind(file.canonicalFilePath());
    if (it != open.constEnd()) {
        return *it;
    }

    const QString path = file.absoluteFilePath();
    if (!texts.contains(path)) {
        QFile f(path);
        const QByteArray data = file.isFile() && file.size() < maxFileSize && size < maxSize && f.open(QIODevice::ReadOnly) ?
                    f.readAll() : QByteArray();
        size += data.size();
        texts.insert(path, data.contains(word) ? QString::fromUtf8(data) : QString());
    }
    return texts.value(path);
}

// The files in the folder of a file, in the one above it and among the others that import the file
QFileInfoList ProgramReader::loaders(const QFileInfo &file)
{
    QFileInfoList res;
    if (!file.isFile()) {
        return res;
    }

    QFileInfoList files;
    QDir up = file.dir();
    for (const auto &d: up.cdUp() ? QList<QDir>({file.dir(), up}) : QList<QDir>({file.dir()})) {
        files += d.entryInfoList({"*.lisp", "*.lbm"}, QDir::Files | QDir::Readable).mid(0, maxFiles);
    }
    for (const auto &o: others) {
        files.append(QFileInfo(o));
    }

    const QRegularExpression importRx("\\(\\s*import\\s+\"([^\"]*" + QRegularExpression::escape(file.fileName()) + ")\"");
    for (const auto &f: std::as_const(files)) {
        const QString code = text(f, "import"); // Most files of a program import nothing, and are not kept
        auto it = importRx.globalMatch(code);
        while (it.hasNext()) {
            if (QFileInfo(f.dir(), it.next().captured(1)) == file) {
                res.append(f);
                break;
            }
        }
    }
    return res;
}

// The extensions that a C file and the local files that it includes add to LispBM, and what it includes that only one
// platform has
bool ProgramReader::extensions(const QFileInfo &file, QSet<QString> &read, QSet<QString> &found)
{
    static const QRegularExpression rx("//[^\\n]*|/\\*.*?\\*/|'\\\\?.'|#\\s*include\\s*[<\"]([^>\"\\n]+)[>\"]|"
                                       "\\blbm_add_extension\\s*\\(\\s*\"([^\"\\s()]+)\"|"
                                       "\"[^\"\\\\\\n]*(?:\\\\.[^\"\\\\\\n]*)*\"", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression escRx("^(mc_interface|stm32f4xx_conf)\\.h$");
    static const QRegularExpression expressRx("^(freertos/|driver/|soc/|esp_)");
    if (!file.isFile() || read.contains(file.canonicalFilePath())) {
        return file.isFile();
    }
    read.insert(file.canonicalFilePath());

    const QString code = text(file);
    auto it = rx.globalMatch(code);
    while (it.hasNext()) {
        const auto m = it.next();
        if (!m.captured(1).isEmpty()) {
            if (m.captured(1).contains(escRx)) {
                found.insert("ESC");
            } else if (m.captured(1).contains(expressRx)) {
                found.insert("Express");
            }
            extensions(QFileInfo(file.dir(), m.captured(1)), read, found);
        } else if (!m.captured(2).isEmpty()) {
            res.extensions += "(def " + m.captured(2) + " nil)\n";
        }
    }
    return true;
}

// What the comments that name the hardware give, such as ; @hw Express ../conf/hw_conf.c, where the platform and the
// file can be left out. Gives the platforms.
QSet<QString> ProgramReader::hardware(const QString &code, const QFileInfo &file, bool own)
{
    static const QRegularExpression rx("^[ \\t]*;+[ \\t]*@hw((?:[ \\t,]+(?:ESC|Express)(?![^\\s,]))*)(?:[ \\t]+(\\S.*?))?\\s*?$",
                                       QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    QSet<QString> named, found;
    auto it = rx.globalMatch(code);
    while (it.hasNext()) {
        const auto m = it.next();
        for (const QString &name: {"ESC", "Express"}) {
            if (m.captured(1).contains(name, Qt::CaseInsensitive)) {
                named.insert(name);
            }
        }
        QSet<QString> read;
        if (!m.captured(2).isEmpty() && !extensions(QFileInfo(file.dir(), m.captured(2)), read, found)) {
            res.missing = true;
            const int line = code.left(m.capturedStart(2)).count('\n') + 1;
            if (own) {
                res.issues.append({line, QString("Line %1: the file `%2` is not found, so the extensions that it adds "
                                                 "are not known.").arg(line).arg(m.captured(2)), false});
            }
        }
    }
    return named.isEmpty() ? found : named;
}

} // namespace

QString LispCheck::importedCode(const QString &code, const QString &dir, int depth, bool *missing, QStringList *seen,
                                const QHash<QString, QString> &open)
{
    static const QRegularExpression importRx("\\(\\s*import\\s+\"([^\"]+)\"");
    QString res;
    if (depth <= 0) {
        return res;
    }

    QStringList files;
    if (!seen) {
        seen = &files;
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
            QFile f(QDir(dir).filePath(path.mid(at + 1)));
            const QString key = tag + "@" + f.fileName();
            if (seen->contains(key)) {
                continue;
            }
            if (!f.open(QIODevice::ReadOnly)) {
                if (missing) {
                    *missing = true;
                }
                continue;
            }
            seen->append(key);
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
            // What is not code, such as a picture, defines nothing
            if (!QStringList({"lbm", "lisp"}).contains(fi.suffix(), Qt::CaseInsensitive)) {
                continue;
            }
            if (missing && !fi.exists()) {
                *missing = true;
            }
            // Only regular files, as a device such as /dev/zero would never end
            QFile f(fi.absoluteFilePath());
            if (!fi.isFile() || seen->contains(fi.canonicalFilePath()) || !f.open(QIODevice::ReadOnly)) {
                continue;
            }
            seen->append(fi.canonicalFilePath());
            text = open.contains(fi.canonicalFilePath()) ? open.value(fi.canonicalFilePath()) : QString::fromUtf8(f.readAll());
            subDir = fi.absolutePath();
        }

        if (!text.isEmpty()) {
            res += "\n" + fileMark() + QFileInfo(path.section('@', -1)).fileName() + "\n" + text + "\n" +
                    importedCode(text, subDir, depth - 1, missing, seen, open);
        }
    }

    return res;
}

LispCheck::Program LispCheck::program(const QString &code, const QString &fileName, const QStringList &others,
                                      const QHash<QString, QString> &open)
{
    ProgramReader reader(others, open);
    reader.add(code, QFileInfo(fileName));
    return reader.program();
}

QList<LispCheck::Issue> LispCheck::check(const QString &codeIn, const QString &contextIn,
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

    auto compiled = LispBytecode::compile(code, "check");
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

    c.add(forms);
    c.add(contextNames(context));
    if (code.contains("(load-file ")) {
        // Only LispBM on a computer has it, so the code is for that, such as a script that makes fonts
        c.defined.unite({"load-file", "fopen", "fclose", "fwrite", "fwrite-str", "fwrite-value"});
    }

    if (code.contains("(eval ")) {
        std::function<void(const Node&, bool)> collect = [&](const Node &n, bool quoted) {
            if (quoted && n.type == Node::List && n.kids.size() > 1) {
                c.listed.insert(symbolAt(n, 0));
            }
            for (const auto &k: n.kids) {
                collect(k, quoted || n.type == Node::Quote);
            }
        };
        for (const auto &f: forms) {
            collect(f, false);
        }
    }

    for (const auto &f: forms) {
        c.expr(f);
    }
    Rules(c, code, context, forms).check();

    std::stable_sort(c.issues.begin(), c.issues.end(), [](const Issue &a, const Issue &b) {
        return a.error > b.error || (a.error == b.error && a.line < b.line);
    });
    return c.issues;
}

QString LispCheck::platform(const FW_RX_PARAMS &device)
{
    if (device.major <= 0) {
        return QString();
    }
    return device.hwType == HW_TYPE_VESC ? "ESC" : (device.hwType == HW_TYPE_VESC_BMS ? "BMS" : "Express");
}

QString LispCheck::firmware(const FW_RX_PARAMS &device)
{
    return device.major > 0 ? QString("%1.%2").arg(device.major).arg(device.minor, 2, 10, QChar('0')) : QString();
}

bool LispCheck::isSyntaxError(const QList<Issue> &issues)
{
    return std::any_of(issues.begin(), issues.end(), [](const Issue &i) { return i.text.startsWith("Syntax error"); });
}

bool LispCheck::hasErrors(const QList<Issue> &issues)
{
    return std::any_of(issues.begin(), issues.end(), [](const Issue &i) { return i.error; });
}

QList<LispCheck::Issue> LispCheck::checkFile(const QString &code, const Program &program, const QString &platform,
                                             const QString &firmware)
{
    const auto expanded = CToLisp::expandBlocks(code);
    if (!expanded.error.isEmpty()) {
        return {{expanded.errorLine, "C code: " + expanded.error, true}};
    }

    QList<Issue> res;
    // A script for both has functions that the connected device does not have
    const QString target = program.isForBoth ? QString() : platform.isEmpty() ? program.platform : platform;
    const auto issues = program.issues + check(code, program.code, target, firmware);
    // Many names that are not found, or an import, mean that the file needs something that is not known here, such as the
    // rest of a program or the functions of a certain hardware. Then only those are shown that look misspelled.
    const auto unknown = std::count_if(issues.begin(), issues.end(), [](const Issue &i) { return i.unknown; });
    const bool isPart = program.missing || unknown > 5 || platform == "BMS";
    static const QRegularExpression importRx("(?m)^\\s*\\(\\s*import\\b");
    const auto import = code.indexOf(importRx);
    for (auto i: issues) {
        // Without a line it is about something that the code imports, or the file is empty
        if (i.line <= 0 && import < 0) {
            continue;
        } else if (i.line <= 0) {
            i.line = code.left(import).count('\n') + 1;
        }

        static const QRegularExpression lineRx("^(Syntax error: )?Line \\d+(, column (\\d+))?: ");
        const auto place = lineRx.match(i.text);
        i.column = place.captured(3).toInt();
        i.text = i.text.mid(place.capturedLength());
        i.text = i.text.left(1).toUpper() + i.text.mid(1);
        i.hidden = i.unknown && isPart;
        res.append(i);
    }
    return res;
}

// Only the symbol that stops a definition from being compiled is marked, as the whole expression would cover entire
// functions for e.g. recv
QList<LispCheck::Issue> LispCheck::notCompiled(const QString &code)
{
    static const QRegularExpression noCompileFile("(?m)^\\s*;+\\s*no-compile-file\\s*$");
    QList<Issue> res;
    const auto expanded = CToLisp::expandBlocks(code);
    if (!expanded.error.isEmpty() || code.contains(noCompileFile)) {
        return res;
    }

    static const QRegularExpression symbolRx("[^\\s()\\[\\]{}\"'`,;]+");
    static const QRegularExpression nonSpace("\\S");
    const auto lines = code.split('\n');
    for (const auto &fn: LispBytecode::compile(expanded.lisp, "check").functions) {
        if (fn.compiled || fn.atLine < 1 || fn.atLine > lines.size()) {
            continue;
        }

        // Definitions marked with no-compile are left uncompiled on purpose
        int prev = fn.line - 2;
        while (prev >= 0 && lines.at(prev).trimmed().isEmpty()) {
            prev--;
        }
        if (prev >= 0 && LispBytecode::isNoCompileFlag(lines.at(prev))) {
            continue;
        }

        // The column of the compiler counts UTF-8 bytes
        const QString line = lines.at(fn.atLine - 1);
        const int col = QString::fromUtf8(line.toUtf8().left(fn.atCol - 1)).size();
        auto symbol = symbolRx.match(line, col);

        // A reason that applies to the whole definition is shown on its name. Only the definition itself starts
        // at the first character of its line.
        if (fn.atLine == fn.line && col == line.indexOf(nonSpace)) {
            symbol = symbolRx.match(line, symbol.capturedEnd());
        }

        if (symbol.hasMatch()) {
            Issue i;
            i.line = fn.atLine;
            i.text = QString("%1 is not compiled to bytecode: %2").arg(fn.name, fn.reason);
            i.error = false;
            i.column = symbol.capturedStart() + 1;
            i.length = symbol.capturedLength();
            res.append(i);
        }
    }
    return res;
}

QPair<int, int> LispCheck::place(const Issue &issue, const QString &line)
{
    static const QRegularExpression nameRx("`([^`]+)`");
    static const QRegularExpression nonSpace("\\S");
    const int end = line.size();
    const QString name = nameRx.match(issue.text).captured(1);
    if (issue.column > 0) {
        const int start = qBound(0, issue.column - 1, qMax(0, end - 1));
        return {start, issue.length > 0 ? qMin(start + issue.length, end) : end};
    } else if (!name.isEmpty() && line.contains(name)) {
        const int start = line.indexOf(name);
        return {start, start + int(name.size())};
    }
    const int start = line.indexOf(nonSpace);
    return {start < 0 ? end : start, end};
}

bool LispCheck::needsContext(const QString &code, const QString &context)
{
    QSet<QString> own, other;
    bool nativeLib = false;
    for (const auto &f: Reader(code).readAll()) {
        collectNames(f, own, nativeLib);
    }
    for (const auto &f: Reader(context).readAll()) {
        collectNames(f, other, nativeLib);
    }
    for (const auto &s: LispIndex::symbols(code)) {
        if (other.contains(s) && !own.contains(s) && !LispIndex::instance().isKnown(s)) {
            return true;
        }
    }
    return false;
}
