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

#ifndef LISPAICHECK_H
#define LISPAICHECK_H

#include "lispaiparser.h"
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

// Problems in LispBM code that a language model wrote, found with the bytecode compiler and the documentation
class LispAiCheck
{
public:
    struct Issue {
        int line = 0;
        QString text;
        bool error = true;
    };
    // If the code could not be read, which is then the only issue, and if anything in the list is an error
    static bool isSyntaxError(const QList<Issue> &issues);
    static bool hasErrors(const QList<Issue> &issues);

    // context is other code that is in scope, such as the rest of the file. platform is ESC or Express and
    // firmware the version of the connected device, both empty when not known.
    static QList<Issue> check(const QString &code, const QString &context,
                              const QString &platform = QString(), const QString &firmware = QString());
    // The code of the LispBM files and packages that code imports, and of their imports, with dir as the
    // directory of relative paths. A comment with fileMark and the name is above the code of each file.
    static QString fileMark() { return ";;; File: "; }
    static QString importedCode(const QString &code, const QString &dir, int depth = 3);
    // Code with brackets that do not match, with the closing brackets where the indentation says that they belong,
    // as small models write the indentation right but lose count of the brackets. Empty when that does not help.
    static QString fixBrackets(const QString &code);
    // Functions, let and loops only run the first expression of their body, without an error. Puts several of them
    // in a block, which is what other Lisps do and what models mean. Returns the code as it is without such.
    // Also takes away a sleep after recv in a loop, which makes events wait. sleeps tells if there was one.
    static QString fixBodies(const QString &code, bool *sleeps = nullptr);
    // LispBM does not let code define t or the name of a function that it or the device has, which models do with a
    // variable for a time or a throttle, or a parameter for a list. Gives those another name. renamed gets the names as
    // they were.
    static QString fixNames(const QString &code, const QString &platform, const QString &firmware,
                            QStringList *renamed = nullptr);
    // Calls of functions that LispBM has under another name get that name, such as to-float for float, and min, max and
    // clamp, which it does not have, get a definition in front of the code. So do the helper functions of the examples
    // that are in shown, the prompt that the model got. added gets the names of those.
    static QString fixCalls(const QString &code, const QString &context, QStringList *added = nullptr,
                            const QString &shown = QString());
    // If code needs something that only context defines
    static bool needsContext(const QString &code, const QString &context);
    // The issues as a request to the model to fix them
    static QString repairRequest(const QList<Issue> &issues);
    // The code of the longest code block of a markdown answer. raw is the code as it is in the answer.
    static QString extractCode(const QString &answer, QString *raw = nullptr);
    // The answer with ``` around its code, which some models leave out
    static QString withCodeBlock(const QString &answer);
    // The function that a request is for, with its parameters: as the request gives it for LispBM, such as
    // (crc8 buf len), and else the function of the code that no other one of it calls
    static QString requestedFunction(const QString &request, const QString &code, QStringList *params = nullptr);
    // The function of code that a request is for: the one with the name that the request gives, and else the one that
    // the code is there for. -1 without one.
    static int requestedForm(const QString &request, const QString &code, const QVector<LispAiParser::Node> &forms);
    // The LispBM that VESC Tool makes of the program in C of an answer, with the call of its main function. Without
    // one the result is empty and error says why.
    static QString translateCProgram(const QString &answer, QString *error);
    // A text about LispBM code for the model that wrote it in C: names with _ and calls as in C, without the line
    // numbers of the translation
    static QString inCTerms(QString text);
    // Tells which symbols of code that was translated from C neither the documentation nor the examples have, in
    // the words of an issue, or nothing when there is none
    static QString madeUpSymbols(const QString &lisp);
    // The LispBM that VESC Tool translates the C code of an answer to, or nothing with the reason in error. With a
    // name it has to give that function with as many parameters. The functions convert their arguments, as LispBM
    // code calls them with whole numbers where C has a float.
    static QString translateC(const QString &answer, const QString &name, const QStringList &params,
                              QString *error = nullptr);
    // If the function of code that the request is for has nothing but what C has too: calculations with numbers and
    // bytes. Not one that uses a function of the device, lists, text or symbols.
    static bool onlyCalculates(const QString &code, const QString &request);
};

#endif // LISPAICHECK_H
