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

#ifndef ZSTDIF_H
#define ZSTDIF_H

#include <QString>
#include <functional>

class QObject;

// Unpacks files that were compressed with zstd
class ZstdIf
{
public:
    static bool unpack(const QString &from, const QString &to);

    // Does it in another thread, as a file with firmwares takes a while on a phone. done is called in the thread of
    // context, unless that is deleted first.
    static void unpack(const QString &from, const QString &to, QObject *context, std::function<void(bool ok)> done);
};

#endif // ZSTDIF_H
