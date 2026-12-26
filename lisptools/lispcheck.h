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

#ifndef LISPCHECK_H
#define LISPCHECK_H

#include "datatypes.h"
#include <QList>
#include <QString>
#include <QStringList>

// Finds problems in LispBM code with the bytecode compiler and the documentation, without running it
class LispCheck
{
public:
    struct Issue {
        int line = 0;
        QString text;
        bool error = true;
        // A name that is not found and that does not look like another one. It can also be in a part of the program that
        // is not known here.
        bool unknown = false;
        bool device = false; // It is only wrong on the platform or the firmware that the check was asked for
    };
    // If the code could not be read, which is then the only issue, and if anything in the list is an error
    static bool isSyntaxError(const QList<Issue> &issues);
    static bool hasErrors(const QList<Issue> &issues);

    // The platform and the version of a device as the documentation has them, and as check takes them
    static QString platform(const FW_RX_PARAMS &device);
    static QString firmware(const FW_RX_PARAMS &device);

    // context is other code that is in scope, such as the rest of the file. platform is ESC or Express and
    // firmware the version of the connected device, both empty when not known.
    static QList<Issue> check(const QString &code, const QString &context,
                              const QString &platform = QString(), const QString &firmware = QString());
    // The code of the LispBM files and packages that code imports, and of their imports, with dir as the
    // directory of relative paths. A comment with fileMark and the name is above the code of each file.
    static QString fileMark() { return ";;; File: "; }
    // missing gets if there is an import that was not found.
    static QString importedCode(const QString &code, const QString &dir, int depth = 3, bool *missing = nullptr);
    // The code of the files in the folder of a file and the one above it that load the file, and of what those import,
    // as the file can use what they define. depth is for files that load one that loads the file.
    static QString loadingCode(const QString &fileName, int depth = 3);
    // If code needs something that only context defines
    static bool needsContext(const QString &code, const QString &context);
};

#endif // LISPCHECK_H
