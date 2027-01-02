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
#include <QUrl>
#include <functional>

// The documentation of VESC Tool with its glossary, and the FAQ of the VESC Labs knowledge base, read from the WordPress
// REST API of vesclabs.com and kept on disk so that it works offline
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
        // The chapters of a long text are not in the list of all pages, as its first page has a list of them
        bool isChapter = false;
        // What people search for that is not in the text
        QString keywords;
        QString text;
    };

    struct Heading {
        int line;
        int level;
        QString title;
    };

    explicit KnowledgeBase(QObject *parent = nullptr);
    // The links of the changelogs start with it
    static QString changelogs() { return "doc:/changelog/"; }
    // Those of the terms in the glossary
    static QString glossary() { return "doc:/glossary/"; }
    // Those of the LispBM reference
    static QString lispReference() { return "doc:/lispbm-reference/"; }
    const QVector<Entry> &entries() const { return mEntries; }
    const Entry *entryByLink(const QUrl &url) const;
    QString localImages(const QString &html, int maxWidth, qreal pixelRatio);
    // Only the drawings that are built in, and those in the help texts of the settings
    static QString drawings(const QString &html, int maxWidth, qreal pixelRatio);
    // A picture as it is, or on white when it is transparent, as black text can't be read on a dark background
    static QByteArray onWhite(const QString &path);
    // The drawing in the data URI of an image in a help text, or nothing when it is something else
    static QByteArray svgFromUri(const QString &uri);
    // The pictures of a page have the path to its folder after this
    static QString resolveImages(const QString &markdown, const QString &folder);
    // Without the lines with # in code
    static QVector<Heading> headings(const QStringList &lines);
    void read();
    void refresh();
    void reload();
    void reloadDocs();
    bool update(const std::function<bool()> &keepOn);
    void updateFwChangelogs();

signals:
    void updated();
    void refreshed(bool ok);
    void imageReady(const QUrl &url);

private:
    static Entry readPage(const QString &path, const QString &link);
    void readDocs();
    void readGlossary();
    void readLispReference();
    void addChangelog(const QString &product, const QString &name, const QString &text);
    void load(const QJsonObject &data);
    void fetch(int page);
    void fetchImages();
    static QString imageName(const QUrl &url);

    QNetworkAccessManager mNet;
    QVector<Entry> mDocs;
    QVector<Entry> mEntries;
    QJsonObject mData;
    QJsonObject mFetched;
    QString mDir;
    int mPending = 0;
    bool mFailed = false;
    bool mLoaded = false;
};

#endif // KNOWLEDGEBASE_H
