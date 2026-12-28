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

#include "llmclient.h"
#include "llmlocal.h"
#include <QFileInfo>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QNetworkRequest>
#include <QProcess>

QList<LlmClient*> LlmClient::mClients;

static bool isHere(const QUrl &url)
{
    return url.host() == "127.0.0.1" || url.host() == "localhost";
}

LlmClient::LlmClient(QObject *parent) : QObject(parent)
{
    mClients.append(this);
    mHealthTimer.setInterval(500);
    connect(&mHealthTimer, &QTimer::timeout, this, &LlmClient::checkHealth);
    connect(LlmLocal::instance(), &LlmLocal::changed, this, [this]() {
        mNoGpu = false;
        if (mModelsReply) {
            mModelsReply->abort();
        }
    });
    connect(LlmLocal::instance(), &LlmLocal::stopServers, this, [this](const QString &reason) {
        if (isBusy() && mServer && mServer->state() != QProcess::NotRunning) {
            // The request that runs would only say that the connection was closed
            abort();
            stopServer();
            fail(reason);
            return;
        }
        stopServer();
    });
}

void LlmClient::checkHealth()
{
    if (!mWaitingForServer) {
        mHealthTimer.stop();
        return;
    }

    if (mServerStarted.elapsed() > 300000) {
        fail(tr("llama-server did not get ready in 5 minutes.\n\n%1").arg(mServerLog.right(2000)));
        return;
    }

    if (mHealthReply) {
        // The question before this one has no answer yet
        return;
    }

    QNetworkRequest req(QUrl(settingUrl() + "/health"));
    mHealthReply = mNet.get(req);
    connect(mHealthReply, &QNetworkReply::finished, this, [this]() {
        auto reply = mHealthReply;
        mHealthReply = nullptr;
        reply->deleteLater();
        if (!mWaitingForServer) {
            return;
        }
        if (reply->error() == QNetworkReply::NoError) {
            mWaitingForServer = false;
            mHealthTimer.stop();
            send();
        } else if (!reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid()) {
            // Nothing answers there. A server that is loading its model answers with an error, and is waited for.
            if (!mStartsServer) {
                fail(tr("The language model is not running."));
            } else if (!mServer || mServer->state() == QProcess::NotRunning) {
                startServerAndSend();
            }
        }
    });
}

LlmClient::~LlmClient()
{
    mClients.removeOne(this);
    stopServer();
}

QString LlmClient::settingUrl()
{
    if (!LlmLocal::used().id.isEmpty()) {
        return LlmLocal::url();
    }

    // The environment can override the settings, for running evaluations from the command line
    QString url = qEnvironmentVariable("LISPAI_URL", QSettings().value("lispAi/url", "http://127.0.0.1:8080")
                                       .toString()).trimmed();
    while (url.endsWith('/')) {
        url.chop(1);
    }
    if (url.endsWith("/v1")) {
        url.chop(3);
    }
    return url;
}

QString LlmClient::settingKey()
{
    if (!LlmLocal::used().id.isEmpty()) {
        return LlmLocal::key();
    }
    // The key in the settings is for the server in the settings
    const bool other = qEnvironmentVariableIsSet("LISPAI_URL");
    return qEnvironmentVariable("LISPAI_KEY", other ? QString() : QSettings().value("lispAi/apiKey").toString()).trimmed();
}

QString LlmClient::settingModel()
{
    const QString local = LlmLocal::used().id;
    return !local.isEmpty() ? local :
           qEnvironmentVariable("LISPAI_MODEL", QSettings().value("lispAi/model").toString()).trimmed();
}

bool LlmClient::settingStartServer()
{
    return !LlmLocal::used().id.isEmpty() ||
            (!qEnvironmentVariableIsSet("LISPAI_URL") && QSettings().value("lispAi/startServer", false).toBool());
}

void LlmClient::checkAvailable()
{
    if (mModelsReply) {
        return;
    }

    const auto model = LlmLocal::used();
    if (!model.id.isEmpty() || LlmLocal::isNone()) {
        emit available(model.name, true);
        return;
    }

    QSettings s;
    const QUrl url(settingUrl());
    const bool here = isHere(url);
    const QString file = QFileInfo(s.value("lispAi/modelPath").toString().trimmed()).completeBaseName();
    if (settingStartServer() && here && !file.isEmpty()) {
        emit available(file, true);
        return;
    }

    QNetworkRequest req(QUrl(settingUrl() + "/v1/models"));
    req.setTransferTimeout(3000);
    const QString key = settingKey();
    if (!key.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    }
    mModelsReply = mNet.get(req);
    connect(mModelsReply, &QNetworkReply::finished, this, [this, here]() {
        auto reply = mModelsReply;
        mModelsReply = nullptr;
        reply->deleteLater();

        // Something else can answer on the address, so it has to be a list of models
        const auto models = QJsonDocument::fromJson(reply->readAll()).object()["data"].toArray();
        QString name;
        if (reply->error() == QNetworkReply::NoError && !models.isEmpty()) {
            name = settingModel();
            if (name.isEmpty()) {
                // llama-server has the path of the file as name
                name = models.first().toObject()["id"].toString().section('/', -1).section('\\', -1);
                if (name.endsWith(".gguf")) {
                    name.chop(5);
                }
            }
            if (name.isEmpty()) {
                name = tr("Language model");
            }
        }
        emit available(name, here);
    });
}

bool LlmClient::isAnyBusy()
{
    return std::any_of(mClients.begin(), mClients.end(), [](const LlmClient *c) { return c->isBusy(); });
}

void LlmClient::chat(const QJsonArray &messages, double temperature, double frequencyPenalty)
{
    abort();
    const auto clients = mClients;
    for (auto c: clients) {
        if (c != this && c->mGivesWay && c->isBusy()) {
            c->abort();
            emit c->gaveWay();
        }
    }
    mPending = messages;
    mTemperature = temperature;
    mFrequencyPenalty = frequencyPenalty;
    mText.clear();
    mInThink = false;
    mThought = false;
    mBuffer.clear();
    mOther.clear();
    mStats.clear();
    mCutOff = false;
    mStreamError.clear();

    if (LlmLocal::isNone()) {
        fail(tr("No language model is used. Choose one in the preferences."));
    } else if (settingStartServer() && isHere(settingUrl())) {
        // Something may already answer on the address, such as a server that was started before
        mWaitingForServer = true;
        mServerStarted.start();
        emit status(tr("Connecting to the server..."));
        mHealthTimer.start();
        checkHealth();
    } else {
        send();
    }
}

void LlmClient::startServerAndSend()
{
    QSettings s;
    const bool local = !LlmLocal::used().id.isEmpty();
    QString program = local ? LlmLocal::program() :
                              s.value("lispAi/serverPath", "llama-server").toString().trimmed();
    QString model = s.value("lispAi/modelPath").toString().trimmed();

    if (model.isEmpty() && !local) {
        fail(tr("No model file is set for starting llama-server. Choose a GGUF file in the settings."));
        return;
    }

    if (!mServer) {
        mServer = new QProcess(this);
        mServer->setProcessChannelMode(QProcess::MergedChannels);
        connect(mServer, &QProcess::readyRead, this, [this]() {
            mServerLog += QString::fromUtf8(mServer->readAll());
            if (mServerLog.size() > 50000) {
                mServerLog = mServerLog.right(30000);
            }
        });
        connect(mServer, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart && mWaitingForServer) {
                fail(tr("Could not start llama-server: %1").arg(mServer->errorString()));
            }
        });
        connect(mServer, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus) {
            if (mWaitingForServer && !mNoGpu && LlmLocal::useGpu() && !LlmLocal::used().id.isEmpty()) {
                // Too little memory or a problem of the driver, which the processor does not have
                mNoGpu = true;
                emit status(tr("The model did not start on the graphics card. Trying the processor..."));
                QTimer::singleShot(0, this, [this]() {
                    if (mWaitingForServer) {
                        startServerAndSend();
                    }
                });
                return;
            }
            if (mWaitingForServer) {
                fail(tr("llama-server stopped with code %1.\n\n%2").arg(code).arg(mServerLog.right(2000)));
            }
        });
    }

    if (mServer->state() != QProcess::NotRunning) {
        return;
    }

    QUrl url(settingUrl());
    QStringList args = {"-m", model, "--host", "127.0.0.1", "--port", QString::number(url.port(8080))};
    args += QProcess::splitCommand(s.value("lispAi/serverArgs", "-c 8192").toString());
    if (local) {
        args = LlmLocal::arguments(LlmLocal::useGpu() && !mNoGpu);
    }
    mServer->setProcessEnvironment(local ? LlmLocal::environment() : QProcessEnvironment::systemEnvironment());

    mServerLog.clear();
    if (!mNoGpu) {
        emit status(tr("Starting llama-server and loading the model..."));
    }
    mServer->start(program, args);
}

void LlmClient::stopServer()
{
    if (mServer && mServer->state() != QProcess::NotRunning) {
#ifdef Q_OS_WIN
        // Programs without a window do not get the request to close there
        mServer->kill();
#else
        mServer->terminate();
#endif
        if (!mServer->waitForFinished(3000)) {
            mServer->kill();
            mServer->waitForFinished(1000);
        }
    }
}

void LlmClient::send()
{
    QSettings s;
    QJsonObject body;
    body["messages"] = mPending;
    body["stream"] = true;
    body["temperature"] = mTemperature >= 0.0 ? mTemperature : s.value("lispAi/temperature", 0.2).toDouble();
    if (mFrequencyPenalty != 0.0) {
        body["frequency_penalty"] = mFrequencyPenalty;
    }
    body["max_tokens"] = qEnvironmentVariableIsSet("LISPAI_MAX_TOKENS") ?
                qEnvironmentVariableIntValue("LISPAI_MAX_TOKENS") : s.value("lispAi/maxTokens", 1500).toInt();

    // The server on this computer only has the one that is used
    const QString model = settingModel();
    if (!model.isEmpty() && LlmLocal::used().id.isEmpty()) {
        body["model"] = model;
    }

    // Answers come faster without thinking first, which models such as Qwen 3 do by default
    bool think = !s.value("lispAi/noThinking", true).toBool() || qEnvironmentVariableIsSet("LISPAI_THINK");
    body["chat_template_kwargs"] = QJsonObject({{"enable_thinking", think}});

    QNetworkRequest req(QUrl(settingUrl() + "/v1/chat/completions"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const QString key = settingKey();
    if (!key.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    }

    emit status(tr("Waiting for the model..."));
    mRequestTime.start();
    mReply = mNet.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));

    connect(mReply, &QNetworkReply::readyRead, this, [this]() {
        mBuffer += mReply->readAll();
        int nl;
        while ((nl = mBuffer.indexOf('\n')) >= 0) {
            QByteArray line = mBuffer.left(nl).trimmed();
            if (line.startsWith("data:")) {
                processLine(line);
            } else {
                // An answer that is not a stream, such as an error, which is read when it is complete
                mOther += mBuffer.left(nl + 1);
            }
            mBuffer.remove(0, nl + 1);
        }
    });

    connect(mReply, &QNetworkReply::finished, this, [this]() {
        auto reply = mReply;
        mReply = nullptr;
        reply->deleteLater();

        QByteArray rest = mOther + mBuffer + reply->readAll();
        mBuffer.clear();
        mOther.clear();

        // A server that does not stream answers with one JSON object
        auto json = QJsonDocument::fromJson(rest.trimmed()).object();
        if (mText.isEmpty() && json.contains("choices")) {
            auto choice = json["choices"].toArray().first().toObject();
            mText = choice["message"].toObject()["content"].toString();
            mCutOff = choice["finish_reason"].toString() == "length";
            emit token(mText);
            // That can stop it, or ask something else
            if (isBusy() || mText.isEmpty()) {
                return;
            }
        } else {
            for (const auto &line: rest.split('\n')) {
                processLine(line.trimmed());
            }
        }

        if (reply->error() != QNetworkReply::NoError && reply->error() != QNetworkReply::OperationCanceledError) {
            QString msg = json["error"].toObject()["message"].toString();
            if (msg.isEmpty()) {
                msg = json["error"].toString();
            }
            fail(reply->errorString() + (msg.isEmpty() ? QString() : "\n\n" + msg));
            return;
        }

        if (!mStreamError.isEmpty()) {
            fail(mStreamError);
            return;
        }

        if (mCutOff && mThought && mText.trimmed().isEmpty()) {
            fail(tr("The model used the whole answer for thinking and did not get to the code. Ask it not to think in "
                    "the settings, or allow longer answers."));
            return;
        }

        if (mCutOff) {
            fail(tr("The answer was cut off at the longest answer in the settings, or the context of the model is "
                    "full. Ask for less at a time or allow longer answers."));
            return;
        }

        if (mText.trimmed().isEmpty()) {
            fail(mThought ? tr("The model only thought and gave no answer. Send the request again, or ask it not to "
                               "think in the settings.") : tr("The model gave an empty answer. Send the request again."));
            return;
        }

        if (!mStats.isEmpty()) {
            emit status(mStats);
        } else {
            double secs = mRequestTime.elapsed() / 1000.0;
            emit status(tr("Done in %1 s").arg(secs, 0, 'f', 1));
        }
        log(QString());
        emit finished(mText, QString());
    });
}

void LlmClient::log(const QString &error) const
{
    if (!LlmLog::enabled() || mGivesWay) {
        return;
    }
    LlmLog::add("model", {
                       {"model", settingModel()},
                       {"messages", mPending},
                       {"reply", mText},
                       {"error", error},
                       {"seconds", mRequestTime.isValid() ? mRequestTime.elapsed() / 1000.0 : 0.0},
                       {"speed", mStats}
                   }, mLogType);
}

void LlmClient::processLine(const QByteArray &line)
{
    if (!line.startsWith("data:")) {
        return;
    }

    QByteArray payload = line.mid(5).trimmed();
    if (payload == "[DONE]" || payload.isEmpty()) {
        return;
    }

    auto obj = QJsonDocument::fromJson(payload).object();
    if (obj.contains("error")) {
        auto e = obj["error"];
        mStreamError = e.isObject() ? e.toObject()["message"].toString() : e.toString();
        if (mStreamError.isEmpty()) {
            mStreamError = tr("The server reported an error while it was answering.");
        }
        return;
    }

    auto choice = obj["choices"].toArray().first().toObject();
    auto delta = choice["delta"].toObject();
    mCutOff = mCutOff || choice["finish_reason"].toString() == "length";
    QString text = delta["content"].toString();

    if (!delta["reasoning_content"].toString().isEmpty()) {
        mThought = true;
        emit status(tr("The model is thinking..."));
    }

    // Thinking in the text of the answer is left out
    QString out;
    while (!text.isEmpty()) {
        if (mInThink) {
            int end = text.indexOf("</think>");
            if (end < 0) {
                text.clear();
            } else {
                text = text.mid(end + 8);
                mInThink = false;
            }
        } else {
            int start = text.indexOf("<think>");
            if (start < 0) {
                out += text;
                text.clear();
            } else {
                out += text.left(start);
                text = text.mid(start + 7);
                mInThink = true;
                mThought = true;
                emit status(tr("The model is thinking..."));
            }
        }
    }

    if (!out.isEmpty()) {
        if (mText.isEmpty()) {
            emit status(tr("Writing..."));
        }
        mText += out;
        emit token(out);
    }

    auto timings = obj["timings"].toObject();
    if (!timings.isEmpty()) {
        mStats = tr("Prompt %1 tokens at %2 t/s, answer %3 tokens at %4 t/s")
                .arg(timings["prompt_n"].toInt())
                .arg(timings["prompt_per_second"].toDouble(), 0, 'f', 0)
                .arg(timings["predicted_n"].toInt())
                .arg(timings["predicted_per_second"].toDouble(), 0, 'f', 1);
    }
}

void LlmClient::abort()
{
    mWaitingForServer = false;
    mHealthTimer.stop();
    for (auto r: {&mReply, &mHealthReply}) {
        if (*r) {
            auto reply = *r;
            *r = nullptr;
            disconnect(reply, nullptr, this, nullptr);
            reply->abort();
            reply->deleteLater();
        }
    }
}

void LlmClient::fail(const QString &error)
{
    abort();
    emit status(tr("Error"));
    log(error);
    emit finished(mText, error);
}
