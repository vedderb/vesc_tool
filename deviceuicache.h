/*
    Copyright 2026 Lukas Hrazky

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

#ifndef DEVICEUICACHE_H
#define DEVICEUICACHE_H

#include <QByteArray>
#include <QString>

/*
 * Stores the QML UIs read from the VESC as files in the cache directory, so
 * that they are loaded from file URLs. The QML engine keeps the compiled form
 * of local files in its disk cache, which saves compiling the whole UI on
 * every connection.
 *
 * Each UI gets a directory named after the files written into it, so the
 * URL changes exactly when the UI does. The engine caches components by URL
 * for its lifetime, so it would keep using an old UI from a reused URL. The
 * files of a QML bundle are extracted into the directory, the QML of a
 * single-file UI as ui.qml. Bundles are loaded from their main.qml, which is
 * how DeviceUi.js tells them apart.
 */
class DeviceUiCache
{
public:
    enum class Result {
        Ok,
        InvalidData,
        WriteFailed
    };

    static Result extract(const QByteArray &data, QString &file, QString *error = nullptr);
};

#endif // DEVICEUICACHE_H
