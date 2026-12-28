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

#include "docarchive.h"
#include "utility.h"
#include "urls.h"

#include <QBuffer>
#include <QDir>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <private/qzipreader_p.h>

static const char *kBuiltIn = ":/documentation/";
static const qint64 kMaxSize = 100 * 1024 * 1024;

// The one in use
QString DocArchive::mRoot = kBuiltIn;

// The ZIP file that GitHub makes of the branch. It has all versions.
QString DocArchive::url()
{
    return Urls::documentation;
}

QString DocArchive::path()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/documentation/main/";
}

/**
 * @brief DocArchive::folder
 * The folder for this version of VESC Tool and the firmware. A version that has none yet uses the one before it.
 *
 * @param dir
 * The folder with all versions, ending with a slash.
 *
 * @return
 * The path of the folder, ending with a slash, or an empty string.
 */
QString DocArchive::folder(const QString &dir)
{
    static const QRegularExpression rx("^\\d+\\.\\d\\d$");
    QString res;
    double best = 0.0;
    for (const auto &name: QDir(dir).entryList(QDir::Dirs)) {
        const double v = name.toDouble();
        if (rx.match(name).hasMatch() && v > best && v < VT_VERSION + 0.001) {
            best = v;
            res = dir + name + "/";
        }
    }
    return res;
}

/**
 * @brief DocArchive::init
 * Use the downloaded documentation when it is newer than what is built in. Has to be called again when it has changed.
 */
void DocArchive::init()
{
    // Nothing is built in when update_documentation.sh was not run before the build
    const Version downloaded = version(path());
    const Version builtIn = version(kBuiltIn);
    const bool isNewer = downloaded.isValid() && (!builtIn.isValid() || downloaded.date > builtIn.date);
    mRoot = isNewer && !folder(path()).isEmpty() ? path() : kBuiltIn;
    // An empty path would be the current folder
    const QString now = folder(mRoot);
    QDir::setSearchPaths("documentation", now.isEmpty() ? QStringList() : QStringList({now}));

    QDir::setSearchPaths("glossary", {mRoot + "glossary/"});

    // Pictures that are only in one of them are found too
    QStringList faq({":/knowledge_base/", QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/knowledge_base/"});
    const QDateTime date = version(faq.last()).date;
    const QDateTime builtInDate = version(faq.first()).date;
    if (date.isValid() && (!builtInDate.isValid() || date > builtInDate)) {
        std::reverse(faq.begin(), faq.end());
    }
    QDir::setSearchPaths("faq", faq);
}

/**
 * @brief DocArchive::version
 * Which commit the documentation is from. Git writes it when it makes an archive.
 *
 * @param dir
 * The folder with all versions, ending with a slash, or the one in use by default.
 */
DocArchive::Version DocArchive::version(const QString &dir)
{
    Version res;
    QFile f(dir + "version.txt");
    if (f.open(QIODevice::ReadOnly)) {
        for (const auto &line: QString::fromUtf8(f.readAll()).split('\n')) {
            const QString value = line.section(' ', 1).trimmed();
            if (line.startsWith("commit ")) {
                res.commit = value;
            } else if (line.startsWith("date ")) {
                res.date = QDateTime::fromString(value, Qt::ISODate);
            }
        }
    }
    return res;
}

// What is at an address, and false when it could not be downloaded
static bool get(const QString &url, int timeoutMs, const QString &dest, QByteArray *data,
                const DocArchive::Progress &progress)
{
    QNetworkAccessManager manager;
    QNetworkRequest request((QUrl(url)));
    // Without any data for this long
    request.setTransferTimeout(timeoutMs);
    QNetworkReply *reply = manager.get(request);

    // Also when nothing comes, so that it can always be stopped
    QTimer timer;
    qint64 received = 0;
    qint64 size = -1;
    QObject::connect(reply, &QNetworkReply::downloadProgress, &timer, [&](qint64 now, qint64 total) {
        received = now;
        size = total;
    });
    QObject::connect(&timer, &QTimer::timeout, reply, [&]() {
        if (progress && !progress(received, size)) {
            reply->abort();
        }
    });
    timer.start(100);

    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    timer.stop();
    Utility::logDownload(reply, dest);

    // It is not finished when VESC Tool is closed meanwhile
    const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError;
    if (ok) {
        *data = reply->readAll();
    }
    reply->abort();
    delete reply;
    return ok;
}

/**
 * @brief DocArchive::newestCommit
 * Ask GitHub for the newest commit of the branch, in the way that git does. The answer is less than 1 kB.
 *
 * @return
 * The commit, or an empty string when it is not known.
 */
QString DocArchive::newestCommit(const Progress &progress)
{
    static const QRegularExpression rx("([0-9a-f]{40}) refs/heads/main\\n");
    QByteArray data;
    get(Urls::documentationCommit, 10000, QString(), &data, progress);
    return rx.match(QString::fromLatin1(data)).captured(1);
}

/**
 * @brief DocArchive::download
 * Download the newest documentation, unless it is already here, and use it when it is newer than what is built in.
 *
 * @return
 * What went wrong, or an empty string.
 */
QString DocArchive::download(const Progress &progress)
{
    // The downloaded one is not in use when a newer one is built in
    const QString newest = newestCommit(progress);
    if (!newest.isEmpty() && (newest == version().commit || newest == version(path()).commit)) {
        return QString();
    }

    QByteArray data;
    if ((progress && !progress(0, -1)) || !get(url(), 30000, path(), &data, progress)) {
        return tr("Download Failed");
    }
    QBuffer buffer(&data);
    buffer.open(QIODevice::ReadOnly);
    return install(&buffer);
}

/**
 * @brief DocArchive::install
 * Unpack the ZIP file of a branch, and use it when it is newer than what is built in. The one from before is kept until all
 * of the new one is here.
 *
 * @return
 * What went wrong, or an empty string.
 */
QString DocArchive::install(QIODevice *zip)
{
    // Next to the one from before, so that it only has to be renamed
    const QString target = QDir::cleanPath(path());
    QDir().mkpath(QFileInfo(target).absolutePath());
    QTemporaryDir tmp(QFileInfo(target).absolutePath() + "/new_XXXXXX");
    if (!tmp.isValid()) {
        return tr("Could not save the documentation");
    }

    QZipReader reader(zip);
    qint64 size = 0;
    for (const auto &info: reader.fileInfoList()) {
        // All files are in a folder with the name of the branch
        const QString name = info.filePath.section('/', 1);
        if (!info.isFile || name.isEmpty()) {
            continue;
        }

        size += info.size;
        if (size > kMaxSize || name != QDir::cleanPath(name) || name.startsWith('/') || name.startsWith("..") ||
                name.contains(':') || name.contains('\\')) {
            return tr("The file is not the documentation of VESC Tool");
        }

        const QByteArray data = reader.fileData(info.filePath);
        QFile f(tmp.filePath(name));
        if (data.size() != info.size || !QDir().mkpath(QFileInfo(f).absolutePath()) ||
                !f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.flush()) {
            return tr("Could not save the documentation");
        }
    }

    // The login page of a WiFi is not a ZIP file, and has nothing in it
    if (!version(tmp.path() + "/").isValid() || !QFile::exists(folder(tmp.path() + "/") + "can/README.md")) {
        return tr("The file is not the documentation of VESC Tool");
    }

    QDir(target).removeRecursively();
    if (!QDir().rename(tmp.path(), target)) {
        init();
        return tr("Could not save the documentation");
    }
    tmp.setAutoRemove(false);
    init();
    return QString();
}
