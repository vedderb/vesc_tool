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
#include "utility.h"
#include "urls.h"
#include "docarchive.h"
#include "helpsearch.h"
#include <QEventLoop>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonArray>
#include <QUrlQuery>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QApplication>
#include <QBuffer>
#include <QPainter>
#include <QSvgRenderer>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QSet>
#include <QTextDocumentFragment>
#include <QTimer>

// The type of the entries on the site, which is also their name in the file on disk
static const QString kType = "vesc_faq";

KnowledgeBase::KnowledgeBase(QObject *parent) : QObject(parent)
{
    mDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/knowledge_base";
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

// The drawing is compressed. Qt can only uncompress data that ends with the checksum of zlib, so draw_images.py
// in the repository of the documentation puts that where a gzip file has its time.
QByteArray KnowledgeBase::svgFromUri(const QString &uri)
{
    const QByteArray gz = QByteArray::fromBase64(uri.section("data:image/svg+xml;base64,", 1).toLatin1());
    const auto reversed = [&gz](qsizetype pos) {
        QByteArray res = gz.mid(pos, 4);
        std::reverse(res.begin(), res.end());
        return res;
    };

    // The size is in the last bytes. Drawings are some kB.
    if (!gz.startsWith(QByteArray("\x1f\x8b\x08\x00", 4)) || gz.size() < 20 || !gz.endsWith(QByteArray(2, 0))) {
        return QByteArray();
    }
    return qUncompress(reversed(gz.size() - 4) + "\x78\xda" + gz.mid(10, gz.size() - 18) + reversed(4));
}

static QByteArray toPng(const QImage &img)
{
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return png;
}

// The drawings of the documentation and the help texts, as sharp as the screen allows. They have the colors of the dark theme.
static QString drawing(QByteArray svg, int maxWidth, qreal pixelRatio)
{
    static const QVector<QPair<QByteArray, QByteArray>> light = {
        {"#26282c", "#f3f4f6"}, {"#34373d", "#ffffff"}, {"#70757f", "#9aa0a8"}, {"#e4e4e4", "#202124"}, {"#a8adb5", "#5f6368"},
        {"#d9b44a", "#b78a10"}};

    // Qt SVG only takes one font, and not a list
    svg.replace("Roboto, Arial, sans-serif", QApplication::font().family().toUtf8());
    if (!Utility::isDarkMode()) {
        for (const auto &c: light) {
            svg.replace(c.first, c.second);
        }
    }

    QSvgRenderer r(svg);
    if (!r.isValid() || r.defaultSize().isEmpty()) {
        return QString();
    }
    // Larger in a wide panel, but not so large that the text in it looks out of place
    const int width = qBound(1, maxWidth, r.defaultSize().width() * 5 / 4);
    const int height = qMax(1, qRound(double(width) * r.defaultSize().height() / r.defaultSize().width()));
    QImage img(QSize(width, height) * pixelRatio, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    r.render(&p);
    p.end();

    return QString("<img src=\"data:image/png;base64,%1\" width=\"%2\" height=\"%3\">").
           arg(QString::fromLatin1(toPng(img).toBase64())).arg(width).arg(height);
}

QString KnowledgeBase::drawings(const QString &html, int maxWidth, qreal pixelRatio)
{
    static const QRegularExpression rx("<img\\b[^>]*?\\bsrc=\"(?:(documentation:[^\"]+)|(data:image/svg\\+xml;base64,[^\"]+))\"[^>]*>");
    return Utility::replaceEach(html, rx, [&](const QRegularExpressionMatch &m) {
        const QString path = m.captured(1);
        // The pictures of the mobile interface have twice its pixels, to be sharp
        const QSize size = path.isEmpty() || path.endsWith(".svg") ? QSize() :
                           QImageReader(path).size() / (path.startsWith("documentation:mobile/img/") ? 2 : 1);
        if (size.isValid()) {
            const QString src = path.endsWith(".png") && Utility::isDarkMode() ?
                        "data:image/png;base64," + QString::fromLatin1(onWhite(path).toBase64()) :
                        Utility::fileUrl(path).toString();
            return QString("<img src=\"%1\" width=\"%2\">").arg(src).arg(qMin(size.width(), maxWidth));
        }
        const QString pic = drawing(path.isEmpty() ? svgFromUri(m.captured(2)) :
                                                     Utility::readAllFromFile(path), maxWidth, pixelRatio);
        // Qt shows other pictures in help texts by itself, only not in the colors of the theme
        return pic.isEmpty() && path.isEmpty() ? m.captured() : pic;
    });
}

QByteArray KnowledgeBase::onWhite(const QString &path)
{
    const QByteArray data = Utility::readAllFromFile(path);
    const QImage img = QImage::fromData(data);
    if (!img.hasAlphaChannel()) {
        return data;
    }

    QImage res(img.size(), QImage::Format_RGB32);
    res.fill(Qt::white);
    QPainter p(&res);
    p.drawImage(0, 0, img);
    p.end();

    return toPng(res);
}

static const QRegularExpression &rxOnlineImage()
{
    static const QRegularExpression rx("<img\\b[^>]*?\\bsrc=\"(https?://[^\"]+)\"[^>]*>");
    return rx;
}

// Points the images of the site to their copies on disk, as QTextBrowser does not download images. The ones that are not
// there are left out until imageReady.
QString KnowledgeBase::localImages(const QString &html, int maxWidth, qreal pixelRatio)
{
    const QString res = Utility::replaceEach(html, rxOnlineImage(), [&](const QRegularExpressionMatch &m) {
        const QString path = "faq:" + imageName(m.captured(1));
        const QSize size = QImageReader(path).size();
        return !size.isValid() ? QString() : QString("<img src=\"%1\" width=\"%2\">").
                                 arg(Utility::fileUrl(path).toString()).arg(qMin(size.width(), maxWidth));
    });
    return drawings(res, maxWidth, pixelRatio);
}

// The title and what people search for are between two lines with --- at the start. There is no text when there is no file.
KnowledgeBase::Entry KnowledgeBase::readPage(const QString &path, const QString &link)
{
    static const QRegularExpression rxFront("^---\\n(.*?)\\n---\\s*", QRegularExpression::DotMatchesEverythingOption);

    Entry e;
    e.markdown = true;
    e.link = link;
    e.text = QString::fromUtf8(Utility::readAllFromFile(path)).remove('\r');
    const auto front = rxFront.match(e.text);
    for (const auto &line: front.captured(1).split('\n')) {
        if (line.startsWith("title: ")) {
            e.title = line.mid(7);
        } else if (line.startsWith("keywords: ") || line.startsWith("aliases: ")) {
            e.keywords = line.section(' ', 1);
        }
    }
    e.text.remove(0, front.capturedLength());
    return e;
}

// The pages of the documentation, with those of each folder in the order that its overview links to them
void KnowledgeBase::readDocs()
{
    static const QRegularExpression rxLink("\\]\\(([a-z0-9-]+\\.md)\\)");
    static const QRegularExpression rxTitle("^# (.*)\\s*");

    for (const auto &dir: QDir("documentation:").entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        QStringList names({"README.md"});
        QString section;
        for (int i = 0;i < names.size();i++) {
            Entry e = readPage("documentation:" + dir + "/" + names.at(i), "doc:/" + dir + "/" + names.at(i));
            if (e.text.isEmpty() || e.title.isEmpty()) {
                continue;
            }
            e.text = resolveImages(e.text, "documentation:" + dir);

            // The panel has the title above the text
            auto title = rxTitle.match(e.text.left(e.text.indexOf('\n') + 1));
            e.text.remove(0, title.capturedLength());
            if (i == 0) {
                section = title.captured(1).trimmed();
                for (const auto &m: rxLink.globalMatch(e.text)) {
                    if (!names.contains(m.captured(1))) {
                        names.append(m.captured(1));
                    }
                }
                for (const auto &name: QDir("documentation:" + dir).entryList({"*.md"}, QDir::Files, QDir::Name)) {
                    if (!names.contains(name)) {
                        names.append(name);
                    }
                }
            }
            e.section = section;
            mDocs.append(e);
        }
    }

    // The glossary first, as it can have links to the reference, but it is long and comes last in the list
    const int terms = mDocs.size();
    readGlossary();
    const int others = mDocs.size();
    readLispReference();
    addChangelog("Firmware", "firmware.md", Utility::fwChangeLog());
    addChangelog("VESC Express", "vesc-express.md", Utility::expressChangeLog());
    addChangelog("VESC Tool", "vesc-tool.md", Utility::vescToolChangeLog());
    std::rotate(mDocs.begin() + terms, mDocs.begin() + others, mDocs.end());
}

// A file for each term. All versions share them, so their links to pages name a version, and go to the page of this one.
void KnowledgeBase::readGlossary()
{
    static const QRegularExpression rxVersion("\\]\\(\\.\\./\\d+\\.\\d\\d/");

    QVector<Entry> terms;
    for (const auto &name: QDir("glossary:").entryList({"*.md"}, QDir::Files)) {
        Entry e = readPage("glossary:" + name, glossary() + name);
        e.section = tr("Glossary");
        e.text.replace(rxVersion, "](../");
        if (!e.title.isEmpty() && !e.text.isEmpty()) {
            terms.append(e);
        }
    }
    std::sort(terms.begin(), terms.end(), [](const Entry &a, const Entry &b) {
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    mDocs += terms;
}

QString KnowledgeBase::resolveImages(const QString &markdown, const QString &folder)
{
    // The titles of the pictures are left out, as maddy would read them as part of the path
    static const QRegularExpression rxHtml("\\bsrc=\"?(?:\\./)?(images|img)/([^\\s\">)]+)\"?");
    static const QRegularExpression rxMarkdown("\\]\\((?:\\./)?(images|img)/([^\\s)\"]+)[^)]*\\)");
    return QString(markdown).replace(rxHtml, "src=\"" + folder + "/\\1/\\2\"").
                             replace(rxMarkdown, "](" + folder + "/\\1/\\2)");
}

QVector<KnowledgeBase::Heading> KnowledgeBase::headings(const QStringList &lines)
{
    static const QRegularExpression rxHeading("^(#+) +(.*?)\\s*$");
    static const QRegularExpression rxMarkup("<[^>]*>|[`\\\\]");

    QVector<Heading> res;
    bool code = false;
    for (int i = 0;i < lines.size();i++) {
        code ^= lines.at(i).trimmed().startsWith("```");
        if (const auto m = rxHeading.match(lines.at(i)); !code && m.hasMatch()) {
            // One of them is only the character that quotes an expression
            const QString title = m.captured(2).remove(rxMarkup).trimmed();
            res.append({i, int(m.capturedLength(1)), title.isEmpty() ? m.captured(2) : title});
        }
    }
    return res;
}

// The files of the reference that have many chapters are as long as a book, so each chapter is a page. The links to and
// between them go to those pages then.
void KnowledgeBase::readLispReference()
{
    static const QString folder = "documentation:reference/lispbm";
    static const QRegularExpression rxLink("(\\]\\(|\\bhref=\")((?:\\./|\\.\\./reference/lispbm/)?)([A-Za-z0-9_-]+\\.md)?"
                                           "(?:#([^)\"\\s]+))?([)\"])");
    static const QRegularExpression rxRules("^(---\\s*)+|(\\s*\\n---)+$");
    static const int maxChapters = 20;

    // The pages that the files, and with # after that their headings, are on
    QHash<QString, QString> pages;
    // The file of each page
    QHash<QString, QString> files;
    auto add = [&](const QString &file, const QString &section, const QString &title, bool isChapter,
                   const QStringList &lines) {
        Entry e;
        e.markdown = true;
        e.section = section;
        e.title = title;
        e.isChapter = isChapter;
        e.text = resolveImages(lines.join('\n').trimmed(), folder);
        e.text.remove(rxRules);
        // README is the first page of a folder on the website
        const QString name = isChapter ? HelpSearch::anchor(title) :
                             file == "README.md" ? file.chopped(3) : file.chopped(3).replace('_', '-');
        e.link = lispReference() + name + ".md";
        for (int i = 2;files.contains(e.link);i++) {
            e.link = lispReference() + name + QString("-%1.md").arg(i);
        }
        if (!pages.contains(file)) {
            pages.insert(file, e.link);
        }
        files.insert(e.link, file);
        mDocs.append(e);
        return e.link;
    };

    const int first = mDocs.size();
    QStringList names = QDir(folder).entryList({"*.md"}, QDir::Files, QDir::Name);
    for (const QString name: {"lbmref.md", "README.md"}) {
        if (names.removeOne(name)) {
            names.prepend(name);
        }
    }
    for (const auto &name: names) {
        const QStringList lines = QString::fromUtf8(Utility::readAllFromFile(folder + "/" + name)).remove('\r').split('\n');
        QHash<int, Heading> headingAt;
        int chapters = 0;
        for (const auto &h: headings(lines)) {
            headingAt.insert(h.line, h);
            chapters += h.level == 2;
        }

        const bool split = chapters > maxChapters;
        const int page = mDocs.size();
        QString section, title;
        QStringList text, anchors;
        auto finish = [&]() {
            const bool isFirst = split && !section.isEmpty() && title == section && !pages.contains(name);
            if (text.join(QString()).trimmed().isEmpty() && !isFirst) {
                return;
            }
            const QString link = add(name, split ? section : tr("LispBM Libraries"), title, title != section, text);
            for (const auto &a: anchors) {
                if (!pages.contains(name + "#" + a)) {
                    pages.insert(name + "#" + a, a == anchors.first() ? link : link + "#" + a);
                }
            }
        };
        for (int i = 0;i < lines.size();i++) {
            const bool isHeading = headingAt.contains(i);
            const QString heading = headingAt.value(i).title;
            const bool isTitle = isHeading && section.isEmpty();
            if (isTitle || (split && isHeading && headingAt.value(i).level <= 2)) {
                finish();
                section = isTitle ? heading : section;
                title = heading;
                text.clear();
                anchors.clear();
            } else {
                text.append(lines.at(i));
            }
            if (isHeading) {
                anchors.append(HelpSearch::anchor(heading));
            }
        }
        finish();

        if (split) {
            QString list = "\n\n### " + tr("Chapters") + "\n\n";
            for (int i = page + 1;i < mDocs.size();i++) {
                list += "- [" + mDocs.at(i).title + "](" + mDocs.at(i).link + ")\n";
            }
            mDocs[page].text = (mDocs.at(page).text + list).trimmed();
        }
    }

    for (int i = 0;i < mDocs.size();i++) {
        Entry &e = mDocs[i];
        const QString file = files.value(e.link);
        e.text = Utility::replaceEach(e.text, rxLink, [&](const QRegularExpressionMatch &m) {
            // Only those from the reference can leave out the folder
            const bool isHere = i >= first && !m.captured(2).startsWith("..");
            const QString name = m.captured(3).isEmpty() ? file : m.captured(3);
            if (name.isEmpty() || !(isHere || m.captured(2).startsWith(".."))) {
                return m.captured();
            }
            const QString to = pages.value(m.captured(4).isEmpty() ? name : name + "#" + m.captured(4), pages.value(name));
            return to.isEmpty() ? m.captured() : m.captured(1) + to + m.captured(5);
        });
    }
}

void KnowledgeBase::addChangelog(const QString &product, const QString &name, const QString &text)
{
    Entry e;
    e.markdown = true;
    e.section = tr("Changelogs");
    e.title = product + " Changelog";
    e.link = changelogs() + name;
    e.text = QString(text).remove('\r');
    if (!e.text.isEmpty()) {
        mDocs.append(e);
    }
}

// The documentation, and the FAQ that is built in or was downloaded after that, once
void KnowledgeBase::read()
{
    if (mLoaded) {
        return;
    }

    mLoaded = true;
    if (mDocs.isEmpty()) {
        readDocs();
    }
    QFile f("faq:data.json");
    load(f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject());
    emit updated();
}

// Downloads the FAQ with its pictures
void KnowledgeBase::refresh()
{
    read();

    if (mPending > 0) {
        return;
    }

    mFetched = QJsonObject();
    mFailed = false;
    fetch(1);
}

// After the copy on disk is deleted
void KnowledgeBase::reload()
{
    mLoaded = false;
    read();
}

/**
 * @brief KnowledgeBase::update
 * Download the FAQ again, and wait for it.
 *
 * @param keepOn
 * Is asked again and again meanwhile, and stops the download when it returns false.
 *
 * @return
 * false when that did not work. The one from before is kept then.
 */
bool KnowledgeBase::update(const std::function<bool()> &keepOn)
{
    bool res = false;
    QEventLoop loop;
    QTimer timer;
    connect(&timer, &QTimer::timeout, this, [&]() {
        if (!keepOn()) {
            const auto replies = mNet.findChildren<QNetworkReply*>();
            for (auto reply: replies) {
                reply->abort();
            }
        }
    });
    timer.start(100);
    connect(this, &KnowledgeBase::refreshed, &loop, [&](bool ok) {
        res = ok;
        loop.quit();
    });
    refresh();
    loop.exec();
    return res;
}

// After newer documentation is downloaded, or removed
void KnowledgeBase::reloadDocs()
{
    if (mLoaded) {
        mDocs.clear();
        readDocs();
        load(mData);
        emit updated();
    }
}

// These changelogs come with the firmwares, so they can change when those are downloaded or removed
void KnowledgeBase::updateFwChangelogs()
{
    const QMap<QString, QString> texts = {{changelogs() + "firmware.md", Utility::fwChangeLog().remove('\r')},
                                          {changelogs() + "vesc-express.md", Utility::expressChangeLog().remove('\r')}};
    bool changed = false;
    for (auto list: {&mDocs, &mEntries}) {
        for (auto &e: *list) {
            const QString text = texts.value(e.link);
            if (!text.isEmpty() && e.text != text) {
                e.text = text;
                changed = true;
            }
        }
    }
    if (changed) {
        emit updated();
    }
}

void KnowledgeBase::load(const QJsonObject &data)
{
    static const QRegularExpression rxStrip("<(style|script)\\b.*?</\\1>",
                                            QRegularExpression::DotMatchesEverythingOption);

    mData = data;
    mEntries = mDocs;
    for (const auto &v: data.value(kType).toArray()) {
        QJsonObject o = v.toObject();
        Entry e;
        e.section = tr("VESC Labs FAQ");
        // Other vendors also make VESC-based hardware, which the answers about the products of VESC Labs do not cover
        e.note = tr("This answer is about hardware from VESC Labs. Devices from other vendors may work differently.");
        e.title = QTextDocumentFragment::fromHtml(o["title"].toObject()["rendered"].toString()).toPlainText();
        e.link = o["link"].toString();
        e.html = o["content"].toObject()["rendered"].toString().remove(rxStrip);
        e.text = QTextDocumentFragment::fromHtml(e.html).toPlainText();
        mEntries.append(e);
    }
}

void KnowledgeBase::fetch(int page)
{
    QUrl url(Urls::vescLabs + kType);
    QUrlQuery q;
    q.addQueryItem("per_page", "100");
    q.addQueryItem("page", QString::number(page));
    q.addQueryItem("_fields", "link,title,content");
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setTransferTimeout();
    QNetworkReply *reply = mNet.get(req);
    mPending++;

    connect(reply, &QNetworkReply::finished, this, [this, reply, page]() {
        reply->deleteLater();
        mPending--;

        // The one from before is kept when the site has no entries, as something is wrong with it then
        const QJsonArray fetched = QJsonDocument::fromJson(reply->readAll()).array();
        if (reply->error() == QNetworkReply::NoError && !fetched.isEmpty()) {
            QJsonArray items = mFetched.value(kType).toArray();
            for (const auto &i: fetched) {
                items.append(i);
            }
            mFetched[kType] = items;

            if (page < reply->rawHeader("X-WP-TotalPages").toInt()) {
                fetch(page + 1);
            }
        } else {
            mFailed = true;
        }

        if (mPending > 0) {
            return;
        } else if (mFailed) {
            emit refreshed(false);
            return;
        }

        if (mFetched != mData) {
            QDir().mkpath(mDir + "/img");
            QFile f(mDir + "/data.json"), date(mDir + "/version.txt");
            if (f.open(QIODevice::WriteOnly) && date.open(QIODevice::WriteOnly)) {
                f.write(QJsonDocument(mFetched).toJson(QJsonDocument::Compact));
                date.write("date " + QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toUtf8() + "\n");
                f.close();
                date.close();
                DocArchive::init();
            }
            load(mFetched);
            emit updated();
        }
        fetchImages();
    });
}

// The pictures in the FAQ that are not on disk
void KnowledgeBase::fetchImages()
{
    QSet<QUrl> urls;
    for (const auto &e: mEntries) {
        for (const auto &m: rxOnlineImage().globalMatch(e.html)) {
            const QUrl url(m.captured(1));
            if (!QImageReader("faq:" + imageName(url)).size().isValid()) {
                urls.insert(url);
            }
        }
    }

    if (urls.isEmpty()) {
        emit refreshed(true);
        return;
    }

    QDir().mkpath(mDir + "/img");
    mPending += urls.size();
    for (const auto &url: urls) {
        QNetworkRequest req(url);
        req.setTransferTimeout();
        QNetworkReply *reply = mNet.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, url]() {
            reply->deleteLater();
            QFile f(mDir + "/" + imageName(url));
            if (reply->error() == QNetworkReply::NoError && f.open(QIODevice::WriteOnly)) {
                f.write(reply->readAll());
                f.close();
                emit imageReady(url);
            }
            if (--mPending == 0) {
                emit refreshed(true);
            }
        });
    }
}

QString KnowledgeBase::imageName(const QUrl &url)
{
    return "img/" + QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha1).toHex() +
           "." + QFileInfo(url.path()).suffix();
}
