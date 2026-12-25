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

#ifndef KNOWLEDGEBASE_H
#define KNOWLEDGEBASE_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QJsonObject>
#include <QVector>
#include <QSet>
#include <QUrl>

// The documentation that is built in, and the FAQ and glossary of the VESC Labs knowledge base, read from the WordPress
// REST API of vesclabs.com and kept on disk so that they work offline
class KnowledgeBase : public QObject
{
    Q_OBJECT

public:
    struct Entry {
        QString section;
        QString note;
        QString title;
        QString link;
        QString html;
        // Pages of the documentation are markdown, in text, and have a link that starts with doc:
        bool markdown = false;
        // What people search for that is not in the text
        QString keywords;
        QString text;
    };

    explicit KnowledgeBase(QObject *parent = nullptr);
    // The links of the changelogs start with it
    static QString changelogs() { return "doc:/changelog/"; }
    const QVector<Entry> &entries() const { return mEntries; }
    // If the FAQ and glossary are here, which are downloaded
    bool isDownloaded() const { return mEntries.size() > mDocs.size(); }
    const Entry *entryByLink(const QUrl &url) const;
    QString localImages(const QString &html, int maxWidth, qreal pixelRatio = 1.0);
    // Only the drawings that are built in, and those in the help texts of the settings
    static QString drawings(const QString &html, int maxWidth, qreal pixelRatio);
    // The drawing in the data URI of an image in a help text, or nothing when it is something else
    static QByteArray svgFromUri(const QString &uri);
    void read();
    void refresh();
    void clear();
    void updateFwChangelog();

signals:
    void updated();
    void imageReady(const QUrl &url);

private:
    void readDocs();
    void addChangelog(const QString &product, const QString &name, const QString &text);
    void load(const QJsonObject &data);
    void fetch(const QString &type, int page);
    void fetchImage(const QUrl &url);
    QString imagePath(const QUrl &url) const;

    QNetworkAccessManager mNet;
    QVector<Entry> mDocs;
    QVector<Entry> mEntries;
    QJsonObject mData;
    QJsonObject mFetched;
    QSet<QUrl> mImageFetches;
    QString mDir;
    int mPending = 0;
    bool mFailed = false;
    bool mLoaded = false;
    bool mUpToDate = false;
};

#endif // KNOWLEDGEBASE_H
