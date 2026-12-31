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

#ifndef DEVICEFILES_H
#define DEVICEFILES_H

#include <QElapsedTimer>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <functional>
#include "commands.h"

// Downloads, uploads and cleans up many files on the connected device. The functions wait in event loops as the file functions
// of Commands do, and return what went wrong or an empty string. They stop when another device is selected after list().
class DeviceFiles : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Commands *commands MEMBER mCommands)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // Of all files together, 0 to 1. Negative when it is not known.
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double bytesPerSec READ bytesPerSec NOTIFY progressChanged)
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY progressChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit DeviceFiles(QObject *parent = nullptr) : QObject(parent) {}

    QString status() const { return mStatus; }
    bool busy() const { return mBusy; }
    double progress() const { return mTotal > 0 ? qMin(double(mShown) / mTotal, 1.0) : -1.0; }
    double bytesPerSec() const { return mInBytes && mShownMs > 0 ? mShown * 1000.0 / mShownMs : 0.0; }
    int secondsLeft() const { return mShown > 0 ? qMax(0, qRound((mTotal - mShown) * mShownMs / 1000.0 / mShown)) : -1; }

    Q_INVOKABLE QVariantList list(const QString &dir);
    Q_INVOKABLE QString download(const QVariantList &files, const QUrl &target);
    Q_INVOKABLE QString downloadZip(const QString &dir, const QVariantList &files, const QUrl &target);
    Q_INVOKABLE QString upload(const QList<QUrl> &files, const QString &dir);
    Q_INVOKABLE QString remove(const QStringList &paths);
    Q_INVOKABLE QString mkdir(const QString &path);
    Q_INVOKABLE QVariantList standingLogs(const QString &dir);
    Q_INVOKABLE QStringList fileNames(const QList<QUrl> &files);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void deviceChanged();
    Q_INVOKABLE bool cancelled() const { return mCancel; }

    struct LogInfo {
        bool standing = false;
        bool shortLog = false;
        QString text;
    };
    // The rows can be samples of the log, in order
    static LogInfo logInfo(const QByteArray &header, const QList<QByteArray> &rows);
    static bool hasCounter(const QByteArray &header);

signals:
    void statusChanged();
    void busyChanged();
    void progressChanged();

private:
    struct File {
        QString path;
        qint32 size;
    };

    Commands *mCommands = nullptr;
    QString mStatus;
    bool mBusy = false;
    bool mCancel = false;
    int mDevice = -1;
    QElapsedTimer mTimer;
    bool mInBytes = true; // Or in files
    qint64 mTotal = 0;
    qint64 mDone = 0; // Files that are complete
    qint64 mShown = 0;
    qint64 mShownMs = 0;

    int device() const { return mCommands->getSendCan() ? mCommands->getCanSendId() : -1; }
    bool stopped() const { return mCancel || device() != mDevice; }
    QString stopReason() const;
    void setStatus(const QString &status);
    void startProgress(qint64 total, bool inBytes = true);
    void showProgress(qint64 done);
    QString run(const std::function<QString()> &job);
    QList<File> filesIn(const QString &dir);
    bool isGone(const QString &path);
    QString read(const File &file, QByteArray &data);
    QByteArray readAt(const QString &path, qint32 offset, qint32 &end);
    bool sampleLog(const File &file, QByteArray &header, QList<QByteArray> &rows);
};

#endif // DEVICEFILES_H
