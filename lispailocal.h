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

#ifndef LISPAILOCAL_H
#define LISPAILOCAL_H

#include <QObject>
#include <QList>
#include <QQueue>
#include <QFile>
#include <QPointer>
#include <QElapsedTimer>
#include <QProcessEnvironment>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <atomic>

class QThread;
class QProcess;

// Language models for the Lisp Assistant that run on this computer: the files to download, where they are and how
// llama-server is started with them. LispAiClient starts it for the first request.
class LispAiLocal : public QObject
{
    Q_OBJECT

public:
    struct File {
        QString name;
        QString url;
        qint64 size = 0;
        QString sha256;
    };

    struct Model {
        QString id;
        QString name;
        QString info;
        // Each has its own, so that a server with another model is not used by mistake
        int port = 0;
        File file;
    };

    static LispAiLocal *instance();

    // If there is a llama-server for this platform
    static bool isSupported() { return !server().url.isEmpty(); }
    static QList<Model> &models();
    static Model model(const QString &id);
    // The archive with llama-server. The version is fixed, as its arguments change over time.
    static File &server();

    static QString dir();
    static bool isInstalled(const QString &id);
    // What is left to download for a model, with llama-server
    static qint64 missingBytes(const QString &id);

    // The model that the assistant uses, or one without an ID when it uses the server of the settings
    static Model used();
    void setUsed(const QString &id);

    static bool useGpu();
    void setUseGpu(bool use);

    static QString url();
    static QString key();
    static QString program();
    static QStringList arguments(bool gpu);
    static QProcessEnvironment environment();

    bool isBusy() const { return !mId.isEmpty(); }
    QString busyId() const { return mId; }
    void download(const QString &id);
    // The next download goes on from there
    void cancel();
    // Also the part of a download, and llama-server with the last model
    bool remove(const QString &id);
    bool removeAll();

    static QString sizeText(qint64 bytes);

signals:
    // part is from 0.0 to 1.0
    void progress(QString text, double part);
    // error is empty when the model is ready and when the download was canceled
    void finished(QString id, QString error);
    // Servers that run have to stop
    void changed();

private:
    explicit LispAiLocal(QObject *parent = nullptr);
    ~LispAiLocal();

    QNetworkAccessManager mNet;
    QPointer<QNetworkReply> mReply;
    QString mId;
    QQueue<File> mQueue;
    QFile mPart;
    // Of all files, and those that were there when the download started do not count for the speed
    qint64 mTotal = 0;
    qint64 mDone = 0;
    qint64 mReceived = 0;
    QElapsedTimer mTime;
    QElapsedTimer mShown;
    int mRetries = 0;
    QThread *mHash = nullptr;
    std::atomic<bool> mStopHash{false};
    int mHashNum = 0;
    QProcess *mUnpack = nullptr;

    void next();
    void get();
    void receive();
    void replyFinished();
    void verify();
    void fileDone();
    void unpack();
    void unpacked(bool ok, const QString &log);
    void showProgress(const QString &what);
    void end(const QString &error);
    static QString programIn(const QString &path);
};

#endif // LISPAILOCAL_H
