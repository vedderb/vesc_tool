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

#ifndef LISPAIEDIT_H
#define LISPAIEDIT_H

#include "lispcheck.h"
#include <QList>
#include <QString>
#include <QStringList>

// The file in the editor and the place in it that a request is about, the cursor or the selection. The code of the
// model goes there. Definitions that it writes again replace the old ones, and new globals go above the expression
// with the cursor, as in its loop they would start over all the time.
class LispAiEdit
{
public:
    QString file;
    int from = 0;
    int to = 0;
    // The functions that the file calls and has to do without after the request
    QStringList without;

    LispAiEdit() {}
    LispAiEdit(const QString &file, int from, int to);
    // A file with <<[ ]>> around the selection or <<|>> at the cursor, for the command line
    static LispAiEdit fromMarked(const QString &text);

    bool isEmpty() const { return file.trimmed().isEmpty(); }
    bool hasSelection() const { return to > from; }
    QString selection() const { return file.mid(from, to - from); }
    // The line of the cursor or the start of the selection
    int line() const { return file.left(from).count('\n') + 1; }

    // A part of the file to replace, in the order of the file. codeLine is the line of its first line in the code.
    struct Part {
        int from = 0;
        int to = 0;
        QString text;
        int codeLine = 1;
    };
    // What to change for code of the model. where tells the user where it goes.
    QList<Part> parts(const QString &code, QString *where = nullptr) const;
    QString applied(const QList<Part> &parts) const;

    // The file with the place marked, for the prompt. Of a long file only what matters for the place and the
    // request is whole, and only the start of the other expressions.
    QString view(int maxChars, const QString &request) const;
    // The expression at the top level around the place, or nothing
    QString enclosing() const;
    // What the check finds in the selection or the whole file. outside gets the names that nothing here defines, as they
    // can come from another file of the project.
    QList<LispCheck::Issue> problems(const QString &context, const QString &platform, const QString &firmware,
                                       QStringList *outside) const;
    // If the request is about something in the file, a selection or the expression with the cursor. Otherwise it can be
    // for something new, for which the model needs all of the reference.
    bool isInside() const;
    // If the model needs the file for the request. A small model does worse with a file that has nothing to do with it,
    // so without a selection or a cursor in the code the request has to be about the file by its words. A short file
    // is always needed, as it costs little and the new code has to fit to it.
    bool isAbout(const QString &request) const;
    // If the place is in a loop that runs all the time
    bool isInLoop() const;
    // The code with its endless loop in a thread when there is more of the file after it, which would never run
    QString withThreads(const QString &code) const;
    // Globals outside of the selection that the parts change, which was not asked for
    QStringList changedGlobals(const QList<Part> &parts) const;

private:
    // Where new code goes: in place of an empty line, on a new line above that of pos or on a new line below it
    struct Place {
        enum Where { EmptyLine, Above, Below };
        Where where = EmptyLine;
        int pos = 0;
        int to = 0;
        int indent = 0;
        QString note;
    };
    // code is what goes there, when it is known
    Place place(const QString &code = QString()) const;
};

#endif // LISPAIEDIT_H
