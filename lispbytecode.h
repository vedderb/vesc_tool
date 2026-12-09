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

#ifndef LISPBYTECODE_H
#define LISPBYTECODE_H

#include <QString>
#include <QByteArray>
#include <QList>

// Compiles the function definitions of a LispBM program to bytecode with lbmc
struct LispBytecode
{
    struct Function {
        QString name;
        int line = 0;
        bool compiled = false;
        QString reason;
        int atLine = 0;
        int atCol = 0;
        QString atSrc;
        QByteArray code;
        QString consts;
    };

    // Set on a syntax error, then nothing else is
    QString error;
    // The program with the compiled functions replaced by references into lbc, on the same lines as before
    QString lisp;
    // The code of the compiled functions after that of earlier programs, under tag. Only a program with
    // importLbc imports it, as the imports of that program use it too.
    QByteArray lbc;
    QString tag;
    QList<Function> functions;

    int compiledNum() const;
    static LispBytecode compile(const QString &program, const QString &tag, QByteArray lbc = {}, bool importLbc = true);
    static QString disassemble(const QByteArray &code);
    // A ";; no-compile" line before a definition or a ";; no-compile-file" line anywhere
    static bool isNoCompileFlag(const QString &line);
};

#endif // LISPBYTECODE_H
