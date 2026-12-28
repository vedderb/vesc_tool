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

#ifndef LISPPART_H
#define LISPPART_H

#include <QString>

// The part of a file that can run on its own at a place in it: the closest expression that does not use local
// variables from around it, or a call of the function that the place is in
struct LispPart
{
    // Where it is in the file, and what to run, which is empty when there is nothing
    int start = 0;
    int end = 0;
    QString code;
    // The call of a function with arguments that are only an example
    bool example = false;
    // Until where the file sets up what the part needs
    int setupEnd = 0;

    // The selection from selStart to selEnd, or with the same place for both the part there
    static LispPart at(const QString &file, int selStart, int selEnd);
    // The definitions and imports of the file, and the calls before end that prepare something such as a library.
    // Loops, threads and output are left out. All of it is on the same lines as in the file.
    static QString setup(const QString &file, int end);
};

#endif // LISPPART_H
