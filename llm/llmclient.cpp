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
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QSettings>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QNetworkRequest>

#ifndef Q_OS_IOS
#include <QProcess>
#endif

// ---------------------------------------------------------------------------------------------------------------
// Log
// ---------------------------------------------------------------------------------------------------------------

bool LlmLog::mIgnoreSetting = false;

bool LlmLog::enabled()
{
    // LISPAI_LOG without a value turns it off for a run
    return qEnvironmentVariableIsSet("LISPAI_LOG") ? !qEnvironmentVariable("LISPAI_LOG").isEmpty() :
                !mIgnoreSetting && QSettings().value("lispAi/log", false).toBool();
}

void LlmLog::setEnabled(bool on)
{
    QSettings().setValue("lispAi/log", on);
}

void LlmLog::ignoreSetting()
{
    mIgnoreSetting = true;
}

QString LlmLog::dir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/lispai_logs";
}

// Their names start with the time, so the oldest is first
QStringList LlmLog::files()
{
    return QDir(dir()).entryList({"*.jsonl"}, QDir::Files, QDir::Name);
}

QStringList LlmLog::files(Type type)
{
    return QDir(dir()).entryList({"*" + ending(type)}, QDir::Files, QDir::Name);
}

QString LlmLog::ending(Type type)
{
    return type == Help ? "_help.jsonl" : "_code.jsonl";
}

QString LlmLog::file(Type type)
{
    const QString env = qEnvironmentVariable("LISPAI_LOG");
    if (!env.isEmpty()) {
        return env;
    }

    static QString paths[2];
    QString &path = paths[type];
    if (path.isEmpty() || QFileInfo(path).size() > 20 * 1024 * 1024) {
        path = dir() + "/" + QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss") + "_" +
               QString::number(QCoreApplication::applicationPid()) + ending(type);
        // The oldest ones go when there is more than 200 MB of them
        QStringList names = files();
        qint64 bytes = 0;
        count(&bytes);
        while (bytes > 200 * 1024 * 1024 && !names.isEmpty()) {
            const QString oldest = dir() + "/" + names.takeFirst();
            bytes -= QFileInfo(oldest).size();
            QFile::remove(oldest);
        }
    }
    return path;
}

void LlmLog::add(const QString &kind, const QJsonObject &entry, Type type)
{
    if (enabled()) {
        write(kind, entry, type);
    }
}

bool LlmLog::write(const QString &kind, QJsonObject entry, Type type)
{
    const QString path = file(type);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return false;
    }
    entry.insert("time", QDateTime::currentDateTime().toString(Qt::ISODate));
    entry.insert("kind", kind);
    if (type == Help) {
        // LISPAI_LOG has everything in one file
        entry.insert("help", true);
    }
    f.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + "\n");
    return f.flush();
}

int LlmLog::count(qint64 *bytes, const QStringList &names)
{
    if (bytes) {
        *bytes = 0;
        for (const auto &name: names) {
            *bytes += QFileInfo(dir() + "/" + name).size();
        }
    }
    return names.size();
}

void LlmLog::clear(const QStringList &names)
{
    for (const auto &name: names) {
        QFile::remove(dir() + "/" + name);
    }
}

// The checksum that zip files have for each file in them
static quint32 zipCrc(const QByteArray &data)
{
    static quint32 table[256];
    if (table[1] == 0) {
        for (quint32 i = 0; i < 256; i++) {
            quint32 c = i;
            for (int k = 0; k < 8; k++) {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            table[i] = c;
        }
    }
    quint32 crc = 0xFFFFFFFFu;
    for (const char ch: data) {
        crc = table[(crc ^ quint8(ch)) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

// Qt has no class for writing zip files that a program may use, and what a zip file with a few files needs is
// little: for each file a header and its data, compressed as qCompress does it, then the list of the files.
bool LlmLog::exportZip(const QString &path, const QStringList &names)
{
    QFile zip(path);
    if (!zip.open(QIODevice::WriteOnly)) {
        return false;
    }

    // Numbers are written with the low byte first
    auto put = [](QByteArray &to, quint32 value, int bytes) {
        for (int i = 0; i < bytes; i++) {
            to.append(char((value >> (8 * i)) & 0xFF));
        }
    };

    QByteArray list;
    int num = 0;
    for (const auto &name: names) {
        QFile f(dir() + "/" + name);
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray data = f.readAll();
        if (data.isEmpty()) {
            continue;
        }
        // What qCompress gives has the size in 4 bytes and a header of 2 bytes before the compressed data, and a
        // checksum of 4 bytes after it, which a zip file does not have
        const QByteArray packed = qCompress(data, 9);
        const QByteArray compressed = packed.mid(6, packed.size() - 10);
        const QDateTime changed = QFileInfo(f).lastModified();
        const QByteArray nameBytes = name.toUtf8();

        // The part that the header before the data and the entry in the list share: version 2.0, a name in UTF-8,
        // compressed with deflate, the time and date as MS-DOS had them, checksum, sizes and length of the name
        QByteArray about;
        put(about, 20, 2);
        put(about, 0x0800, 2);
        put(about, 8, 2);
        put(about, (changed.time().hour() << 11) | (changed.time().minute() << 5) | (changed.time().second() / 2), 2);
        put(about, ((changed.date().year() - 1980) << 9) | (changed.date().month() << 5) | changed.date().day(), 2);
        put(about, zipCrc(data), 4);
        put(about, compressed.size(), 4);
        put(about, data.size(), 4);
        put(about, nameBytes.size(), 2);
        put(about, 0, 2);

        // In the list also: no comment, the first disk, no attributes, and where the header of the file is
        put(list, 0x02014b50, 4);
        put(list, 20, 2);
        list += about;
        put(list, 0, 2);
        put(list, 0, 2);
        put(list, 0, 2);
        put(list, 0, 4);
        put(list, zip.pos(), 4);
        list += nameBytes;

        QByteArray header;
        put(header, 0x04034b50, 4);
        zip.write(header + about + nameBytes + compressed);
        num++;
    }

    // The end says how many files there are, and how long the list is and where it starts
    QByteArray end;
    put(end, 0x06054b50, 4);
    put(end, 0, 2);
    put(end, 0, 2);
    put(end, num, 2);
    put(end, num, 2);
    put(end, list.size(), 4);
    put(end, zip.pos(), 4);
    put(end, 0, 2);
    zip.write(list + end);
    return zip.error() == QFile::NoError && zip.flush();
}

// ---------------------------------------------------------------------------------------------------------------
// Client
// ---------------------------------------------------------------------------------------------------------------

QList<LlmClient*> LlmClient::mClients;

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
#ifndef Q_OS_IOS
        if (isBusy() && mServer && mServer->state() != QProcess::NotRunning) {
            // The request that runs would only say that the connection was closed
            abort();
            stopServer();
            fail(reason);
            return;
        }
#endif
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
#ifndef Q_OS_IOS
            if (!mStartsServer) {
                fail(tr("The language model is not running."));
            } else if (!mServer || mServer->state() == QProcess::NotRunning) {
                startServerAndSend();
            }
#endif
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
    if (!model.id.isEmpty()) {
        emit available(model.name, true);
        return;
    }

    QSettings s;
    const QUrl url(settingUrl());
    const bool here = url.host() == "127.0.0.1" || url.host() == "localhost";
    const QString file = QFileInfo(s.value("lispAi/modelPath").toString().trimmed()).completeBaseName();
    if (settingStartServer() && here && !file.isEmpty()) {
        emit available(file, true);
        return;
    }

    QNetworkRequest req(QUrl(settingUrl() + "/v1/models"));
    req.setTransferTimeout(3000);
    const QString key = qEnvironmentVariable("LISPAI_KEY", s.value("lispAi/apiKey").toString()).trimmed();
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
            name = qEnvironmentVariable("LISPAI_MODEL", QSettings().value("lispAi/model").toString()).trimmed();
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

    QUrl url(settingUrl());
    bool local = url.host() == "127.0.0.1" || url.host() == "localhost";
    if (settingStartServer() && local) {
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
#ifndef Q_OS_IOS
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
#endif
}

void LlmClient::stopServer()
{
#ifndef Q_OS_IOS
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
#endif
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

    const bool local = !LlmLocal::used().id.isEmpty();
    QString model = qEnvironmentVariable("LISPAI_MODEL", s.value("lispAi/model").toString()).trimmed();
    if (!model.isEmpty() && !local) {
        body["model"] = model;
    }

    // Answers come faster without thinking first, which models such as Qwen 3 do by default
    bool think = !s.value("lispAi/noThinking", true).toBool() || qEnvironmentVariableIsSet("LISPAI_THINK");
    body["chat_template_kwargs"] = QJsonObject({{"enable_thinking", think}});

    QNetworkRequest req(QUrl(settingUrl() + "/v1/chat/completions"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QString key = local ? LlmLocal::key() :
                          qEnvironmentVariable("LISPAI_KEY", s.value("lispAi/apiKey").toString()).trimmed();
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
    const QString local = LlmLocal::used().id;
    LlmLog::add("model", {
                       {"model", !local.isEmpty() ? local : qEnvironmentVariable(
                        "LISPAI_MODEL", QSettings().value("lispAi/model").toString()).trimmed()},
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
