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

#ifndef LISPSERVER_H
#define LISPSERVER_H

#include "lispcheck.h"
#include "lispdefinition.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QTcpServer>
#include <QTimer>

// A language server for LispBM, which other editors ask with the Language Server Protocol for what the LispBM editor
// has: the check of the code, the documentation, the completion and where something is defined. There is one of them for
// each editor.
class LispServer : public QObject
{
    Q_OBJECT

public:
    explicit LispServer(QObject *parent = nullptr);

    // Is asked over stdin and answers over stdout. Gives the exit code of the program.
    static int run(int argc, char **argv);

    // Those of the connected device, which go before what the editor asks for and what the code says
    void setTarget(const QString &platform, const QString &firmware);
    // Any part of what the editor sends
    void receive(const QByteArray &data);

signals:
    void send(const QByteArray &data);
    void finished(int exitCode);

private:
    struct Document {
        QString uri;
        QString path; // Empty when it is not a file
        QString text;
        int version = 0;
        LispCheck::Program program;
        bool changed = true; // Since it was checked, so that the files that use it are checked too
        QJsonArray shown;
    };

    QByteArray mInput;
    QMap<QString, Document> mDocuments; // Those that are open, by their URI
    QStringList mFiles; // All that were open, the last one first
    QStringList mCheck; // What has to be checked, by the URI
    QTimer mCheckTimer;
    QJsonObject mOptions;
    QString mPlatform;
    QString mFirmware;
    bool mInitialized = false;
    bool mShutdown = false;
    bool mFinished = false;

    void finish(int exitCode);
    void sendMessage(QJsonObject message);
    void handle(const QJsonObject &message);
    QJsonObject initialize(const QJsonObject &params);
    void setText(const QJsonObject &document, const QString &text);
    void closeDocument(const QString &uri);
    LispCheck::Program program(const Document &doc) const;
    QString platform(const Document &doc) const;
    QString firmware() const;
    QString textOf(const QString &path) const;
    void checkLater(const QString &uri, int ms);
    void checkNext();
    QJsonArray diagnostics(const Document &doc) const;
    QList<LispDoc> definitions(const Document &doc, int pos) const;
    QJsonValue hover(const Document &doc, int pos) const;
    QJsonValue completion(const Document &doc, int pos) const;
    QJsonObject resolved(QJsonObject item) const;
    QJsonValue definition(const Document &doc, int pos) const;
};

// Editors on this computer can connect to it while VESC Tool runs
class LispServerPort : public QObject
{
    Q_OBJECT

public:
    explicit LispServerPort(QObject *parent = nullptr);

    // 0 turns it off. Gives what is wrong when it cannot use the port.
    QString setPort(int port);
    void setTarget(const QString &platform, const QString &firmware);

private:
    QTcpServer mTcp;
    int mPort = 0;
    QString mPlatform;
    QString mFirmware;
};

#endif // LISPSERVER_H
