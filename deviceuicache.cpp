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

#include "deviceuicache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

namespace {

const QString uiFile = "ui.qml";
const QString completeMarker = ".complete";
const int uisToKeep = 20;

int countFiles(const QString &dir)
{
    int count = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        count++;
    }

    return count;
}

void removeOldUis(const QString &root, const QString &current)
{
    auto lastUsed = [](const QFileInfo &dir) {
        return QFileInfo(dir.absoluteFilePath() + "/" + completeMarker).lastModified();
    };

    auto dirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(dirs.begin(), dirs.end(), [&](const QFileInfo &a, const QFileInfo &b) {
        return lastUsed(a) > lastUsed(b);
    });

    for (int i = uisToKeep; i < dirs.size(); i++) {
        if (dirs.at(i).absoluteFilePath() != QFileInfo(current).absoluteFilePath()) {
            QDir(dirs.at(i).absoluteFilePath()).removeRecursively();
        }
    }
}

}

/**
 * @brief DeviceUiCache::extract
 * Extracts a UI from its QMLUI data, as stored on the VESC, into the cache
 * directory. The directory of the UI is only written when its content is
 * missing or changed. Only the most recently used UIs are kept.
 *
 * @param data
 * The compressed QML of the UI.
 *
 * @param file
 * Set to the path of the extracted QML file, empty on failure.
 *
 * @param error
 * Set to the reason of the failure, if any.
 *
 * @return
 * Ok, InvalidData when the data is not a UI, or WriteFailed when the UI could
 * not be stored.
 */
DeviceUiCache::Result DeviceUiCache::extract(const QByteArray &data, QString &file, QString *error)
{
    auto fail = [error](Result result, const QString &msg) {
        if (error) {
            *error = msg;
        }
        return result;
    };

    file.clear();

    // qUncompress() validates the data by checking the zlib checksum
    auto qml = qUncompress(data);
    auto text = QString::fromUtf8(qml);
    if (text.trimmed().isEmpty() || text.contains(QChar::Null) || !qml.isValidUtf8()) {
        return fail(Result::InvalidData, "Invalid QML UI data");
    }

    // ApplicationWindow.overlay is gone in Qt 6. Popups of older packages
    // would open on their page, out of view while their dim blocks the app.
    // Older controls imports (e.g. Luna's 2.2) don't expose Overlay either.
    if (text.contains("ApplicationWindow.overlay")) {
        qWarning() << "ApplicationWindow.overlay is deprecated, use Overlay.overlay instead";
        text.prepend("import QtQuick.Controls as VescControls;");
        text.replace("ApplicationWindow.overlay", "VescControls.Overlay.overlay");
        qml = text.toUtf8();
    }

    auto hash = QCryptographicHash::hash(qml, QCryptographicHash::Sha1).toHex().left(16);
    auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/device_ui";
    auto uiDir = root + "/" + QString::fromLatin1(hash);
    auto uiPath = uiDir + "/" + uiFile;
    auto markerPath = uiDir + "/" + completeMarker;

    // Android deletes cache files oldest first when storage runs low, which
    // can leave the marker, touched on every use, without the UI. The user can
    // also have edited the file, or added others, which the UI would find.
    QFile existing(uiPath);
    bool extracted = QFileInfo::exists(markerPath) && countFiles(uiDir) == 2 &&
            existing.open(QIODevice::ReadOnly) && existing.readAll() == qml;
    existing.close();

    if (!extracted) {
        // Leftovers of an interrupted extraction or deletion
        QDir(uiDir).removeRecursively();
        QDir().mkpath(uiDir);

        // commit() syncs the file to disk before moving it into place, so after
        // a crash it exists either complete or not at all
        QSaveFile out(uiPath);
        if (!out.open(QIODevice::WriteOnly)) {
            return fail(Result::WriteFailed, QString("Could not open %1 for writing").arg(uiPath));
        }

        if (out.write(qml) != qml.size() || !out.commit()) {
            return fail(Result::WriteFailed, QString("Could not write %1").arg(uiPath));
        }
    }

    // Written last, and on every use to keep track of when the UI was last
    // used.
    QFile marker(markerPath);
    if (!marker.open(QIODevice::WriteOnly)) {
        return fail(Result::WriteFailed, QString("Could not open %1 for writing").arg(markerPath));
    }
    marker.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
    marker.close();

    removeOldUis(root, uiDir);

    file = uiPath;
    return Result::Ok;
}
