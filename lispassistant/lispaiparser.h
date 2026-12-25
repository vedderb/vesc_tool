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

#ifndef LISPAIPARSER_H
#define LISPAIPARSER_H

#include <QString>
#include <QStringList>
#include <QVector>

// The expressions of LispBM code with their places in it, for the check, the edits and the prompts of the assistant
namespace LispAiParser {

struct Node {
    enum Type { List, Array, Block, Symbol, Atom, Quote };
    Type type = Atom;
    QString text;
    int line = 1;
    int start = 0;
    int end = 0;
    QVector<Node> kids;
};

// A reader that only needs to find the forms and symbols, as the syntax errors come from the compiler
class Reader {
public:
    explicit Reader(const QString &s) : s(s) {}

    QVector<Node> readAll();

private:
    const QString &s;
    int i = 0;
    int line = 1;

    void skip();
    bool next(Node &n);
    bool read(Node &n);
};

int lineStart(const QString &s, int pos);

int lineEnd(const QString &s, int pos);

// The spaces at the start of the line of pos
int indentOf(const QString &s, int pos);

// Code from the middle of a file can have spaces before all of its lines
QString withoutIndent(const QString &code);

QString symbolAt(const Node &n, int ind);

// The text of a node in the code that it was read from
QString textOf(const QString &code, const Node &n);

// A loop that never ends by its condition. With threads also one that runs in a thread of its own.
bool isEndless(const Node &n, bool threads = false);

// The definition of a function in code that none of its other functions call: the one the code is there for
int mainFunction(const QString &code, const QVector<Node> &forms);

// The code of a function after its name, without comments and spaces
QString bodyOf(const QString &code, const Node &f);

// The name that an expression at the top level defines, or nothing
QString definedName(const Node &n);

// The expressions at the top level, or nothing when the brackets do not match or there is C in the file, as then the
// places are not known
QVector<Node> formsOf(const QString &file);

} // namespace LispAiParser

#endif // LISPAIPARSER_H
