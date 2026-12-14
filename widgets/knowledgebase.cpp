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

#include "knowledgebase.h"
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonArray>
#include <QUrlQuery>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <algorithm>
#include <cmath>

static const QString kApi = "https://www.vesclabs.com/wp-json/wp/v2/";
static const struct {
    QString type;
    QString section;
    QString note;
} kTypes[] = {
    {"glossary_term", QObject::tr("Glossary"), ""},
    // Other vendors also make VESC-based hardware, which the answers about the products of VESC Labs do not cover
    {"vesc_faq", QObject::tr("VESC Labs FAQ"), QObject::tr("This answer is about hardware from VESC Labs. "
                                                           "Devices from other vendors may work differently.")},
};

static QSet<QString> words(const QString &text)
{
    static const QSet<QString> stop = {
        "of", "to", "in", "is", "on", "or", "an", "be", "by", "it", "as", "at", "if", "no", "so", "do", "we", "up",
        "my", "me", "the", "and", "for", "with", "that", "this", "are", "from", "you", "your", "not", "but", "have",
        "has", "will", "when", "what", "how", "which", "use", "used", "using", "into", "does", "its", "than", "then",
        "also", "more", "less", "only", "all", "any", "one", "two", "set", "value", "max", "min"
    };
    static const QRegularExpression rx("[a-z0-9]+");

    // Without hyphens, so that Cut-Off is the same word as cutoff
    QSet<QString> res;
    for (const auto &m: rx.globalMatch(text.toLower().remove('-'))) {
        if (m.capturedLength() >= 2 && !stop.contains(m.captured())) {
            res.insert(m.captured());
        }
    }
    return res;
}

KnowledgeBase::KnowledgeBase(QObject *parent) : QObject(parent)
{
    mDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/knowledge_base";
}

// The entries that share the most words with a help text, where rare words and words in titles count more. An
// entry needs a word of the title of the text, so that long texts such as the license do not match by their many
// words alone.
QVector<const KnowledgeBase::Entry*> KnowledgeBase::related(const QString &title, const QString &text) const
{
    QSet<QString> titleWords = words(title);
    QSet<QString> query = titleWords + words(text);
    QVector<QPair<double, const Entry*>> scores;

    for (const auto &e: mEntries) {
        if (!e.words.intersects(titleWords)) {
            continue;
        }

        double score = 0.0;
        for (const auto &w: query) {
            if (e.words.contains(w)) {
                score += std::log(double(mEntries.size()) / mWordCount.value(w)) *
                         (titleWords.contains(w) ? 2 : 1) * (e.titleWords.contains(w) ? 2 : 1);
            }
        }
        scores.append({score, &e});
    }

    std::sort(scores.begin(), scores.end(), [](const auto &a, const auto &b) { return a.first > b.first; });

    QVector<const Entry*> res;
    for (const auto &s: scores) {
        if (res.size() == 4 || s.first < qMax(8.0, 0.6 * scores.first().first)) {
            break;
        }
        res.append(s.second);
    }
    return res;
}

const KnowledgeBase::Entry *KnowledgeBase::entryByLink(const QUrl &url) const
{
    auto key = [](const QUrl &u) {
        return u.adjusted(QUrl::RemoveScheme | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::StripTrailingSlash);
    };

    for (const auto &e: mEntries) {
        if (key(QUrl(e.link)) == key(url)) {
            return &e;
        }
    }
    return nullptr;
}

// Points the images of the site to their copies on disk, as QTextBrowser does not download images. The ones
// not downloaded yet are left out until imageReady.
QString KnowledgeBase::localImages(const QString &html, int maxWidth)
{
    static const QRegularExpression rx("<img\\b[^>]*?\\bsrc=\"(https?://[^\"]+)\"[^>]*>");
    QString res;
    qsizetype last = 0;

    for (const auto &m: rx.globalMatch(html)) {
        res += html.mid(last, m.capturedStart() - last);
        last = m.capturedEnd();

        QUrl url(m.captured(1));
        QString path = imagePath(url);
        QSize size = QImageReader(path).size();
        if (size.isValid()) {
            res += QString("<img src=\"%1\" width=\"%2\">").
                   arg(QUrl::fromLocalFile(path).toString()).arg(qMin(size.width(), maxWidth));
        } else {
            fetchImage(url);
        }
    }

    return res + html.mid(last);
}

// Reads the copy on disk the first time, and updates it from the site until that has succeeded once
void KnowledgeBase::refresh()
{
    if (!mLoaded) {
        mLoaded = true;
        QDir().mkpath(mDir + "/img");
        QFile f(mDir + "/data.json");
        if (f.open(QIODevice::ReadOnly)) {
            load(QJsonDocument::fromJson(f.readAll()).object());
            emit updated();
        }
    }

    if (mPending > 0 || mUpToDate) {
        return;
    }

    mFetched = QJsonObject();
    mFailed = false;
    for (const auto &t: kTypes) {
        fetch(t.type, 1);
    }
}

// After the copy on disk is deleted, so that the next refresh downloads it again
void KnowledgeBase::clear()
{
    mLoaded = false;
    mUpToDate = false;
    mData = QJsonObject();
    mEntries.clear();
    mWordCount.clear();
    mImageFetches.clear();
    emit updated();
}

void KnowledgeBase::load(const QJsonObject &data)
{
    static const QRegularExpression rxStrip("<(style|script)\\b.*?</\\1>",
                                            QRegularExpression::DotMatchesEverythingOption);

    mData = data;
    mEntries.clear();
    mWordCount.clear();
    for (const auto &t: kTypes) {
        for (const auto &v: data.value(t.type).toArray()) {
            QJsonObject o = v.toObject();
            Entry e;
            e.section = t.section;
            e.note = t.note;
            e.title = QTextDocumentFragment::fromHtml(o["title"].toObject()["rendered"].toString()).toPlainText();
            e.link = o["link"].toString();
            e.html = o["content"].toObject()["rendered"].toString().remove(rxStrip);
            e.text = QTextDocumentFragment::fromHtml(e.html).toPlainText();
            e.titleWords = words(e.title);
            e.words = e.titleWords + words(e.text);
            for (const auto &w: e.words) {
                mWordCount[w]++;
            }
            mEntries.append(e);
        }
    }
}

void KnowledgeBase::fetch(const QString &type, int page)
{
    QUrl url(kApi + type);
    QUrlQuery q;
    q.addQueryItem("per_page", "100");
    q.addQueryItem("page", QString::number(page));
    q.addQueryItem("_fields", "link,title,content");
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setTransferTimeout();
    QNetworkReply *reply = mNet.get(req);
    mPending++;

    connect(reply, &QNetworkReply::finished, this, [this, reply, type, page]() {
        reply->deleteLater();
        mPending--;

        // A type that the site no longer has is empty rather than a failure, so that it does not stop all updates
        if (reply->error() == QNetworkReply::NoError) {
            QJsonArray items = mFetched.value(type).toArray();
            for (const auto &i: QJsonDocument::fromJson(reply->readAll()).array()) {
                items.append(i);
            }
            mFetched[type] = items;

            if (page < reply->rawHeader("X-WP-TotalPages").toInt()) {
                fetch(type, page + 1);
            }
        } else if (reply->error() == QNetworkReply::ContentNotFoundError) {
            mFetched[type] = QJsonArray();
        } else {
            mFailed = true;
        }

        if (mPending > 0 || mFailed) {
            return;
        }

        mUpToDate = true;
        if (mFetched != mData) {
            QFile f(mDir + "/data.json");
            if (f.open(QIODevice::WriteOnly)) {
                f.write(QJsonDocument(mFetched).toJson(QJsonDocument::Compact));
            }
            load(mFetched);
            emit updated();
        }
    });
}

void KnowledgeBase::fetchImage(const QUrl &url)
{
    // Tried once per session, so that rendering pages offline does not keep requesting them
    if (mImageFetches.contains(url)) {
        return;
    }
    mImageFetches.insert(url);

    QNetworkRequest req(url);
    req.setTransferTimeout();
    QNetworkReply *reply = mNet.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url]() {
        reply->deleteLater();
        QFile f(imagePath(url));
        if (reply->error() == QNetworkReply::NoError && f.open(QIODevice::WriteOnly)) {
            f.write(reply->readAll());
            f.close();
            emit imageReady(url);
        }
    });
}

QString KnowledgeBase::imagePath(const QUrl &url) const
{
    return mDir + "/img/" + QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha1).toHex() +
           "." + QFileInfo(url.path()).suffix();
}
