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

#include "lispserver.h"
#include "lispindex.h"
#include "pages/pagelisp.h"
#include <QApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSettings>
#include <QTcpSocket>
#include <QThread>
#include <QUrl>
#include <cstdio>
#include <cstdlib>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {

// Of JSON-RPC and the protocol
enum Error { ParseError = -32700, InvalidRequest = -32600, MethodNotFound = -32601, NotInitialized = -32002 };
enum Severity { SeverityError = 1, SeverityWarning = 2 };
enum ItemKind { KindFunction = 3, KindVariable = 6, KindKeyword = 14 };

// Places are a line and a character in it, both from 0. The characters are those of QString.
int offsetOf(const QString &text, const QJsonObject &position)
{
    int start = 0;
    for (int line = position["line"].toInt(); line > 0; line--) {
        const int next = text.indexOf('\n', start);
        if (next < 0) {
            return text.size();
        }
        start = next + 1;
    }
    const int end = text.indexOf('\n', start);
    return qMin(start + qMax(0, position["character"].toInt()), end < 0 ? int(text.size()) : end);
}

QJsonObject positionOf(const QString &text, int offset)
{
    const auto before = QStringView(text).left(offset);
    return {{"line", int(before.count('\n'))}, {"character", int(offset - before.lastIndexOf('\n') - 1)}};
}

QJsonObject rangeOf(const QString &text, int start, int end)
{
    return {{"start", positionOf(text, start)}, {"end", positionOf(text, end)}};
}

// From where to where the symbol at a place is
QPair<int, int> symbolAt(const QString &text, int pos)
{
    auto isSymbol = [&text](int i) { return !text.at(i).isSpace() && !QStringLiteral("()[]{}\"'`,;").contains(text.at(i)); };
    int start = pos;
    int end = pos;
    while (start > 0 && isSymbol(start - 1)) {
        start--;
    }
    while (end < text.size() && isSymbol(end)) {
        end++;
    }
    return {start, end};
}

// The ends of the lines are those of the editor, and the check counts lines with \n
QString withoutReturns(QString text)
{
    return text.replace("\r\n", "\n").replace('\r', '\n');
}

} // namespace

LispServer::LispServer(QObject *parent) : QObject(parent)
{
    mCheckTimer.setSingleShot(true);
    connect(&mCheckTimer, &QTimer::timeout, this, &LispServer::checkNext);
}

int LispServer::run(int argc, char **argv)
{
#ifdef Q_OS_WIN
    _setmode(fileno(stdin), _O_BINARY);
    _setmode(fileno(stdout), _O_BINARY);
#endif
    // Only the messages may be on stdout, so what anything else prints goes to stderr
    QFile out;
    if (!out.open(dup(fileno(stdout)), QIODevice::WriteOnly | QIODevice::Unbuffered)) {
        qCritical() << "Could not open stdout";
        return 1;
    }
    dup2(fileno(stderr), fileno(stdout));

    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    LispServer server;
    connect(&server, &LispServer::send, &app, [&out](const QByteArray &data) { out.write(data); });
    connect(&server, &LispServer::finished, &app, [](int exitCode) { QApplication::exit(exitCode); });

    auto reader = QThread::create([&server]() {
        QByteArray data(65536, Qt::Uninitialized);
        for (int num = 1; num > 0;) {
            num = int(read(fileno(stdin), data.data(), data.size()));
            const QByteArray part = data.left(qMax(0, num));
            // Without anything the editor is gone
            QMetaObject::invokeMethod(&server, [&server, part]() { part.isEmpty() ? server.finish(1) : server.receive(part); });
        }
    });
    reader->start();

    // The thread can still wait for input, which nothing ends
    std::_Exit(app.exec());
}

void LispServer::finish(int exitCode)
{
    if (!mFinished) {
        mFinished = true;
        mCheckTimer.stop();
        emit finished(exitCode);
    }
}

void LispServer::setTarget(const QString &platform, const QString &firmware)
{
    if (platform != mPlatform || firmware != mFirmware) {
        mPlatform = platform;
        mFirmware = firmware;
        for (const auto &uri: mDocuments.keys()) {
            checkLater(uri, 0);
        }
    }
}

void LispServer::receive(const QByteArray &data)
{
    mInput.append(data);
    while (!mFinished && !mInput.isEmpty()) {
        // Lines such as Content-Length: 100 and an empty one are before each message. Anything else is not an editor, such as
        // a website that tries the port.
        static const QByteArray start = "content-";
        static const QRegularExpression sizeRx("content-length: *(\\d+)", QRegularExpression::CaseInsensitiveOption);
        const int header = mInput.indexOf("\r\n\r\n");
        const auto size = sizeRx.match(QString::fromLatin1(mInput.left(qMax(0, header))));
        if (!start.startsWith(mInput.left(start.size()).toLower()) || (header >= 0 && !size.hasMatch())) {
            qWarning() << "This is not a message of the Language Server Protocol";
            finish(1);
            return;
        }

        const qint64 end = header + 4 + size.captured(1).toLongLong();
        if (header < 0 || mInput.size() < end) {
            return;
        }
        const auto message = QJsonDocument::fromJson(mInput.mid(header + 4, end - header - 4));
        mInput.remove(0, end);
        if (message.isObject()) {
            handle(message.object());
        } else {
            sendMessage({{"id", QJsonValue()}, {"error", QJsonObject({{"code", ParseError}, {"message", "This is not JSON"}})}});
        }
    }
}

void LispServer::sendMessage(QJsonObject message)
{
    message["jsonrpc"] = "2.0";
    const QByteArray data = QJsonDocument(message).toJson(QJsonDocument::Compact);
    emit send("Content-Length: " + QByteArray::number(data.size()) + "\r\n\r\n" + data);
}

void LispServer::handle(const QJsonObject &message)
{
    const QString method = message["method"].toString();
    const QJsonObject params = message["params"].toObject();
    const QJsonObject document = params["textDocument"].toObject();
    const QString uri = document["uri"].toString();
    const Document doc = mDocuments.value(uri);
    const int pos = offsetOf(doc.text, params["position"].toObject());
    QJsonValue result;
    QJsonObject error;

    if (method.isEmpty()) {
        return; // An answer, but nothing was asked
    } else if (method == "exit") {
        finish(mShutdown ? 0 : 1);
        return;
    } else if (method == "initialize") {
        result = initialize(params);
    } else if (!mInitialized) {
        error = {{"code", NotInitialized}, {"message", "The first request has to be initialize"}};
    } else if (mShutdown) {
        error = {{"code", InvalidRequest}, {"message", "The server is shut down"}};
    } else if (method == "shutdown") {
        mShutdown = true;
    } else if (method == "textDocument/didOpen") {
        setText(document, document["text"].toString());
    } else if (method == "textDocument/didChange") {
        const auto changes = params["contentChanges"].toArray();
        if (!changes.isEmpty()) {
            setText(document, changes.last()["text"].toString());
        }
    } else if (method == "textDocument/didClose") {
        closeDocument(uri);
    } else if (method == "textDocument/hover") {
        result = hover(doc, pos);
    } else if (method == "textDocument/completion") {
        result = completion(doc, pos);
    } else if (method == "completionItem/resolve") {
        result = resolved(params);
    } else if (method == "textDocument/definition") {
        result = definition(doc, pos);
    } else {
        error = {{"code", MethodNotFound}, {"message", "There is no " + method}};
    }

    // What has no ID wants no answer
    if (message.contains("id")) {
        sendMessage({{"id", message["id"]}, error.isEmpty() ? qMakePair(QString("result"), result) :
                                                              qMakePair(QString("error"), QJsonValue(error))});
    }
}

QJsonObject LispServer::initialize(const QJsonObject &params)
{
    mInitialized = true;
    mOptions = params["initializationOptions"].toObject();
    return {{"capabilities", QJsonObject({
                 {"textDocumentSync", QJsonObject({{"openClose", true}, {"change", 1}})}, // The whole text
                 {"hoverProvider", true},
                 {"completionProvider", QJsonObject({{"resolveProvider", true}})},
                 {"definitionProvider", true}})},
            {"serverInfo", QJsonObject({{"name", "VESC Tool"}, {"version", QString::number(VT_VERSION, 'f', 2)}})}};
}

void LispServer::setText(const QJsonObject &document, const QString &text)
{
    const QString uri = document["uri"].toString();
    const bool isNew = !mDocuments.contains(uri);
    auto &doc = mDocuments[uri];
    doc.text = withoutReturns(text);
    doc.version = document["version"].toInt();
    doc.changed = true;
    if (isNew) {
        const QUrl url(uri);
        const QFileInfo fi(url.toLocalFile());
        doc.uri = uri;
        doc.path = !url.isLocalFile() ? QString() : (fi.exists() ? fi.canonicalFilePath() : fi.absoluteFilePath());
        if (!doc.path.isEmpty()) {
            mFiles.removeAll(doc.path);
            mFiles.prepend(doc.path);
        }
        // What the editor can ask for before the check
        doc.program = program(doc);
    }
    checkLater(uri, isNew ? 0 : 300);
}

void LispServer::closeDocument(const QString &uri)
{
    const auto doc = mDocuments.take(uri);
    mCheck.removeAll(uri);
    if (!doc.shown.isEmpty()) {
        sendMessage({{"method", "textDocument/publishDiagnostics"},
                     {"params", QJsonObject({{"uri", uri}, {"diagnostics", QJsonArray()}})}});
    }
    // The others use what is in the file again
    for (const auto &d: std::as_const(mDocuments)) {
        if (d.program.files.contains(doc.path)) {
            checkLater(d.uri, 0);
        }
    }
}

LispCheck::Program LispServer::program(const Document &doc) const
{
    QHash<QString, QString> open;
    for (const auto &d: mDocuments) {
        if (!d.path.isEmpty()) {
            open.insert(d.path, d.text);
        }
    }
    return LispCheck::program(doc.text, doc.path, mFiles + PageLisp::recentFiles(), open);
}

QString LispServer::platform(const Document &doc) const
{
    const QString named = doc.program.platform.isEmpty() ? mOptions["platform"].toString() : doc.program.platform;
    return mPlatform.isEmpty() ? named : mPlatform;
}

QString LispServer::firmware() const
{
    return mPlatform.isEmpty() ? mOptions["firmware"].toString() : mFirmware;
}

// As it is in the editor, and otherwise on the disk
QString LispServer::textOf(const QString &path) const
{
    for (const auto &d: mDocuments) {
        if (d.path == path) {
            return d.text;
        }
    }
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? withoutReturns(QString::fromUtf8(f.readAll())) : QString();
}

void LispServer::checkLater(const QString &uri, int ms)
{
    if (!mCheck.contains(uri)) {
        mCheck.append(uri);
    }
    if (ms > 0 || !mCheckTimer.isActive()) {
        mCheckTimer.start(ms);
    }
}

// One file at a time, so that questions of the editor are answered in between
void LispServer::checkNext()
{
    if (mCheck.isEmpty()) {
        return;
    }

    auto &doc = mDocuments[mCheck.takeFirst()];
    const auto before = doc.program.files;
    doc.program = program(doc);
    const auto shown = diagnostics(doc);
    if (shown != doc.shown) {
        doc.shown = shown;
        sendMessage({{"method", "textDocument/publishDiagnostics"},
                     {"params", QJsonObject({{"uri", doc.uri}, {"version", doc.version}, {"diagnostics", shown}})}});
    }

    if (doc.changed) {
        doc.changed = false;
        for (const auto &d: std::as_const(mDocuments)) {
            if (d.uri != doc.uri && (d.program.files.contains(doc.path) || doc.program.files.contains(d.path) ||
                                     before.contains(d.path))) {
                checkLater(d.uri, 0);
            }
        }
    }
    if (!mCheck.isEmpty()) {
        mCheckTimer.start(0);
    }
}

QJsonArray LispServer::diagnostics(const Document &doc) const
{
    QJsonArray res;
    const auto lines = doc.text.split('\n');
    auto add = [&](const QList<LispCheck::Issue> &issues, const QString &code) {
        for (const auto &i: issues) {
            if (i.hidden || i.line < 1 || i.line > lines.size()) {
                continue;
            }
            const auto place = LispCheck::place(i, lines.at(i.line - 1));
            QJsonObject d = {{"range", QJsonObject({{"start", QJsonObject({{"line", i.line - 1}, {"character", place.first}})},
                                                    {"end", QJsonObject({{"line", i.line - 1}, {"character", place.second}})}})},
                             {"severity", i.error && !i.unknown ? SeverityError : SeverityWarning},
                             {"source", "LispBM"}, {"message", i.text}};
            if (!code.isEmpty()) {
                d["code"] = code;
            }
            res.append(d);
        }
    };

    add(LispCheck::checkFile(doc.text, doc.program, platform(doc), firmware()), QString());
    if (mOptions["bytecode"].toBool(QSettings().value("compileLisp", true).toBool())) {
        add(LispCheck::notCompiled(doc.text), "bytecode");
    }
    return res;
}

// What the program defines, first the locals before the line of a place
QList<LispDoc> LispServer::definitions(const Document &doc, int pos) const
{
    const int start = LispDefinition::scopeStart(doc.text, pos);
    const int line = pos > 0 ? doc.text.lastIndexOf('\n', pos - 1) + 1 : 0;
    auto res = LispDefinition::docs(doc.text.mid(start, line - start), doc.path, LispDefinition::Local,
                                    doc.text.left(start).count('\n'));
    res += LispDefinition::docs(doc.text, doc.path, LispDefinition::Global);
    for (const auto &path: doc.program.files) {
        res += LispDefinition::docs(textOf(path), path, LispDefinition::Global);
    }
    return res + LispDefinition::extensions(doc.program.extensions);
}

QJsonValue LispServer::hover(const Document &doc, int pos) const
{
    const auto place = symbolAt(doc.text, pos);
    const QString name = doc.text.mid(place.first, place.second - place.first);
    if (name.isEmpty()) {
        return QJsonValue();
    }

    QString text;
    if (auto f = LispIndex::instance().function(name, platform(doc))) {
        text = f->text;
    } else {
        for (const auto &d: definitions(doc, pos)) {
            if (d.name == name) {
                text = d.doc;
                break;
            }
        }
    }
    return text.isEmpty() ? QJsonValue() :
                            QJsonObject({{"contents", QJsonObject({{"kind", "markdown"}, {"value", text}})},
                                         {"range", rangeOf(doc.text, place.first, place.second)}});
}

QJsonValue LispServer::completion(const Document &doc, int pos) const
{
    // Not in comments and strings, and not for numbers
    static const QRegularExpression stringRx("\"(\\\\.|[^\"\\\\])*\"");
    static const QRegularExpression noCodeRx("[;\"]");
    const int line = pos > 0 ? doc.text.lastIndexOf('\n', pos - 1) + 1 : 0;
    const int start = symbolAt(doc.text, pos).first;
    if (doc.text.mid(line, pos - line).remove(stringRx).contains(noCodeRx) || (start < pos && doc.text.at(start).isDigit())) {
        return QJsonValue();
    }

    // The editor may not know that a symbol can have a - in it, so it is told what to replace
    const QJsonObject range = rangeOf(doc.text, start, pos);
    QJsonArray items;
    QSet<QString> names;
    auto add = [&](const QString &name, ItemKind kind, const QString &text) {
        if (names.contains(name)) {
            return;
        }
        names.insert(name);
        QJsonObject item = {{"label", name}, {"kind", kind}, {"textEdit", QJsonObject({{"range", range}, {"newText", name}})}};
        if (!text.isEmpty()) {
            item["documentation"] = QJsonObject({{"kind", "markdown"}, {"value", text}});
            item["sortText"] = "0" + name;
        } else {
            item["data"] = platform(doc); // The documentation comes when it is asked for
            item["sortText"] = "1" + name;
        }
        items.append(item);
    };

    auto &index = LispIndex::instance();
    for (const auto &d: definitions(doc, pos)) {
        // Those of the hardware have no code
        static const QRegularExpression functionRx("```clj\\n.*\\((defun|defunret|defmacro)\\s");
        if (!index.function(d.name)) {
            add(d.name, d.doc.contains(functionRx) || !d.doc.contains("```clj") ? KindFunction : KindVariable, d.doc);
        }
    }
    for (const auto &name: index.names()) {
        const auto f = index.function(name, platform(doc));
        if (!f || LispIndex::isAvailable(*f, platform(doc), firmware())) {
            add(name, f ? KindFunction : KindKeyword, QString());
        }
    }
    return items;
}

QJsonObject LispServer::resolved(QJsonObject item) const
{
    auto f = LispIndex::instance().function(item["label"].toString(), item["data"].toString());
    if (f && !item.contains("documentation")) {
        item["documentation"] = QJsonObject({{"kind", "markdown"}, {"value", f->text}});
        if (!f->signature.isEmpty()) {
            item["detail"] = f->signature;
        }
    }
    return item;
}

QJsonValue LispServer::definition(const Document &doc, int pos) const
{
    const auto place = symbolAt(doc.text, pos);
    const QString name = doc.text.mid(place.first, place.second - place.first);
    if (name.isEmpty()) {
        return QJsonValue();
    }
    auto location = [](const QString &uri, const QString &text, int start, int length) {
        return QJsonObject({{"uri", uri}, {"range", rangeOf(text, start, start + length)}});
    };

    // The closest local above the place is the one in scope
    const int scope = LispDefinition::scopeStart(doc.text, pos);
    const auto local = doc.text.mid(scope, place.second - scope).lastIndexOf(LispDefinition::regex(LispDefinition::Local, name));
    const auto rx = LispDefinition::regex(local < 0 ? LispDefinition::Any : LispDefinition::Local, name);
    const auto own = rx.match(doc.text, local < 0 ? 0 : scope + local);
    if (own.hasMatch()) {
        return location(doc.uri, doc.text, own.capturedStart(1), own.capturedLength(1));
    }
    for (const auto &path: doc.program.files) {
        const QString text = textOf(path);
        const auto m = rx.match(text);
        if (m.hasMatch()) {
            QString uri = QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded());
            for (const auto &d: mDocuments) {
                uri = d.path == path ? d.uri : uri;
            }
            return location(uri, text, m.capturedStart(1), m.capturedLength(1));
        }
    }
    return QJsonValue();
}

LispServerPort::LispServerPort(QObject *parent) : QObject(parent)
{
    connect(&mTcp, &QTcpServer::newConnection, this, [this]() {
        while (auto socket = mTcp.nextPendingConnection()) {
            // Both are gone when the editor disconnects or when the port is closed
            auto server = new LispServer(socket);
            server->setTarget(mPlatform, mFirmware);
            connect(socket, &QTcpSocket::readyRead, server, [socket, server]() { server->receive(socket->readAll()); });
            connect(server, &LispServer::send, socket, [socket](const QByteArray &data) { socket->write(data); });
            connect(server, &LispServer::finished, socket, [socket]() { socket->disconnectFromHost(); });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    });
}

QString LispServerPort::setPort(int port)
{
    if (port == mPort) {
        return QString();
    }
    mPort = port;
    mTcp.close();
    qDeleteAll(mTcp.findChildren<QTcpSocket*>());
    if (port > 0 && !mTcp.listen(QHostAddress::LocalHost, port)) {
        mPort = 0;
        return mTcp.errorString();
    }
    return QString();
}

void LispServerPort::setTarget(const QString &platform, const QString &firmware)
{
    mPlatform = platform;
    mFirmware = firmware;
    for (auto server: mTcp.findChildren<LispServer*>()) {
        server->setTarget(platform, firmware);
    }
}
