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

#ifndef HELPSERVER_H
#define HELPSERVER_H

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QScopedPointer>
#include <QTcpServer>
#include <QTimer>
#include "helpsearch.h"

class KnowledgeBase;
class ConfigParams;
class QTcpSocket;

// Serves the documentation, the help texts of the settings and the search of the help panel over HTTP as JSON, for a
// website that shows them. The FAQ of VESC Labs is there too, and is updated from vesclabs.com every hour.
// It only answers GET requests and knows nothing about who asks:
//
// /pages            All pages as HTML, and the version that they are for
// /img/name         A picture that is in the pages
// /search?q=words   What the search finds, the best first
// /health           Answers when the server works
//
// Links to pages and pictures start with doc:/ and go on with the address below the documentation of the website, such
// as doc:/can/setup/#wiring-and-termination and doc:/img/encoders/abi.svg.
class HelpServer : public QObject
{
    Q_OBJECT

public:
    // Runs until the program is stopped. For the command line, so it makes the application object too.
    static int run(int argc, char *argv[], const QString &port);
    ~HelpServer();

private:
    QTcpServer mServer;
    QScopedPointer<KnowledgeBase> mKb;
    QTimer mRefreshTimer;
    QTimer mUpdateDocsTimer;
    // Several pictures can arrive at almost the same time
    QTimer mBuildTimer;
    HelpSearch mSearch;
    QByteArray mPages;
    // By their address after /img/
    QHash<QString, QByteArray> mImages;
    // Where the help texts of the settings are, by their link in the search
    QHash<QString, QString> mSettings;
    // The short texts below the hits, by the text that they are from, as making them takes longer than the search
    mutable QHash<QString, QString> mExcerpts;
    // The same for the pages of vesclabs.com
    QHash<QString, QString> mOnline;
    int mConnections = 0;

    HelpServer();
    void refresh();
    void updateDocs();
    void build();
    QJsonArray docPages() const;
    QJsonArray onlinePages();
    QJsonArray settingPages(const ConfigParams *params, const QString &prefix, const QString &name);
    QString settingHtml(const QString &name, const QString &html);
    // The address on the website for a link of the help, or nothing when it is not there
    QString address(const QString &link) const;
    QString toWeb(const QString &markdown, const QString &link) const;
    void connected(QTcpSocket *socket);
    // What is at an address of the server, or nothing
    QByteArray get(const QUrl &url) const;
};

#endif // HELPSERVER_H
