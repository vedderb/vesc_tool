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

#ifndef QMLBUNDLE_H
#define QMLBUNDLE_H

#include <QString>
#include <QByteArray>
#include <QList>
#include <QPair>

/*
 * A QML bundle is a multi-file QML UI, packed from a directory with main.qml
 * as the UI that gets loaded. It is stored in the qmlBundle field of a package
 * and uploaded to the QMLUI flash area on the VESC as is, in place of the
 * compressed QML of a single-file UI.
 *
 * Layout, big-endian:
 *
 *   uint8    major version
 *   uint8    minor version
 *   char[4]  magic "VQML"
 *   bytes    qCompress(file table)
 *
 * The file table holds the files back to back until its end:
 *
 *   uint16   path length
 *   uint32   data length
 *   bytes    path, UTF-8, relative to the bundle root, '/' as the separator,
 *            at most 255 bytes
 *   bytes    data
 *
 * The magic is placed so that it cannot be mistaken for the start of the
 * compressed QML of a single-file UI, and so that VESC Tool versions without
 * bundle support fail to decompress the bundle rather than misread it.
 *
 * Bundles with a different major version are not loaded. Minor versions may
 * only add things that readers of older minor versions can ignore.
 *
 * To be loaded, a bundle is extracted by DeviceUiCache, so that its files can
 * refer to each other as usual.
 */
class QmlBundle
{
public:
    typedef QList<QPair<QString, QByteArray>> FileList;

    static const QString mainFile;

    static bool isBundle(const QByteArray &data);
    static QByteArray pack(const QString &dirPath, QString *error = nullptr);
    static bool unpack(const QByteArray &data, FileList &files, QString *error = nullptr);
};

#endif // QMLBUNDLE_H
