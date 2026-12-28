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

#ifndef LISPDEFINITION_H
#define LISPDEFINITION_H

#include <QLispCompleter>
#include <QRegularExpression>

// Where LispBM code defines names, for going to a definition, the completion and the documentation. It is found by its
// text, so that it also works while the brackets do not match.
namespace LispDefinition {

enum Kind { Any, Global, Local }; // var is kept apart as it defines a local

// The name is the first capture. Without a symbol every definition matches.
QRegularExpression regex(Kind kind, const QString &symbol = QString());

// The documentation of a definition is its first line and the comment lines right above it. firstLine is the number of
// lines before code in the file.
QList<LispDoc> docs(const QString &code, const QString &fileName, Kind kind, int firstLine = 0);

// The same for the extensions of LispCheck::Program, which have no documentation
QList<LispDoc> extensions(const QString &code);

// The start of the expression at the top level that pos is in, as locals are only visible there
int scopeStart(const QString &code, int pos);

} // namespace LispDefinition

#endif // LISPDEFINITION_H
