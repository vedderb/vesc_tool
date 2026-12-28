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

#ifndef HELPCLI_H
#define HELPCLI_H

#include <QString>

// The option --helpSearch of the command line. Several queries can be on a line each, and besides those that are typed in
// the help panel there are:
//   related:name            What the panel proposes below the help text of a setting
//   find:question|words|... What the language model gets for a question, with other words to search with, and the questions
//                           before it in the conversation
//   changes:query           What is found in the changelogs
//   lisp:query              What is found in the LispBM reference
namespace HelpCli {
int run(int argc, char **argv, const QString &queries);
}

#endif // HELPCLI_H
