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

#include "devicefiles.h"

#include <QCollator>
#include <QDirIterator>
#include <QEventLoop>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryFile>
#include <QTimer>
#include <numeric>
#include <private/qzipwriter_p.h>

static QString localPath(const QUrl &url)
{
    // Android has content:// URLs, which QFile opens as they are
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

static QString join(const QString &dir, const QString &name)
{
    return dir.isEmpty() || dir.endsWith('/') ? dir + name : dir + "/" + name;
}

QString DeviceFiles::stopReason() const
{
    return mCancel ? tr("Cancelled") : tr("Another device was selected");
}

void DeviceFiles::setStatus(const QString &status)
{
    mStatus = status;
    emit statusChanged();
}

void DeviceFiles::startProgress(qint64 total, bool inBytes)
{
    mInBytes = inBytes;
    mTotal = total;
    mDone = mShown = mShownMs = 0;
    mTimer.start();
    emit progressChanged();
}

void DeviceFiles::showProgress(qint64 done)
{
    // Each update draws the window again, which takes much of the processor on computers without a GPU
    if (mTotal > 0 && mTimer.elapsed() - mShownMs >= 250) {
        mShown = done;
        mShownMs = mTimer.elapsed();
        emit progressChanged();
    }
}

QString DeviceFiles::run(const std::function<QString()> &job)
{
    if (mBusy) {
        return tr("Another transfer is running");
    }

    mCancel = false;
    mBusy = true;
    emit busyChanged();
    startProgress(0);
    const auto conn = connect(mCommands, &Commands::fileProgress, this, [this](int32_t prog) {
        if (mInBytes) {
            showProgress(mDone + prog);
        }
    });
    auto guard = qScopeGuard([this, conn] {
        disconnect(conn);
        mBusy = false;
        setStatus("");
        emit busyChanged();
    });
    return job();
}

void DeviceFiles::cancel()
{
    // The progress is set to 0, and a page that cancels on progress would get here again
    if (mBusy && !mCancel) {
        mCancel = true;
        mCommands->fileBlockCancel();
    }
}

void DeviceFiles::deviceChanged()
{
    cancel();
    mDevice = -2;
}

QVariantList DeviceFiles::list(const QString &dir)
{
    QVariantList dirs, files;
    run([&]() {
        mDevice = device();
        for (const auto &f: mCommands->fileBlockList(dir, true)) {
            const auto e = f.value<FILE_LIST_ENTRY>();
            if (e.name != "." && e.name != "..") {
                (e.isDir ? dirs : files).append(QVariantMap{{"name", e.name}, {"isDir", e.isDir}, {"size", e.size}, {"path", join(dir, e.name)}});
            }
        }
        return QString();
    });
    return dirs + files;
}

QList<DeviceFiles::File> DeviceFiles::filesIn(const QString &dir)
{
    QList<File> res;
    if (stopped()) {
        return res;
    }

    setStatus(dir);
    for (const auto &f: mCommands->fileBlockList(dir)) {
        const auto e = f.value<FILE_LIST_ENTRY>();
        if (e.name == "." || e.name == "..") {
            continue;
        }
        if (e.isDir) {
            res.append(filesIn(join(dir, e.name)));
        } else {
            res.append({join(dir, e.name), e.size});
        }
    }
    return res;
}

QString DeviceFiles::read(const File &file, QByteArray &data)
{
    if (stopped()) {
        return stopReason();
    }

    data = mCommands->fileBlockRead(file.path);
    if (stopped()) {
        return stopReason();
    }
    return data.isEmpty() && file.size > 0 ? tr("Could not read %1").arg(file.path) : QString();
}

QString DeviceFiles::download(const QVariantList &files, const QUrl &target)
{
    return run([&]() {
        const auto f = files.value(0).toMap();
        QByteArray data;
        setStatus(f["name"].toString());
        startProgress(f["size"].toInt());
        const QString error = read({f["path"].toString(), f["size"].toInt()}, data);
        if (!error.isEmpty()) {
            return error;
        }

        QFile file(localPath(target));
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.flush() ?
                    QString() : tr("Could not write the file: %1").arg(file.errorString());
    });
}

QString DeviceFiles::downloadZip(const QString &dir, const QVariantList &files, const QUrl &target)
{
    return run([&]() {
        QList<File> all;
        for (const auto &v: files) {
            const auto f = v.toMap();
            const QString path = f["path"].toString();
            if (f["isDir"].toBool()) {
                all.append(filesIn(path));
            } else {
                all.append({path, f["size"].toInt()});
            }
        }

        // Copied when it is complete, so that a download that fails does not replace an older file
        QTemporaryFile tmp;
        if (!tmp.open()) {
            return tmp.errorString();
        }

        startProgress(std::accumulate(all.begin(), all.end(), qint64(0), [](qint64 sum, const File &f) { return sum + f.size; }));
        QZipWriter zip(&tmp);
        int num = 0;
        for (const auto &f: all) {
            setStatus(tr("%1 of %2: %3").arg(++num).arg(all.size()).arg(f.path.section('/', -1)));
            QByteArray data;
            const QString error = read(f, data);
            if (!error.isEmpty()) {
                return error;
            }
            mDone += f.size;
            showProgress(mDone);
            zip.addFile(f.path.mid(join(dir, "").size()), data);
        }
        // The loop does not run when the folders could not be listed
        if (stopped()) {
            return stopReason();
        }
        zip.close(); // Closes tmp too

        QFile file(localPath(target));
        bool ok = zip.status() == QZipWriter::NoError && tmp.open() && file.open(QIODevice::WriteOnly);
        while (ok && !tmp.atEnd()) {
            const QByteArray part = tmp.read(1024 * 1024);
            ok = !part.isEmpty() && file.write(part) == part.size();
        }
        return ok && file.flush() ? QString() : tr("Could not write the ZIP file: %1").arg(file.errorString());
    });
}

QStringList DeviceFiles::fileNames(const QList<QUrl> &files)
{
    QStringList res;
    for (const auto &url: files) {
        res.append(QFileInfo(localPath(url)).fileName());
    }
    return res;
}

QString DeviceFiles::upload(const QList<QUrl> &files, const QString &dir)
{
    return run([&]() {
        QStringList dirs;
        QList<QPair<QString, QString>> all;
        for (const auto &url: files) {
            const QString path = localPath(url);
            const QFileInfo info(path);
            const QString target = join(dir, info.fileName());
            if (!info.isDir()) {
                all.append({path, target});
                continue;
            }

            dirs.append(target);
            QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString sub = it.next();
                const QString subTarget = join(target, QDir(path).relativeFilePath(sub));
                if (it.fileInfo().isDir()) {
                    dirs.append(subTarget);
                } else {
                    all.append({sub, subTarget});
                }
            }
        }

        // Fails for those that exist, and writing the files shows if one is missing
        for (const auto &d: dirs) {
            if (stopped()) {
                return stopReason();
            }
            setStatus(d);
            mCommands->fileBlockMkdir(d);
        }

        startProgress(std::accumulate(all.begin(), all.end(), qint64(0), [](qint64 sum, const auto &f) { return sum + QFileInfo(f.first).size(); }));
        int num = 0;
        for (const auto &f: all) {
            if (stopped()) {
                return stopReason();
            }

            const QString name = f.second.section('/', -1);
            setStatus(tr("%1 of %2: %3").arg(++num).arg(all.size()).arg(name));
            QFile file(f.first);
            if (!file.open(QIODevice::ReadOnly)) {
                return tr("Could not read %1").arg(name);
            }
            if (!mCommands->fileBlockWrite(f.second, file.readAll())) {
                const QString reason = stopped() ? stopReason() : tr("Could not write it.");
                // The firmware keeps the file open, and removing it like that can damage other files. Writing an empty file closes it.
                if (device() == mDevice && mCommands->fileBlockWrite(f.second, QByteArray()) && mCommands->fileBlockRemove(f.second)) {
                    return tr("%1 was not uploaded. %2").arg(name, reason);
                }
                return tr("%1 is not complete on the device. %2").arg(name, reason);
            }
            mDone += file.size();
            showProgress(mDone);
        }
        return QString();
    });
}

/**
 * @brief DeviceFiles::isGone
 * Large folders take longer to remove than Commands waits. The request is then sent again, and that one fails.
 */
bool DeviceFiles::isGone(const QString &path)
{
    // Empty when there was no reply too
    const auto files = mCommands->fileBlockList(path.section('/', 0, -2));
    return !files.isEmpty() && std::none_of(files.begin(), files.end(), [&](const QVariant &f) {
        return f.value<FILE_LIST_ENTRY>().name == path.section('/', -1);
    });
}

QString DeviceFiles::remove(const QStringList &paths)
{
    return run([&]() {
        int num = 0;
        for (const auto &p: paths) {
            if (stopped()) {
                return stopReason();
            }
            setStatus(tr("%1 of %2: %3").arg(++num).arg(paths.size()).arg(p.section('/', -1)));
            if (!mCommands->fileBlockRemove(p) && !isGone(p)) {
                return tr("Could not delete %1").arg(p);
            }
        }
        return QString();
    });
}

QString DeviceFiles::mkdir(const QString &path)
{
    return run([&]() {
        if (stopped()) {
            return stopReason();
        }
        return mCommands->fileBlockMkdir(path) ? QString() : tr("Could not make the folder %1").arg(path);
    });
}

QByteArray DeviceFiles::readAt(const QString &path, qint32 offset, qint32 &end)
{
    // The firmware goes on in the file that it has open when the offset is where the last read ended, even for another path
    if (offset > 0 && offset == end) {
        offset--;
    }

    QByteArray res;
    for (int i = 0;i < 3 && res.isEmpty() && !stopped();i++) {
        QEventLoop loop;
        QTimer::singleShot(1500, &loop, &QEventLoop::quit);
        connect(mCommands, &Commands::fileReadRx, &loop, [&](qint32 offsetRx, qint32, const QByteArray &data) {
            if (offsetRx == offset) {
                res = data;
                loop.quit();
            }
        });
        mCommands->fileRead(path, offset);
        loop.exec();
    }
    end = offset + res.size();
    return res;
}

/**
 * @brief DeviceFiles::sampleLog
 * Get the header and some rows of a log. Reading all of a long log takes minutes over BLE.
 */
bool DeviceFiles::sampleLog(const File &file, QByteArray &header, QList<QByteArray> &rows)
{
    const int samples = 12;
    qint32 end = -1;
    QByteArray start;
    while (start.count('\n') < 2 && start.size() < file.size) {
        // From the start of the last part, as going on from its end is what readAt avoids
        const QByteArray part = readAt(file.path, start.size(), end);
        if (part.isEmpty()) {
            return false;
        }
        start = start.left(end - part.size()) + part;
    }

    QList<QByteArray> lines = start.split('\n');
    header = lines.takeFirst().trimmed();
    const qint32 rowSize = lines.isEmpty() ? 0 : lines.first().size() + 1;

    if (!hasCounter(header) || file.size < start.size() + samples * 2 * rowSize) {
        QByteArray data;
        if (!read(file, data).isEmpty()) {
            return false;
        }
        rows = data.split('\n');
        rows.removeFirst();
        return true;
    }

    rows.append(lines.first());
    for (int i = 1;i <= samples;i++) {
        // The last one has the last row, also when that is longer than the first
        const qint32 offset = start.size() + qint64(file.size - start.size() - 3 * rowSize) * i / samples;
        QByteArray part;
        while ((part.count('\n') < 2 || i == samples) && offset + part.size() < file.size) {
            const QByteArray more = readAt(file.path, offset + part.size(), end);
            if (more.isEmpty()) {
                return false;
            }
            part = part.left(end - more.size() - offset) + more;
        }
        QList<QByteArray> found = part.split('\n');
        rows.append(found.mid(1, found.size() - 2));
    }
    return true;
}

static QByteArray columnKey(const QByteArray &column)
{
    return column.split(':').first().toLower();
}

/**
 * @brief DeviceFiles::hasCounter
 * If a column counts the distance. Then some rows are enough to see if there was movement between them.
 */
bool DeviceFiles::hasCounter(const QByteArray &header)
{
    for (const auto &c: header.split(';')) {
        const QByteArray key = columnKey(c);
        if (key.startsWith("trip_vesc") || key.startsWith("tacho_")) {
            return true;
        }
    }
    return false;
}

DeviceFiles::LogInfo DeviceFiles::logInfo(const QByteArray &header, const QList<QByteArray> &rows)
{
    LogInfo res;
    const QList<QByteArray> columns = header.split(';');
    bool known = false, moved = false;
    double timeFirst = -1.0, timeLast = -1.0;
    int days = 0;
    QString voltage;
    const bool empty = std::all_of(rows.begin(), rows.end(), [](const QByteArray &r) { return r.trimmed().isEmpty(); });

    for (int c = 0;c < columns.size();c++) {
        const QByteArray key = columnKey(columns.at(c));
        const QList<QByteArray> parts = columns.at(c).split(':');
        const QByteArray unit = parts.value(2).toLower();
        const bool isPos = key == "gnss_lat" || key == "gnss_lon";

        double first = 0.0, last = 0.0, min = 0.0, max = 0.0;
        int drops = 0;
        bool any = false;
        for (const auto &r: rows) {
            const QList<QByteArray> values = r.trimmed().split(';');
            bool ok = false;
            const double v = values.size() == columns.size() ? values.at(c).toDouble(&ok) : 0.0;
            // Without a position it is 0
            if (!ok || (isPos && v == 0.0)) {
                continue;
            }
            first = any ? first : v;
            min = any ? qMin(min, v) : v;
            max = any ? qMax(max, v) : v;
            drops += any && v < last;
            last = v;
            any = true;
        }
        if (!any) {
            continue;
        }

        double limit = 0.0, change = max - min;
        if (key.startsWith("trip_vesc") || key.startsWith("tacho_")) {
            limit = 20.0; // m
        } else if (isPos) {
            limit = 0.0005; // About 50 m, as the position moves some when standing still too
        } else if (unit == "km/h" || key.startsWith("kmh") || key == "gnss_gvel" || key == "speed_meters_per_sec") {
            limit = 3.0;
            change = qMax(qAbs(min), qAbs(max));
        } else if (key == "rpm" || key == "erpm") {
            limit = 500.0;
            change = qMax(qAbs(min), qAbs(max));
        } else if (key == "t_day" || (key == "ms_today" && timeFirst < 0.0)) {
            const double scale = key == "ms_today" ? 1000.0 : 1.0;
            timeFirst = first / scale;
            timeLast = last / scale;
            days = drops;
        } else if (voltage.isEmpty() && (key == "input voltage" || key == "input_voltage" || key == "bms_v_tot")) {
            voltage = QString("%1 V → %2 V").arg(first, 0, 'f', 1).arg(last, 0, 'f', 1);
        }

        if (limit > 0.0) {
            known = true;
            moved = moved || change > limit;
        }
    }

    if (empty) {
        // Other CSV files do not have this header
        res.standing = header.isEmpty() || columns.size() > 1;
        res.shortLog = true;
        res.text = tr("Empty");
        return res;
    }

    res.standing = known && !moved;
    res.text = tr("No movement");
    if (timeFirst >= 0.0) {
        // It starts from 0 again at midnight, so the first and last time are not enough for a log of a day or more
        const int sec = int(timeLast - timeFirst + days * 86400.0);
        res.shortLog = sec < 60;
        res.text += " · " + (sec < 60 ? tr("%1 s").arg(sec) : sec < 3600 ? tr("%1 min").arg(sec / 60) :
                                        tr("%1 h %2 min").arg(sec / 3600).arg(sec / 60 % 60));
    }
    if (!voltage.isEmpty()) {
        res.text += " · " + voltage;
    }
    return res;
}

/**
 * @brief DeviceFiles::standingLogs
 * Find the logs without movement in a folder and those in it. Only the ones that are safe to remove are suggested, as a long
 * log without movement can be there for the voltage or the cell balancing.
 */
QVariantList DeviceFiles::standingLogs(const QString &dir)
{
    QVariantList res;
    run([&]() {
        QList<File> logs = filesIn(dir);
        logs.removeIf([](const File &f) { return !f.path.endsWith(".csv", Qt::CaseInsensitive); });
        QCollator order;
        order.setNumericMode(true);
        std::sort(logs.begin(), logs.end(), [&](const File &a, const File &b) { return order.compare(a.path, b.path) < 0; });

        // The last number of each kind of log in each folder can be the one that is recorded now
        const auto kind = [](const File &f) {
            static const QRegularExpression number("\\d[^/]*$");
            return QString(f.path).remove(number);
        };
        QMap<QString, QString> newestLogs;
        for (const auto &f: logs) {
            newestLogs[kind(f)] = f.path;
        }

        // Not in bytes, as only some rows of most logs are read
        startProgress(logs.size(), false);
        for (int i = 0;i < logs.size() && !stopped();i++) {
            showProgress(i);
            const File &f = logs.at(i);
            setStatus(tr("%1 of %2: %3").arg(i + 1).arg(logs.size()).arg(f.path.section('/', -1)));
            QByteArray header;
            QList<QByteArray> rows;
            if (f.size > 0 && !sampleLog(f, header, rows)) {
                continue;
            }

            const LogInfo info = logInfo(header, rows);
            if (!info.standing) {
                continue;
            }

            const bool newest = newestLogs[kind(f)] == f.path;
            res.append(QVariantMap{{"path", f.path}, {"size", f.size}, {"suggested", info.shortLog && !newest}, {"newest", newest},
                                   {"text", newest ? info.text + " · " + tr("newest log") : info.text}});
        }

        if (stopped()) {
            res.clear();
        }
        return QString();
    });
    return res;
}
