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

#ifndef LISPAICLI_H
#define LISPAICLI_H

#include <QString>

// The options of the command line that are for the Lisp assistant: --lispAiCheck, --lispAiPrompt, --lispAiSearch
// and --lispAiRun, each with its argument or an empty text. Gives the exit code of the program.
namespace LispAiCli {
int run(int argc, char **argv, const QString &lispAiCheckPath, const QString &lispAiPromptArgs,
        const QString &lispAiSearchQuery, const QString &lispAiRunArgs);
}

#endif // LISPAICLI_H
