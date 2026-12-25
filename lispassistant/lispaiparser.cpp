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

#include "lispaiparser.h"
#include "ctolisp.h"
#include "lispbytecode.h"
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>

namespace LispAiParser {

QVector<Node> Reader::readAll()
{
    QVector<Node> res;
    Node n;
    while (next(n)) {
        res.append(n);
    }
    return res;
}

void Reader::skip()
{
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

bool Reader::next(Node &n)
{
    bool res = read(n);
    n.end = qMin(i, int(s.size()));
    return res;
}

bool Reader::read(Node &n)
{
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

int lineStart(const QString &s, int pos)
{
    return pos > 0 ? s.lastIndexOf('\n', pos - 1) + 1 : 0;
}

int lineEnd(const QString &s, int pos)
{
    int res = s.indexOf('\n', pos);
    return res < 0 ? s.size() : res;
}

int indentOf(const QString &s, int pos)
{
    int start = lineStart(s, pos);
    int res = 0;
    while (start + res < s.size() && (s.at(start + res) == ' ' || s.at(start + res) == '\t')) {
        res++;
    }
    return res;
}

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

QString textOf(const QString &code, const Node &n)
{
    return code.mid(n.start, n.end - n.start);
}

bool isEndless(const Node &n, bool threads)
{
    const QString h = n.type == Node::List ? symbolAt(n, 0) : QString();
    const int cond = h == "loopwhile" ? 1 : (threads && h == "loopwhile-thd" ? 2 : 0);
    if (cond == 0 || n.kids.size() <= cond) {
        return false;
    }
    const QString &text = n.kids.at(cond).text;
    return text == "t" || text == "true" || text == "1";
}

int mainFunction(const QString &code, const QVector<Node> &forms)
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

QString bodyOf(const QString &code, const Node &f)
{
    static const QRegularExpression commentRx(";[^\\n]*");
    static const QRegularExpression spaceRx("\\s+");
    QString res;
    for (int i = 2; i < f.kids.size(); i++) {
        res += textOf(code, f.kids.at(i)) + "\n";
    }
    return res.remove(commentRx).remove(spaceRx);
}

QString definedName(const Node &n)
{
    static const QSet<QString> defs = {"def", "define", "defun", "defunret", "defmacro"};
    return n.type == Node::List && defs.contains(symbolAt(n, 0)) ? symbolAt(n, 1) : QString();
}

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

} // namespace LispAiParser
