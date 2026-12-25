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
#include "ctolisp.h"
#include "lispaiindex.h"
#include "lispaiparser.h"
#include "lispairecipes.h"
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QVector>
#include <algorithm>
#include <functional>

using namespace LispAiParser;
using namespace LispAiRecipes;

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

int LispAiCheck::requestedForm(const QString &request, const QString &code, const QVector<Node> &forms)
{
    const QString name = LispAiCheck::requestedFunction(request, QString());
    for (int i = 0; i < forms.size() && !name.isEmpty(); i++) {
        if (symbolAt(forms.at(i), 0).startsWith("defun") && symbolAt(forms.at(i), 1) == name) {
            return i;
        }
    }
    return mainFunction(code, forms);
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
