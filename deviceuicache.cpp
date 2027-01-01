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
#include "qmlbundle.h"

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

const QString singleFile = "ui.qml";
const QString completeMarker = ".complete";
const int uisToKeep = 50;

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
    // Sorting reads the times of all UIs, which would be slow on every connection
    if (dirs.size() <= uisToKeep) {
        return;
    }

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
 * A QML bundle, or the compressed QML of a single-file UI.
 *
 * @param file
 * Set to the path of the file to load the UI from, empty on failure. That is
 * main.qml for a bundle and ui.qml for a single-file UI.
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

    QmlBundle::FileList files;
    auto uiFile = singleFile;
    if (QmlBundle::isBundle(data)) {
        if (!QmlBundle::unpack(data, files, error)) {
            return Result::InvalidData;
        }
        uiFile = QmlBundle::mainFile;
    } else {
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

        files.append(qMakePair(uiFile, qml));
    }

    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (const auto &f: files) {
        // Paths cannot contain NUL, so it keeps path, size and data apart
        hash.addData(f.first.toUtf8() + '\0' + QByteArray::number(f.second.size()) + '\0');
        hash.addData(f.second);
    }

    auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/device_ui";
    auto uiDir = root + "/" + QString::fromLatin1(hash.result().toHex().left(16));
    auto markerPath = uiDir + "/" + completeMarker;

    // Android deletes cache files oldest first when storage runs low, which
    // can leave the marker, touched on every use, without the UI. The user can
    // also have edited the files, or added others, which the UI would find.
    bool extracted = QFileInfo::exists(markerPath) && countFiles(uiDir) == files.size() + 1;
    for (const auto &f: files) {
        QFile existing(uiDir + "/" + f.first);
        extracted = extracted && existing.open(QIODevice::ReadOnly) && existing.readAll() == f.second;
    }

    if (!extracted) {
        // Leftovers of an interrupted extraction or deletion
        QDir(uiDir).removeRecursively();

        for (const auto &f: files) {
            auto path = uiDir + "/" + f.first;
            QDir().mkpath(QFileInfo(path).path());

            // commit() syncs the file to disk before moving it into place, so
            // after a crash it exists either complete or not at all
            QSaveFile out(path);
            if (!out.open(QIODevice::WriteOnly)) {
                return fail(Result::WriteFailed, QString("Could not open %1 for writing").arg(path));
            }

            if (out.write(f.second) != f.second.size() || !out.commit()) {
                return fail(Result::WriteFailed, QString("Could not write %1").arg(path));
            }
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

    file = uiDir + "/" + uiFile;
    return Result::Ok;
}
