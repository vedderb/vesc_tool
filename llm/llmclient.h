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
#include "llmlog.h"

class QProcess;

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

    // Which server is used, with the environment variables before the settings
    static QString settingUrl();
    static QString settingKey();
    static QString settingModel();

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

    static bool settingStartServer();
    void send();
    void checkHealth();
    void startServerAndSend();
    void processLine(const QByteArray &line);
    void fail(const QString &error);
    void log(const QString &error) const;
};

#endif // LLMCLIENT_H
