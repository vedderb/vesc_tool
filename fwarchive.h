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

#ifndef FWARCHIVE_H
#define FWARCHIVE_H

#include <QObject>
#include <QSet>
#include <QStringList>
#include <functional>

// The firmwares that can be uploaded. They are downloaded as one file, with a resource file for every version and one for
// VESC Express. Each of those is compressed as a whole, which makes them about 30 times smaller, as the firmwares of a
// version are nearly the same. The ones in use are unpacked next to that file, and loaded in
//   ://res/firmwares         the version of this VESC Tool
//   ://res/firmwares_esp     VESC Express
//   ://fw_archive/<version>  an older version, one at a time
class FwArchive : public QObject
{
    Q_OBJECT

public:
    static FwArchive *instance();

    // Returns what went wrong, or an empty string when the firmwares of this version are loaded. Events are handled
    // meanwhile.
    QString download(std::function<void(const QString &text, double progress)> progress);
    // Before the files are removed
    void unload();

    // The newest first
    QStringList oldVersions() const;
    // True when the firmwares of that version are loaded. When they have to be unpacked first, changed tells when they are.
    bool loadOld(const QString &version);
    // CHANGELOG.md or CHANGELOG_EXPRESS.md as it was downloaded, or an empty string
    QString changelog(const QString &file) const;

signals:
    // The firmwares in one of the folders above are others, or there are none any more
    void changed();
    // Such as when the disk is full
    void unpackFailed(const QString &name);

private:
    explicit FwArchive(QObject *parent);

    QSet<QString> mLoaded;
    QSet<QString> mUnpacking;
    QString mOld; // The older version that was asked for last

    bool load(const QString &name);
};

#endif // FWARCHIVE_H
