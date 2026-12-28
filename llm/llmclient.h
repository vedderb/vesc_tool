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

#ifndef LLMCLIENT_H
#define LLMCLIENT_H

#include <QObject>
#include <QString>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QElapsedTimer>
#include <QTimer>

class QProcess;

// The language model as the help panel and the Lisp assistant use it: the client of its server, and the log of
// what it is asked. The settings have the names of the Lisp assistant, which they were made for.

// Files with what the assistant is asked and what it answers, for finding out why an answer was not good. They are
// only written when the setting lispAi/log is on. Each run of VESC Tool that asks something writes a file of its
// own in a folder of the data of VESC Tool, and LISPAI_LOG names one file in place of that, or turns it off when
// it is empty. Each line is a JSON object with the time and a kind: request is what the user asked, model is one
// request to the model with all its messages and what came back, answer is what the user got with the result of
// the check and the trial run, inLisp is that a program in C could not be used and is asked for in LispBM, and
// failed is an error in place of an answer. The files that end with _code are those of the Lisp Assistant, and those
// that end with _help are of the questions to the help, see LlmHelpLog. Only the file of LISPAI_LOG has both.
// The messages have the code of the user in them, and never the key of the server.
class LlmLog
{
public:
    // What the Lisp Assistant asks, and the questions to the help
    enum Type { Code, Help };

    static bool enabled();
    static void setEnabled(bool on);
    // For a run that only LISPAI_LOG turns the log on for, as the options that scripts use are not what the user asked
    static void ignoreSetting();
    // The folder of the files. The oldest are removed when it has more than 200 MB.
    static QString dir();
    // The file of this run, which starts a new one at 20 MB
    static QString file(Type type = Code);
    static void add(const QString &kind, const QJsonObject &entry, Type type = Code);
    // The same also when the log is off, for what the user writes to be kept. Returns false when that failed.
    static bool write(const QString &kind, QJsonObject entry, Type type);
    // The names of all files, and of those of a type, with the oldest first
    static QStringList files();
    static QStringList files(Type type);
    // For the settings: how many files there are and how large they are together, removing them, and writing them to a
    // zip file, which is false when that failed
    static int count(qint64 *bytes = nullptr, const QStringList &names = files());
    static void clear(const QStringList &names = files());
    static bool exportZip(const QString &path, const QStringList &names = files());

private:
    static QString ending(Type type);

    static bool mIgnoreSetting;
};

// A client for the chat completions of an OpenAI-compatible server, such as llama-server of llama.cpp,
// Ollama or LM Studio. It can start llama-server itself with a model file.
class LlmClient : public QObject
{
    Q_OBJECT

public:
    explicit LlmClient(QObject *parent = nullptr);
    ~LlmClient();

    // temperature overrides the one in the settings when it is not negative. frequencyPenalty keeps text from repeating
    // itself. It is not for code, which has to.
    void chat(const QJsonArray &messages, double temperature = -1.0, double frequencyPenalty = 0.0);
    void abort();
    bool isBusy() const { return !mReply.isNull() || mWaitingForServer; }
    // If the last answer ended at the longest answer of the settings or at the end of the context
    bool cutOff() const { return mCutOff; }
    void stopServer();
    // For what can wait: a request of this client is stopped when another one asks something, and gaveWay is emitted. It
    // is not written to the log either, which is about the questions of the user.
    void setGivesWay(bool on) { mGivesWay = on; }
    // Without this a request fails when the model on this computer does not run already
    void setStartsServer(bool on) { mStartsServer = on; }
    // If any client waits for an answer
    static bool isAnyBusy();
    // Which files of the log the requests are in
    void setLogType(LlmLog::Type type) { mLogType = type; }

    static QString settingUrl();
    static bool settingStartServer();

    // Looks if there is a model to use, without starting one
    void checkAvailable();

signals:
    // name is empty when there is none
    void available(QString name, bool onThisComputer);
    void status(QString text);
    void token(QString text);
    void finished(QString text, QString error);
    void gaveWay();

private:
    QNetworkAccessManager mNet;
    QPointer<QNetworkReply> mReply;
    QPointer<QNetworkReply> mHealthReply;
    QPointer<QNetworkReply> mModelsReply;
    QProcess *mServer = nullptr;
    QString mServerLog;
    QByteArray mBuffer;
    QByteArray mOther;
    QString mText;
    bool mInThink = false;
    bool mThought = false;
    bool mCutOff = false;
    QString mStreamError;
    QJsonArray mPending;
    double mTemperature = -1.0;
    double mFrequencyPenalty = 0.0;
    bool mWaitingForServer = false;
    // The local model did not start on the graphics card
    bool mNoGpu = false;
    QTimer mHealthTimer;
    QElapsedTimer mServerStarted;
    QElapsedTimer mRequestTime;
    QString mStats;
    LlmLog::Type mLogType = LlmLog::Code;
    bool mGivesWay = false;
    bool mStartsServer = true;
    static QList<LlmClient*> mClients;

    void send();
    void checkHealth();
    void startServerAndSend();
    void processLine(const QByteArray &line);
    void fail(const QString &error);
    void log(const QString &error) const;
};

#endif // LLMCLIENT_H
