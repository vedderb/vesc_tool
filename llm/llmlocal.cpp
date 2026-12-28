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

#include "llmlocal.h"
#include "urls.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTcpServer>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QProcess>

LlmLocal::LlmLocal(QObject *parent) : QObject(parent)
{
    connect(this, &LlmLocal::changed, this, [this]() {
        emit stopServers(tr("Stopped, as the language model was changed in the settings."));
    });
}

LlmLocal::~LlmLocal()
{
    disconnect();
    cancel();
}

LlmLocal *LlmLocal::instance()
{
    static QPointer<LlmLocal> local;
    if (!local) {
        local = new LlmLocal(QCoreApplication::instance());
    }
    return local;
}

QList<LlmLocal::Model> &LlmLocal::models()
{
    // The files are those of one revision, as the checksums are
    static QList<Model> list = {
        {"qwen3.5-4b", "Qwen3.5 4B", tr("Recommended. Needs about 4 GB of free memory."), 18431,
         {"Qwen3.5-4B-Q4_K_M.gguf",
          Urls::languageModels + QString("Qwen3.5-4B-GGUF/resolve/e87f176479d0855a907a41277aca2f8ee7a09523/"
          "Qwen3.5-4B-Q4_K_M.gguf"), 2740937888,
          "00fe7986ff5f6b463e62455821146049db6f9313603938a70800d1fb69ef11a4"}},
        {"qwen3.5-9b", "Qwen3.5 9B", tr("Slower and not clearly better. Needs 8 GB and a good graphics card."), 18432,
         {"Qwen3.5-9B-Q4_K_M.gguf",
          Urls::languageModels + QString("Qwen3.5-9B-GGUF/resolve/3885219b6810b007914f3a7950a8d1b469d598a5/"
          "Qwen3.5-9B-Q4_K_M.gguf"), 5680522464,
          "03b74727a860a56338e042c4420bb3f04b2fec5734175f4cb9fa853daf52b7e8"}}};
    return list;
}

LlmLocal::Model LlmLocal::model(const QString &id)
{
    for (const auto &m: models()) {
        if (m.id == id) {
            return m;
        }
    }
    if (id == ownId() && !ownFile().isEmpty()) {
        const QFileInfo info(ownFile());
        return {id, info.completeBaseName(), QString(), 18433, {info.fileName(), QString(), info.size(), QString()}};
    }
    return Model();
}

QString LlmLocal::ownFile()
{
    return QSettings().value("lispAi/localFile").toString();
}

QString LlmLocal::setOwnFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.read(4) != "GGUF") {
        return tr("%1 is not a model in the GGUF format.").arg(QFileInfo(path).fileName());
    }
    if (path != ownFile()) {
        const bool isUsed = used().id == ownId();
        QSettings().setValue("lispAi/localFile", path);
        if (isUsed) {
            emit changed();
        }
    }
    return QString();
}

QString LlmLocal::path(const Model &model)
{
    return model.id == ownId() ? ownFile() : dir() + "/" + model.file.name;
}

LlmLocal::File &LlmLocal::server()
{
    // Those with Vulkan and Metal also run on the processor when there is no graphics card
    static File file = []() {
        const QString version = "b13683";
        File f;
#if defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
        f = {"bin-win-vulkan-x64.zip", "", 31161518, "1ead5466700663b7229ec90b5634e68352a88eb206726462352778610ce95f3a"};
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
        f = {"bin-macos-arm64.tar.gz", "", 17906451, "6883f442716abeedd0aedb4cf896a27d2ac20d01a5c0b2acd3bfa02104e240c7"};
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID) && defined(Q_PROCESSOR_X86_64)
        f = {"bin-ubuntu-vulkan-x64.tar.gz", "", 29504928,
             "73d78f3a5e5808b915a7e66f33e19a928196e54f0a74067049f5a9d4e27aaacc"};
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID) && defined(Q_PROCESSOR_ARM_64)
        f = {"bin-ubuntu-vulkan-arm64.tar.gz", "", 24937346,
             "461c6df93e337052a27404f8f9a366075e4003db1f0175004668cca055edb7f2"};
#endif
        if (!f.name.isEmpty()) {
            f.name = "llama-" + version + "-" + f.name;
            f.url = Urls::languageModelServer + version + "/" + f.name;
        }
        return f;
    }();
    return file;
}

QString LlmLocal::dir()
{
    // The same as for the other downloads, except on Windows, where that one can be copied to other computers at login
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/llm";
}

QString LlmLocal::programIn(const QString &path)
{
#ifdef Q_OS_WIN
    const QString name = "llama-server.exe";
#else
    const QString name = "llama-server";
#endif
    QDirIterator it(path, {name}, QDir::Files, QDirIterator::Subdirectories);
    return it.hasNext() ? it.next() : QString();
}

QString LlmLocal::program()
{
    // Another version works until the right one is downloaded, which needs internet
    QString res = programIn(dir() + "/" + server().name.section(".", 0, 0));
    if (res.isEmpty()) {
        for (const auto &d: QDir(dir()).entryInfoList({"llama-*"}, QDir::Dirs, QDir::Time)) {
            res = programIn(d.absoluteFilePath());
            if (!res.isEmpty()) {
                break;
            }
        }
    }
    return res;
}

bool LlmLocal::isInstalled(const QString &id)
{
    const Model m = model(id);
    const QFileInfo file(path(m));
    return !m.id.isEmpty() && file.isFile() && file.size() == m.file.size && !program().isEmpty();
}

qint64 LlmLocal::missingBytes(const QString &id)
{
    qint64 res = 0;
    const File f = model(id).file;
    if (id != ownId() && QFileInfo(dir() + "/" + f.name).size() != f.size) {
        res += f.size - QFileInfo(dir() + "/" + f.name + ".part").size();
    }
    if (programIn(dir() + "/" + server().name.section(".", 0, 0)).isEmpty()) {
        res += server().size - QFileInfo(dir() + "/" + server().name + ".part").size();
    }
    return qMax(res, qint64(0));
}

LlmLocal::Model LlmLocal::used()
{
    // The environment can override the settings, for running evaluations from the command line
    QSettings s;
    QString id = qEnvironmentVariable("LISPAI_LOCAL", s.value("lispAi/localModel").toString());
    if (id.isEmpty() && !s.contains("lispAi/localModel") && !s.contains("lispAi/url")) {
        // Nothing is chosen, but there can be a model from before the settings were lost or one that was copied here
        for (const auto &m: models()) {
            if (isInstalled(m.id)) {
                id = m.id;
                break;
            }
        }
    }
    return !id.isEmpty() && !qEnvironmentVariableIsSet("LISPAI_URL") && isInstalled(id) ? model(id) : Model();
}

static bool hasServer()
{
    QSettings s;
    return s.contains("lispAi/url") || s.contains("lispAi/startServer");
}

bool LlmLocal::isNone()
{
    const QString def = hasServer() ? QString() : noneId();
    return !qEnvironmentVariableIsSet("LISPAI_URL") && used().id.isEmpty() &&
            qEnvironmentVariable("LISPAI_LOCAL", QSettings().value("lispAi/localModel", def).toString()) == noneId();
}

void LlmLocal::setUsed(const QString &id)
{
    const QString before = used().id;
    const bool wasNone = isNone();
    QSettings().setValue("lispAi/localModel", id);
    if (used().id != before || isNone() != wasNone) {
        emit changed();
    }
}

bool LlmLocal::useGpu()
{
    return QSettings().value("lispAi/localGpu", true).toBool();
}

void LlmLocal::setUseGpu(bool use)
{
    if (useGpu() != use) {
        QSettings().setValue("lispAi/localGpu", use);
        emit changed();
    }
}

QString LlmLocal::url()
{
    return "http://127.0.0.1:" + QString::number(used().port);
}

QString LlmLocal::key()
{
    // Keeps web pages and other programs from using the server. All windows of VESC Tool share it.
    QSettings s;
    QString key = s.value("lispAi/localKey").toString();
    if (key.isEmpty()) {
        for (int i = 0; i < 4; i++) {
            key += QString("%1").arg(QRandomGenerator::system()->generate(), 8, 16, QChar('0'));
        }
        s.setValue("lispAi/localKey", key);
    }
    return key;
}

QStringList LlmLocal::arguments(bool gpu, int port)
{
    const Model m = used();
    // One request at a time with room for the longest prompts, and without the cache for more of them, which can take
    // 8 GB. The memory is free again after ten minutes without requests, also when VESC Tool did not close as it should.
    QStringList res = {"-m", path(m), "--host", "127.0.0.1", "--port", QString::number(port > 0 ? port : m.port),
                       "-c", "16384", "-np", "1", "--cache-ram", "0", "--sleep-idle-seconds", "600", "--no-ui"};
    if (!gpu) {
        res += QStringList({"--device", "none"});
    }
    return res;
}

QProcessEnvironment LlmLocal::environment()
{
    auto env = QProcessEnvironment::systemEnvironment();
    // Not as an argument, as all users can see those
    env.insert("LLAMA_API_KEY", key());
#if defined(Q_OS_WIN)
    // The runtime of Visual C++ that comes with VESC Tool
    env.insert("PATH", QDir::toNativeSeparators(QCoreApplication::applicationDirPath()) + ";" + env.value("PATH"));
#elif defined(Q_OS_LINUX)
    // The libraries of llama-server and not those of an AppImage
    env.insert("LD_LIBRARY_PATH", QFileInfo(program()).absolutePath());
#endif
    return env;
}

QString LlmLocal::sizeText(qint64 bytes)
{
    return bytes >= 1000000000 ? QLocale().toString(bytes / 1.0e9, 'f', 1) + " GB" :
                                 QString::number((bytes + 500000) / 1000000) + " MB";
}

// ---------------------------------------------------------------------------------------------------------------
// Download
// ---------------------------------------------------------------------------------------------------------------

void LlmLocal::download(const QString &id)
{
    if (isBusy() || !isSupported() || model(id).id.isEmpty()) {
        return;
    }

    mId = id;
    mQueue.clear();
    if (programIn(dir() + "/" + server().name.section(".", 0, 0)).isEmpty()) {
        mQueue.enqueue(server());
    }
    const File f = model(id).file;
    if (id != ownId() && QFileInfo(dir() + "/" + f.name).size() != f.size) {
        mQueue.enqueue(f);
    }

    mTotal = 0;
    for (const auto &q: mQueue) {
        mTotal += q.size;
    }
    mDone = 0;
    mReceived = 0;
    mRetries = 0;
    mTime.start();
    mShown.invalidate();

    if (!QDir().mkpath(dir())) {
        end(tr("Could not make the folder %1.").arg(QDir::toNativeSeparators(dir())));
        return;
    }
    // llama-server takes more room when it is unpacked
    const qint64 needed = missingBytes(id) + 300000000;
    const qint64 available = QStorageInfo(dir()).bytesAvailable();
    if (!mQueue.isEmpty() && available >= 0 && available < needed) {
        end(tr("There is not enough room on the disk: %1 are needed and %2 are free.")
            .arg(sizeText(needed), sizeText(available)));
        return;
    }
    next();
}

void LlmLocal::cancel()
{
    if (!isBusy()) {
        return;
    }

    dropReply();
    if (mHash) {
        mStopHash = true;
        mHash->wait();
        delete mHash;
        mHash = nullptr;
    }
    if (mUnpack) {
        mUnpack->disconnect(this);
        mUnpack->kill();
        mUnpack->waitForFinished(2000);
        delete mUnpack;
        mUnpack = nullptr;
    }
    end(QString());
}

// Ends a request without replyFinished
void LlmLocal::dropReply()
{
    if (mReply) {
        mReply->disconnect(this);
        mReply->abort();
        mReply->deleteLater();
        mReply = nullptr;
    }
}

void LlmLocal::end(const QString &error)
{
    mPart.close();
    mQueue.clear();
    const QString id = mId;
    mId.clear();
    emit finished(id, error);
}

void LlmLocal::next()
{
    if (mQueue.isEmpty()) {
        setUsed(mId);
        end(QString());
        return;
    }

    mPart.close();
    mPart.setFileName(dir() + "/" + mQueue.head().name + ".part");
    get();
}

void LlmLocal::get()
{
    const File &f = mQueue.head();
    if (mPart.size() > f.size) {
        mPart.remove();
    }
    if (mPart.size() == f.size) {
        verify();
        return;
    }

    showProgress(tr("Connecting..."));
    QNetworkRequest req{QUrl(f.url)};
    req.setRawHeader("Accept-Encoding", "identity");
    req.setTransferTimeout(30000);
    if (mPart.size() > 0) {
        req.setRawHeader("Range", "bytes=" + QByteArray::number(mPart.size()) + "-");
    }
    mReply = mNet.get(req);
    mReply->setReadBufferSize(8000000);
    connect(mReply, &QNetworkReply::readyRead, this, &LlmLocal::receive);
    connect(mReply, &QNetworkReply::finished, this, &LlmLocal::replyFinished);
}

void LlmLocal::receive()
{
    const int code = mReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (code != 200 && code != 206) {
        return;
    }

    if (!mPart.isOpen()) {
        // Not all servers send only the rest of a file
        if (!mPart.open(QIODevice::WriteOnly | (code == 206 ? QIODevice::Append : QIODevice::Truncate))) {
            dropReply();
            end(tr("Could not write %1: %2").arg(QDir::toNativeSeparators(mPart.fileName()), mPart.errorString()));
            return;
        }
    }

    const QByteArray data = mReply->readAll();
    QString error;
    if (mPart.write(data) != data.size() || !mPart.flush()) {
        error = tr("Could not write %1: %2").arg(QDir::toNativeSeparators(mPart.fileName()), mPart.errorString());
    } else if (mPart.size() > mQueue.head().size) {
        error = tr("%1 is larger than expected.").arg(mQueue.head().name);
    }
    if (!error.isEmpty()) {
        dropReply();
        end(error);
        return;
    }

    mRetries = data.isEmpty() ? mRetries : 0;
    mReceived += data.size();
    showProgress(tr("Downloading"));
}

void LlmLocal::replyFinished()
{
    receive();
    if (!mReply || !isBusy()) {
        return;
    }

    auto reply = mReply;
    mReply = nullptr;
    reply->deleteLater();
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    mPart.close();

    if (mPart.size() == mQueue.head().size) {
        verify();
        return;
    }

    // Connections break in the time that this can take. Without internet there is no use in waiting.
    if (code < 400 && mRetries < (mReceived > 0 ? 5 : 1)) {
        mRetries++;
        showProgress(tr("The connection broke. Trying again..."));
        const QString id = mId;
        QTimer::singleShot(mRetries * 1000, this, [this, id]() {
            if (mId == id && !mReply && !mHash && !mUnpack && !mQueue.isEmpty()) {
                get();
            }
        });
        return;
    }
    end(tr("Could not download %1: %2").arg(mQueue.head().name, reply->errorString()));
}

void LlmLocal::verify()
{
    showProgress(tr("Checking the file..."));
    mStopHash = false;
    const int num = ++mHashNum;
    const QString path = mPart.fileName();
    const QString want = mQueue.head().sha256;
    mHash = QThread::create([this, path, want, num]() {
        QFile f(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        bool ok = f.open(QIODevice::ReadOnly);
        while (ok && !f.atEnd() && !mStopHash) {
            const QByteArray data = f.read(4000000);
            ok = !data.isEmpty();
            hash.addData(data);
        }
        ok = ok && !mStopHash && hash.result().toHex() == want.toLatin1();
        f.close();
        QMetaObject::invokeMethod(this, [this, ok, num]() {
            // It can come after a cancel
            if (!mHash || mStopHash || num != mHashNum) {
                return;
            }
            mHash->wait();
            delete mHash;
            mHash = nullptr;
            if (!ok) {
                mPart.remove();
                end(tr("%1 is not the file that was expected, so it was removed. Try again later.")
                    .arg(mQueue.head().name));
                return;
            }
            fileDone();
        }, Qt::QueuedConnection);
    });
    mHash->start();
}

void LlmLocal::fileDone()
{
    const File &f = mQueue.head();
    if (f.name == server().name) {
        unpack();
        return;
    }

    const QString path = dir() + "/" + f.name;
    QFile::remove(path);
    if (!mPart.rename(path)) {
        end(tr("Could not write %1: %2").arg(QDir::toNativeSeparators(path), mPart.errorString()));
        return;
    }
    mDone += f.size;
    mQueue.dequeue();
    next();
}

void LlmLocal::unpack()
{
    showProgress(tr("Unpacking llama-server..."));
    const QString tmp = dir() + "/unpack.tmp";
    QDir(tmp).removeRecursively();
    QDir().mkpath(tmp);

    // Comes with Windows 10 and later too, where it also unpacks zip files
    QString tar = "tar";
#ifdef Q_OS_WIN
    tar = qEnvironmentVariable("SystemRoot", "C:/Windows") + "/System32/tar.exe";
#endif
    mUnpack = new QProcess(this);
    mUnpack->setProcessChannelMode(QProcess::MergedChannels);
    connect(mUnpack, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            unpacked(false, mUnpack->errorString());
        }
    });
    connect(mUnpack, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
        unpacked(status == QProcess::NormalExit && code == 0, QString::fromLocal8Bit(mUnpack->readAll()));
    });
    mUnpack->start(tar, {"-xf", QDir::toNativeSeparators(mPart.fileName()), "-C", QDir::toNativeSeparators(tmp)});
}

void LlmLocal::unpacked(bool ok, const QString &log)
{
    mUnpack->deleteLater();
    mUnpack = nullptr;
    const QString tmp = dir() + "/unpack.tmp";
    if (!ok || programIn(tmp).isEmpty()) {
        QDir(tmp).removeRecursively();
        end(tr("Could not unpack llama-server. %1").arg(log.left(500)));
        return;
    }

    // Servers that run use the files of the version before
    emit changed();
    for (const auto &d: QDir(dir()).entryInfoList({"llama-*"}, QDir::Dirs)) {
        QDir(d.absoluteFilePath()).removeRecursively();
    }
    const File f = mQueue.dequeue();
    if (!QDir().rename(tmp, dir() + "/" + f.name.section(".", 0, 0))) {
        end(tr("Could not write %1.").arg(QDir::toNativeSeparators(dir())));
        return;
    }
    mPart.remove();
    mDone += f.size;
    next();
}

void LlmLocal::showProgress(const QString &what)
{
    const bool downloading = mPart.isOpen();
    if (downloading && mShown.isValid() && mShown.elapsed() < 250) {
        return;
    }
    mShown.start();

    const qint64 now = mDone + mPart.size();
    QString text = what;
    if (downloading) {
        text += tr(": %1 of %2").arg(sizeText(now), sizeText(mTotal));
        const double secs = mTime.elapsed() / 1000.0;
        if (secs > 3.0 && mReceived > 0) {
            const double speed = mReceived / secs;
            const int left = (mTotal - now) / speed;
            text += tr(", %1 MB/s, %2 left").arg(QLocale().toString(speed / 1.0e6, 'f', 1),
                                                 left >= 90 ? tr("%1 minutes").arg((left + 30) / 60) :
                                                              tr("%1 seconds").arg(left));
        }
    }
    emit progress(text, mTotal > 0 ? double(now) / mTotal : 0.0);
}

bool LlmLocal::remove(const QString &id)
{
    if (busyId() == id) {
        cancel();
    }
    // The server has the file open
    if (used().id == id) {
        setUsed(hasServer() ? QString() : noneId());
    }

    const QString path = dir() + "/" + model(id).file.name;
    QFile::remove(path + ".part");
    bool res = !QFile::exists(path) || QFile::remove(path);

    // llama-server is also for a file from somewhere else
    bool others = isBusy() || QFile::exists(ownFile());
    for (const auto &m: models()) {
        others = others || QFile::exists(dir() + "/" + m.file.name) || QFile::exists(dir() + "/" + m.file.name + ".part");
    }
    return (others || removeAll()) && res;
}

bool LlmLocal::removeAll()
{
    cancel();
    if (!used().id.isEmpty()) {
        setUsed(hasServer() ? QString() : noneId());
    }
    return QDir(dir()).removeRecursively();
}

// ---------------------------------------------------------------------------------------------------------------
// Speed test
// ---------------------------------------------------------------------------------------------------------------

LlmSpeed::LlmSpeed(QObject *parent) : QObject(parent)
{
    mPoll.setInterval(300);
    connect(&mPoll, &QTimer::timeout, this, &LlmSpeed::checkReady);
    connect(LlmLocal::instance(), &LlmLocal::changed, this, &LlmSpeed::stop);
}

LlmSpeed::~LlmSpeed()
{
    stop();
}

void LlmSpeed::start()
{
    if (mRunning || LlmLocal::used().id.isEmpty()) {
        return;
    }
    mRunning = true;
    mGpu = Result();
    mCpu = Result();
    emit LlmLocal::instance()->stopServers(tr("Stopped, as the speed test was started."));
    findGpu();
}

void LlmSpeed::stop()
{
    mRunning = false;
    mPoll.stop();
    if (mReply) {
        mReply->abort();
    }
    stopServer();
}

void LlmSpeed::stopServer()
{
    if (mServer) {
        mServer->disconnect(this);
        mServer->kill();
        mServer->waitForFinished(3000);
        mServer->deleteLater();
        mServer = nullptr;
    }
}

void LlmSpeed::findGpu()
{
    emit status(tr("Looking for a graphics card..."));
    mServer = new QProcess(this);
    mServer->setProcessChannelMode(QProcess::MergedChannels);
    mServer->setProcessEnvironment(LlmLocal::environment());
    auto listed = [this]() {
        if (!mServer) {
            return;
        }
        // A line for each, such as "  Vulkan0: NVIDIA GeForce RTX 2070 (8192 MiB, 7800 MiB free)"
        static const QRegularExpression rx("^\\s+\\w+: (.+?)(?: \\(\\d+ MiB.*)?$", QRegularExpression::MultilineOption);
        const QString text = QString::fromUtf8(mServer->readAll()).section("Available devices:", 1);
        mGpu.name = rx.match(text).captured(1).trimmed();
        stopServer();
        measure(!mGpu.name.isEmpty());
    };
    connect(mServer, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, listed);
    connect(mServer, &QProcess::errorOccurred, this, [listed](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            listed();
        }
    });
    mServer->start(LlmLocal::program(), {"--list-devices"});
}

void LlmSpeed::measure(bool gpu)
{
    mIsGpu = gpu;
    emit status(gpu ? tr("Measuring the graphics card...") : tr("Measuring the processor..."));

    // Not the port of the model, which other windows of VESC Tool can use
    QTcpServer port;
    port.listen(QHostAddress::LocalHost);
    mPort = port.serverPort();
    port.close();

    mLog.clear();
    mServer = new QProcess(this);
    mServer->setProcessChannelMode(QProcess::MergedChannels);
    mServer->setProcessEnvironment(LlmLocal::environment());
    connect(mServer, &QProcess::readyRead, this, [this]() {
        mLog = (mLog + QString::fromUtf8(mServer->readAll())).right(2000);
    });
    connect(mServer, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this]() {
        done(tr("the model does not run on it"));
    });
    connect(mServer, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            done(tr("the model does not run on it"));
        }
    });
    mTime.start();
    mServer->start(LlmLocal::program(), LlmLocal::arguments(gpu, mPort));
    mPoll.start();
}

void LlmSpeed::checkReady()
{
    if (mTime.elapsed() > 180000) {
        done(tr("it takes more than 3 minutes"));
    } else if (!mReply) {
        mReply = mNet.get(QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/health").arg(mPort))));
        auto reply = mReply.data();
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            mReply = nullptr;
            if (mRunning && reply->error() == QNetworkReply::NoError) {
                ask();
            }
        });
    }
}

void LlmSpeed::ask()
{
    // Text as in a real question. The answer has a fixed length, so that both do the same.
    QFile file("documentation:faults/current.md");
    file.open(QIODevice::ReadOnly);
    const QJsonObject body({{"prompt", QString::fromUtf8(file.readAll()).left(3000)}, {"n_predict", 40},
                            {"ignore_eos", true}, {"cache_prompt", false}, {"temperature", 0.0}});
    QNetworkRequest req(QUrl(QString("http://127.0.0.1:%1/completion").arg(mPort)));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("Authorization", "Bearer " + LlmLocal::key().toUtf8());
    mReply = mNet.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    auto reply = mReply.data();
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        mReply = nullptr;
        if (!mRunning) {
            return;
        }
        const auto timings = QJsonDocument::fromJson(reply->readAll()).object()["timings"].toObject();
        Result &r = mIsGpu ? mGpu : mCpu;
        r.read = timings["prompt_per_second"].toDouble();
        r.write = timings["predicted_per_second"].toDouble();
        done(r.isValid() ? QString() : tr("the model gave no answer"));
    });
}

// error is empty when the values are there
void LlmSpeed::done(const QString &error)
{
    if (!mRunning) {
        return;
    }
    (mIsGpu ? mGpu : mCpu).error = error;
    mPoll.stop();
    if (mReply) {
        auto reply = mReply.data();
        mReply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    stopServer();
    if (mIsGpu) {
        measure(false);
    } else {
        mRunning = false;
        emit finished();
    }
}
