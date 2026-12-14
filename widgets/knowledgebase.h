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
#include <QHash>
#include <QUrl>

// The FAQ and glossary of the VESC Labs knowledge base, read from the WordPress REST API of vesclabs.com and kept
// on disk so that they work offline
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
        QString text;
        QSet<QString> titleWords;
        QSet<QString> words;
    };

    explicit KnowledgeBase(QObject *parent = nullptr);
    const QVector<Entry> &entries() const { return mEntries; }
    const Entry *entryByLink(const QUrl &url) const;
    QVector<const Entry*> related(const QString &title, const QString &text) const;
    QString localImages(const QString &html, int maxWidth);
    void refresh();
    void clear();

signals:
    void updated();
    void imageReady(const QUrl &url);

private:
    void load(const QJsonObject &data);
    void fetch(const QString &type, int page);
    void fetchImage(const QUrl &url);
    QString imagePath(const QUrl &url) const;

    QNetworkAccessManager mNet;
    QVector<Entry> mEntries;
    QHash<QString, int> mWordCount;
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
