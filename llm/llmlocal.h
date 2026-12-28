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

#ifndef LLMLOCAL_H
#define LLMLOCAL_H

#include <QObject>
#include <QList>
#include <QQueue>
#include <QFile>
#include <QPointer>
#include <QElapsedTimer>
#include <QTimer>
#include <QProcessEnvironment>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <atomic>

class QThread;
class QProcess;

// Language models for the help and the Lisp Assistant that run on this computer: the files to download, where they
// are and how llama-server is started with them. LlmClient starts it for the first request.
class LlmLocal : public QObject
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

    static LlmLocal *instance();

    // If there is a llama-server for this platform
    static bool isSupported() { return !server().url.isEmpty(); }
    static QList<Model> &models();
    static Model model(const QString &id);
    // The ID of a model file that is not from here
    static QString ownId() { return "file"; }
    static QString ownFile();
    // For setUsed, to have no language model at all
    static QString noneId() { return "none"; }
    // Returns an error, or an empty text when the file can be used
    QString setOwnFile(const QString &path);
    static QString path(const Model &model);
    // The archive with llama-server. The version is fixed, as its arguments change over time.
    static File &server();

    static QString dir();
    static bool isInstalled(const QString &id);
    // What is left to download for a model, with llama-server
    static qint64 missingBytes(const QString &id);

    // The model that is used, or one without an ID when the server of the settings or none is used
    static Model used();
    // Also when nothing was chosen and no server was set up
    static bool isNone();
    void setUsed(const QString &id);

    static bool useGpu();
    void setUseGpu(bool use);

    static QString url();
    static QString key();
    static QString program();
    // port 0 is the one of the model
    static QStringList arguments(bool gpu, int port = 0);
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
    // Also for the speed test, which needs the memory and the whole computer
    void stopServers(QString reason);

private:
    explicit LlmLocal(QObject *parent = nullptr);
    ~LlmLocal();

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
    void dropReply();
    void end(const QString &error);
    static QString programIn(const QString &path);
};

// Measures how fast the model that is used reads and writes on the graphics card and on the processor, one after the other
class LlmSpeed : public QObject
{
    Q_OBJECT

public:
    struct Result {
        // Of the graphics card, empty when there is none
        QString name;
        // Tokens per second
        double read = 0.0;
        double write = 0.0;
        QString error;

        bool isValid() const { return read > 0.0 && write > 0.0; }
        // For a question to the help, which sends about 1500 tokens of documentation and gets a short answer
        double questionSeconds() const { return isValid() ? 1500.0 / read + 60.0 / write : 0.0; }
    };

    explicit LlmSpeed(QObject *parent = nullptr);
    ~LlmSpeed();

    bool isRunning() const { return mRunning; }
    void start();
    void stop();

    Result gpu() const { return mGpu; }
    Result cpu() const { return mCpu; }

signals:
    void status(QString text);
    // Not after stop
    void finished();

private:
    QNetworkAccessManager mNet;
    QPointer<QNetworkReply> mReply;
    QPointer<QProcess> mServer;
    QString mLog;
    QTimer mPoll;
    QElapsedTimer mTime;
    Result mGpu;
    Result mCpu;
    bool mRunning = false;
    bool mIsGpu = false;
    int mPort = 0;

    void findGpu();
    void measure(bool gpu);
    void checkReady();
    void ask();
    void done(const QString &error);
    void stopServer();
};

#endif // LLMLOCAL_H
