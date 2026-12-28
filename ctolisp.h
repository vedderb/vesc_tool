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

#ifndef CTOLISP_H
#define CTOLISP_H

#include <QString>
#include <QList>

// Translates a subset of C to LispBM: functions, scalar and array variables, texts, the usual operators,
// if/switch/loops, math.h, printf and sprintf. Anything outside it is reported as an error with its line.
// A value of LispBM that C has no type for, such as an image, is an lbm_value, and an array of them is a list.
struct CToLisp
{
    struct Block {
        int beginLine;
        // The translation laid out for reading, which lisp has on the lines of the C code
        QString lisp;
    };

    QString lisp;
    QList<Block> blocks;
    // Set when the code could not be translated, then lisp is empty
    QString error;
    int errorLine = 0;

    // With lispNames a name that the code does not declare is one of LispBM: a function is called with its arguments
    // as they are, and a name in capitals is a symbol, so that PIN_MODE_IN is 'pin-mode-in and THICKNESS(3) is
    // '(thickness 3)
    static CToLisp translate(const QString &c, bool lispNames = false);
    // Replaces the C code between lines @VESC_C_BEGIN and @VESC_C_END in LispBM code with its translation, on
    // the same lines so that the line numbers of the rest stay the same
    static CToLisp expandBlocks(const QString &code);
};

#endif // CTOLISP_H
