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

#include "fwarchive.h"
#include "utility.h"
#include "urls.h"
#include "zstd/zstdif.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QResource>
#include <QStandardPaths>

static const QString kPacked = "res_fw_all.rcc";
static const QString kExpress = "esp32";

static QString path(const QString &file)
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/firmware/" + file;
}

static QString latest()
{
    return QString::number(VT_VERSION, 'f', 2);
}

// Where the firmwares of that name are loaded
static QString root(const QString &name)
{
    return name == latest() ? "/res/firmwares" : name == kExpress ? "/res/firmwares_esp" : "/fw_archive/" + name;
}

FwArchive *FwArchive::instance()
{
    static FwArchive *archive = new FwArchive(qApp);
    return archive;
}

FwArchive::FwArchive(QObject *parent) : QObject(parent)
{
    // The older version from the last time
    const auto files = QDir(path("")).entryList({"*.rcc"}, QDir::Files);
    for (const auto &file: files) {
        if (file != kPacked && file != latest() + ".rcc" && file != kExpress + ".rcc") {
            QFile::remove(path(file));
        }
    }

    QResource::registerResource(path(kPacked));
    load(latest());
    load(kExpress);
}

QString FwArchive::download(std::function<void(const QString &, double)> progress)
{
    const QString error = Utility::downloadResource(Urls::firmware, path(kPacked),
                                                    [progress](qint64 received, qint64 total) {
        progress(tr("Downloading firmware"), total > 0 ? double(received) / double(total) : 0.0);
    });
    if (!error.isEmpty()) {
        return error;
    }

    // What was unpacked before is out of date
    unload();
    QResource::registerResource(path(kPacked));
    for (const auto &name: {latest(), kExpress, mOld}) {
        QFile::remove(path(name + ".rcc"));
    }

    progress(tr("Unpacking firmware"), 0.99);
    bool ok = true;
    QEventLoop loop;
    auto check = [this, &loop]() {
        if (mUnpacking.isEmpty()) {
            loop.quit();
        }
    };
    connect(this, &FwArchive::changed, &loop, check);
    connect(this, &FwArchive::unpackFailed, &loop, [&ok, check]() {
        ok = false;
        check();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, &loop, &QEventLoop::quit);
    load(latest());
    load(kExpress);
    if (!mUnpacking.isEmpty()) {
        loop.exec();
    }
    return ok ? QString() : tr("Could not unpack the firmware");
}

void FwArchive::unload()
{
    for (const auto &name: std::as_const(mLoaded)) {
        QResource::unregisterResource(path(name + ".rcc"), root(name));
    }
    mLoaded.clear();
    QResource::unregisterResource(path(kPacked));
}

QStringList FwArchive::oldVersions() const
{
    QStringList res;
    const auto files = QDir("://fw_all").entryInfoList({"*.zst"}, QDir::Files);
    for (const auto &fi: files) {
        const QString name = fi.fileName().section(".rcc", 0, 0);
        if (name != kExpress && name.toDouble() < latest().toDouble()) {
            res.append(name);
        }
    }
    std::sort(res.begin(), res.end(), [](const QString &a, const QString &b) { return a.toDouble() > b.toDouble(); });
    return res;
}

bool FwArchive::loadOld(const QString &version)
{
    // One at a time, as each takes 100 MB when it is unpacked
    if (mOld != version && mLoaded.remove(mOld)) {
        QResource::unregisterResource(path(mOld + ".rcc"), root(mOld));
        QFile::remove(path(mOld + ".rcc"));
    }
    mOld = version;
    return load(version);
}

QString FwArchive::changelog(const QString &file) const
{
    QFile f("://fw_all/" + file);
    return f.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(f.readAll()) : QString();
}

bool FwArchive::load(const QString &name)
{
    const QString packed = "://fw_all/" + name + ".rcc.zst";
    const QString file = path(name + ".rcc");
    auto add = [this, name, file]() {
        if (QFile::exists(file) && QResource::registerResource(file, root(name))) {
            mLoaded.insert(name);
        }
        return mLoaded.contains(name);
    };

    if (mLoaded.contains(name)) {
        return true;
    }
    if (mUnpacking.contains(name) || !QFile::exists(packed)) {
        return false;
    }
    if (add()) {
        return true;
    }

    mUnpacking.insert(name);
    ZstdIf::unpack(packed, file, this, [this, name, packed, file, add](bool ok) {
        mUnpacking.remove(name);
        // Another older version can have been chosen, or the files removed meanwhile
        const bool isWanted = name == latest() || name == kExpress || name == mOld;
        if (!isWanted || !QFile::exists(packed)) {
            QFile::remove(file);
        } else if (!ok || !add()) {
            emit unpackFailed(name);
            return;
        }
        emit changed();
    });
    return false;
}
