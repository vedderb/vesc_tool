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

#include "helpserver.h"
#include "knowledgebase.h"
#include "utility.h"
#include "docarchive.h"
#include "vescinterface.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTcpSocket>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>
#include <functional>

static const int kMaxRequest = 8 * 1024;
static const int kMaxQuery = 200;
// More than what Apache handles at the same time
static const int kMaxConnections = 200;
static const int kMaxHits = 20;
static const int kRefreshMs = 60 * 60 * 1000;

static QString fromHtml(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
}

static QString shortened(const QString &text, int max)
{
    return text.size() > max ? text.left(text.lastIndexOf(' ', max)).trimmed() + " ..." : text;
}

static QString replaceEach(const QString &text, const QRegularExpression &rx,
                           const std::function<QString(const QRegularExpressionMatch&)> &with)
{
    QString res;
    qsizetype last = 0;
    for (const auto &m: rx.globalMatch(text)) {
        res += text.mid(last, m.capturedStart() - last) + with(m);
        last = m.capturedEnd();
    }
    return res + text.mid(last);
}

// Only the tags for text, with links and pictures but no other attributes, so that a page of another site can neither
// change how the website looks nor run anything on it
static QString onlyText(const QString &html, const std::function<QString(const QString&)> &link)
{
    static const QSet<QString> allowed = {"p", "br", "strong", "b", "em", "i", "u", "a", "ul", "ol", "li", "h2", "h3", "h4",
                                          "h5", "h6", "pre", "code", "blockquote", "table", "thead", "tbody", "tr", "th",
                                          "td", "img", "figure", "figcaption", "sub", "sup", "hr"};
    static const QRegularExpression rxComment("<!--.*?-->", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression rxPart("<(/?)([a-zA-Z][a-zA-Z0-9]*)\\b([^<>]*)>|[<>]");
    static const QRegularExpression rxHref("\\bhref=\"([^\"]*)\"");
    static const QRegularExpression rxSrc("\\bsrc=\"(doc:/img/[A-Za-z0-9/._-]+)\"");
    static const QRegularExpression rxEmpty("<p>\\s*</p>\\s*");

    QString res = replaceEach(QString(html).remove(rxComment), rxPart, [&link](const QRegularExpressionMatch &m) {
        const QString tag = m.captured(2).toLower();
        if (tag.isEmpty()) {
            return QString(m.captured() == "<" ? "&lt;" : "&gt;");
        } else if (!allowed.contains(tag)) {
            return QString();
        } else if (!m.captured(1).isEmpty()) {
            return "</" + tag + ">";
        } else if (tag == "a") {
            const QString to = link(rxHref.match(m.captured(3)).captured(1));
            return to.isEmpty() ? QString("<a>") : QString("<a href=\"%1\">").arg(to);
        } else if (tag == "img") {
            const QString src = rxSrc.match(m.captured(3)).captured(1);
            return src.isEmpty() ? QString() : QString("<img src=\"%1\" alt=\"\">").arg(src);
        }
        return "<" + tag + ">";
    });
    res.replace("<table>", "<div class=\"docs-table\"><table>").replace("</table>", "</table></div>");
    return res.remove(rxEmpty);
}

// The help text of a setting with only what it needs on a website: paragraphs, bold, italic, links and drawings
QString HelpServer::settingHtml(const QString &name, const QString &html)
{
    QTextDocument doc;
    doc.setHtml(html);
    QStringList paragraphs, lines;
    auto endParagraph = [&]() {
        if (!lines.isEmpty()) {
            paragraphs.append("<p>" + lines.join("<br>") + "</p>");
            lines.clear();
        }
    };

    for (auto block = doc.begin();block.isValid();block = block.next()) {
        // Empty lines are the space between paragraphs
        if (block.text().trimmed().isEmpty()) {
            endParagraph();
            continue;
        }
        QString line;
        for (auto it = block.begin();!it.atEnd();it++) {
            const QTextCharFormat format = it.fragment().charFormat();
            if (format.isImageFormat()) {
                QByteArray svg = KnowledgeBase::svgFromUri(format.toImageFormat().name());
                if (!svg.isEmpty()) {
                    // Most computers do not have the font of VESC Tool
                    svg.replace("font-family=\"Roboto\"", "font-family=\"Roboto, Arial, sans-serif\"");
                    const QString file = "settings/" + QCryptographicHash::hash(svg, QCryptographicHash::Sha1).toHex() + ".svg";
                    mImages.insert(file, svg);
                    line += QString("<img src=\"doc:/img/%1\" alt=\"%2\">").arg(file, name.toHtmlEscaped());
                }
                continue;
            }
            QString text = it.fragment().text().toHtmlEscaped().replace(QChar::LineSeparator, "<br>");
            if (format.fontItalic()) {
                text = "<em>" + text + "</em>";
            }
            if (format.fontWeight() >= QFont::DemiBold) {
                text = "<strong>" + text + "</strong>";
            }
            if (format.anchorHref().startsWith("http")) {
                text = QString("<a href=\"%1\">%2</a>").arg(format.anchorHref().toHtmlEscaped(), text);
            }
            line += text;
        }
        if (!line.isEmpty()) {
            lines.append(line);
        }
    }
    endParagraph();
    return paragraphs.join("");
}

// Without the marks of the markdown, and only as much as fits in max characters
static QString excerpt(const QString &markdown, int max)
{
    static const QRegularExpression image("!\\[[^\\]]*\\]\\([^)]*\\)");
    // Only the start is needed, so not all of a long text is read
    return shortened(fromHtml(Utility::md2html(QString(markdown).remove(image).left(max * 4))), max);
}

// The first paragraph of a page, or its title when the page starts with something else
static QString summary(const KnowledgeBase::Entry &e)
{
    static const QRegularExpression rx("^[\\p{L}`*\\[]");
    const QString first = e.text.trimmed().section("\n\n", 0, 0);
    return rx.match(first).hasMatch() ? excerpt(first, 300) : e.section + ": " + e.title;
}

HelpServer::HelpServer()
{
    // The code in the pages has the colors for a dark background
    Utility::setDarkMode(true);

    mBuildTimer.setSingleShot(true);
    connect(&mBuildTimer, &QTimer::timeout, this, &HelpServer::build);
    connect(&mRefreshTimer, &QTimer::timeout, this, &HelpServer::refresh);
    connect(&mRefreshTimer, &QTimer::timeout, this, &HelpServer::updateDocs);
    mRefreshTimer.start(kRefreshMs);
    refresh();
    // With what is there first, as the download waits
    QTimer::singleShot(0, this, &HelpServer::updateDocs);

    connect(&mServer, &QTcpServer::newConnection, this, [this]() {
        while (auto socket = mServer.nextPendingConnection()) {
            connected(socket);
        }
    });
}

HelpServer::~HelpServer()
{
}

// The pages with what is on disk of those from vesclabs.com, and then again when there is something new. A new object, as
// one only asks the site until that has succeeded.
void HelpServer::refresh()
{
    mKb.reset(new KnowledgeBase);
    mKb->read();
    connect(mKb.data(), &KnowledgeBase::updated, this, [this]() { mBuildTimer.start(1000); });
    connect(mKb.data(), &KnowledgeBase::imageReady, this, [this]() { mBuildTimer.start(1000); });
    build();
    mKb->refresh();
}

// What is pushed to the repository of the documentation is on the website within an hour
void HelpServer::updateDocs()
{
    const QString before = DocArchive::version().commit;
    DocArchive::download();
    if (DocArchive::version().commit != before) {
        mKb->reloadDocs();
    }
}

void HelpServer::build()
{
    VescInterface vesc;
    Utility::configLoadLatest(&vesc);
    mSearch.build(*mKb, &vesc);
    mSettings.clear();
    mImages.clear();

    // The settings and the online pages first, as pages can link to them
    const QJsonArray motor = settingPages(vesc.mcConfig(), "motor", tr("Motor"));
    const QJsonArray app = settingPages(vesc.appConfig(), "app", tr("App"));
    const QJsonArray online = onlinePages();
    QJsonArray pages = docPages();
    if (pages.isEmpty()) {
        return;
    }
    for (const auto &list: {motor, app, online}) {
        for (const auto &p: list) {
            pages.append(p);
        }
    }

    for (const auto &dir: QDir("documentation:").entryList(QDir::Dirs, QDir::Name)) {
        const QDir img("documentation:" + dir + "/img");
        for (const auto &name: img.entryList(QDir::Files, QDir::Name)) {
            mImages.insert(dir + "/" + name, Utility::readAllFromFile(img.filePath(name)));
        }
    }
    const QDir images("documentation:reference/lispbm/images");
    for (const auto &name: images.entryList(QDir::Files, QDir::Name)) {
        const QString path = images.filePath(name);
        mImages.insert("lispbm-reference/" + name, name.endsWith(".png") ? KnowledgeBase::onWhite(path) :
                                                                           Utility::readAllFromFile(path));
    }

    mPages = QJsonDocument(QJsonObject({{"version", QString::number(VT_VERSION, 'f', 2)},
                                        {"released", VT_IS_TEST_VERSION == 0},
                                        {"commit", QT_STRINGIFY(VT_GIT_COMMIT)},
                                        {"documentation", DocArchive::version().commit},
                                        {"pages", pages}})).toJson(QJsonDocument::Compact);
}

QByteArray HelpServer::get(const QUrl &url) const
{
    if (url.path() == "/pages") {
        return mPages;
    } else if (url.path() == "/health") {
        return "{\"ok\":true}";
    } else if (url.path().startsWith("/img/")) {
        return mImages.value(url.path().mid(5));
    } else if (url.path() != "/search") {
        return QByteArray();
    }

    // A plus is a space in what a form sends
    const QUrlQuery fields(url.query(QUrl::FullyEncoded).replace('+', "%20"));
    const QString query = fields.queryItemValue("q", QUrl::FullyDecoded).left(kMaxQuery);
    // With typing the last word can be the start of one, as in the help panel
    const bool typing = fields.hasQueryItem("typing");
    bool isName = false;
    const auto lisp = mSearch.searchLisp(query, 6, typing, &isName);
    QVector<HelpSearch::Item> found;
    // More than are sent, as some of them are not on the website
    for (const auto &h: mSearch.search(query, 2 * kMaxHits, typing)) {
        if (!address(h.item->link).isEmpty()) {
            found.append(*h.item);
        }
    }
    found = isName ? lisp + found : found.first(qMin(8, int(found.size()))) + lisp + found.mid(8);

    // The table above the text of a function
    static const QRegularExpression rxPlatforms("^\\| *Platforms.*\n.*\n.*\n+");
    QJsonArray hits;
    for (const auto &item: found.first(qMin(kMaxHits, int(found.size())))) {
        hits.append(QJsonObject({{"title", item.title},
                                 {"place", item.place.isEmpty() ? item.section : item.place},
                                 {"address", address(item.link)},
                                 {"link", item.link},
                                 {"text", excerpt(QString(item.text).remove(rxPlatforms), 220)}}));
    }
    return QJsonDocument(QJsonObject({{"hits", hits}})).toJson(QJsonDocument::Compact);
}

// The same page can have different links in the texts
static QString onlineKey(const QString &link)
{
    return QUrl(link).toString(QUrl::RemoveScheme | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::StripTrailingSlash);
}

QString HelpServer::address(const QString &link) const
{
    static const QRegularExpression rx("^doc:/([a-z0-9-]+)/([A-Za-z0-9-]+)\\.md(#.*)?$");
    if (link.startsWith("param:")) {
        return mSettings.value(link);
    } else if (link.startsWith("http")) {
        return mOnline.value(onlineKey(link));
    }
    const auto m = rx.match(link);
    if (!m.hasMatch() || link.startsWith(KnowledgeBase::changelogs())) {
        return QString();
    }
    return m.captured(1) + "/" + (m.captured(2) == "README" ? QString() : m.captured(2) + "/") + m.captured(3);
}

// The HTML of the help panel is for the widgets of Qt, with tables around code and colors in the tags
QString HelpServer::toWeb(const QString &markdown, const QString &link) const
{
    static const auto dots = QRegularExpression::DotMatchesEverythingOption;
    static const QRegularExpression rxCode("<table width=\"100%\"><tr><td class=\"code\"[^>]*><span[^>]*>(.*?)</span></td></tr></table>", dots);
    static const QRegularExpression rxCell("<(t[hd])(?: bgcolor=\"[^\"]*\")?([^>]*)><span>(.*?)</span></\\1>", dots);
    static const QRegularExpression rxQuote("<table width=\"100%\"><tr><td class=\"(quote[^\"]*)\">(.*?)</td></tr></table>", dots);
    static const QRegularExpression rxImage("src=\"documentation:([a-z0-9-]+)/img/");
    static const QRegularExpression rxHeading("<h([1-6])>(.*?)</h\\1>", dots);
    static const QRegularExpression rxLink("<a href=\"([^\"]*)\"");

    QString html = Utility::md2html(markdown);
    const qsizetype start = html.indexOf("<body>") + 6;
    html = html.mid(start, html.lastIndexOf("</body>") - start);

    html.replace(rxCode, "<pre><code>\\1</code></pre>");
    html.replace(rxQuote, "<blockquote class=\"\\1\">\\2</blockquote>");
    html.replace(rxCell, "<\\1\\2>\\3</\\1>");
    html.replace("<table class=\"grid\">", "<div class=\"docs-table\"><table>");
    html.replace("</tbody></table>", "</tbody></table></div>");
    html.replace(rxImage, "src=\"doc:/img/\\1/");
    html.replace("src=\"documentation:reference/lispbm/images/", "src=\"doc:/img/lispbm-reference/");

    html = replaceEach(html, rxHeading, [](const QRegularExpressionMatch &m) {
        return QString("<h%1 id=\"%2\">%3</h%1>").
               arg(m.captured(1), HelpSearch::anchor(fromHtml(m.captured(2))).toHtmlEscaped(), m.captured(2));
    });
    return replaceEach(html, rxLink, [this, &link](const QRegularExpressionMatch &m) {
        if (m.captured(1).startsWith('#')) {
            return m.captured();
        }
        const QString to = address(QUrl(link).resolved(QUrl(m.captured(1))).toString());
        return to.isEmpty() ? m.captured() : QString("<a href=\"doc:/%1\"").arg(to);
    });
}

QJsonArray HelpServer::docPages() const
{
    QJsonArray res;
    for (const auto &e: mKb->entries()) {
        const QString to = e.markdown ? address(e.link) : QString();
        if (!to.isEmpty()) {
            res.append(QJsonObject({{"id", to.chopped(1)},
                                    {"section", e.section},
                                    {"title", e.title},
                                    {"summary", summary(e)},
                                    // What a report about the page, or about a part of it with the ID after it, names
                                    {"link", e.link},
                                    {"part", e.link + "#"},
                                    {"html", toWeb(e.text, e.link)}}));
        }
    }
    return res;
}

// The FAQ and glossary of VESC Labs, which say where the original is
QJsonArray HelpServer::onlinePages()
{
    static const QRegularExpression rxFile("src=\"((?:file|qrc):[^\"]+)\"");
    static const QRegularExpression rxName("^[a-z0-9-]+$");

    mOnline.clear();
    QVector<KnowledgeBase::Entry> faq, glossary;
    for (auto e: mKb->entries()) {
        const bool isGlossary = e.link.contains("/glossary-term/");
        const QString name = QUrl(e.link).path().split('/', Qt::SkipEmptyParts).value(1);
        if (e.markdown || !e.link.startsWith("https://") || !rxName.match(name).hasMatch()) {
            continue;
        }
        e.title = e.title.simplified();
        mOnline.insert(onlineKey(e.link), (isGlossary ? "glossary/" : "faq/") + name + "/");
        (isGlossary ? glossary : faq).append(e);
    }
    std::sort(glossary.begin(), glossary.end(), [](const KnowledgeBase::Entry &a, const KnowledgeBase::Entry &b) {
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });

    QJsonArray res;
    for (const auto &e: faq + glossary) {
        // Those that are not downloaded yet are left out until they are
        const QString html = replaceEach(mKb->localImages(e.html, 10000), rxFile, [this](const QRegularExpressionMatch &m) {
            const QUrl url(m.captured(1));
            const QString path = url.isLocalFile() ? url.toLocalFile() : ":" + url.path();
            const QString name = "vesclabs/" + QFileInfo(path).fileName();
            mImages.insert(name, Utility::readAllFromFile(path));
            return "src=\"doc:/img/" + name + "\"";
        });
        const QString text = onlyText(html, [this](const QString &link) {
            const QString to = address(link);
            return !to.isEmpty() ? "doc:/" + to : link.startsWith("http") ? link : QString();
        });
        res.append(QJsonObject({{"id", address(e.link).chopped(1)},
                                {"section", e.section},
                                {"title", e.title},
                                {"summary", shortened(e.text.simplified(), 300)},
                                {"note", e.note},
                                {"link", e.link},
                                {"part", e.link + "#"},
                                {"original", e.link},
                                // The descriptions of the pictures are empty on the site
                                {"html", QString(text).replace("alt=\"\"", "alt=\"" + e.title.toHtmlEscaped() + "\"")}}));
    }
    return res;
}

// A page for each group, as the help text of one setting is too short for a page
QJsonArray HelpServer::settingPages(const ConfigParams *params, const QString &prefix, const QString &name)
{
    QHash<QString, const HelpSearch::Item*> texts;
    for (const auto &i: mSearch.items()) {
        texts.insert(i.link, &i);
    }

    QJsonArray res;
    for (const auto &group: params->getGrouping()) {
        const QString id = "settings/" + HelpSearch::anchor(name + " " + group.first);
        const QString part = "param:" + prefix + "/";
        QString html;
        QStringList names;
        for (const auto &subgroup: group.second) {
            QString body, separator;
            for (const auto &param: subgroup.second) {
                if (param.startsWith("::sep::")) {
                    separator = param.mid(7);
                    continue;
                }
                const auto item = texts.value(part + param);
                if (!item || names.contains(param)) {
                    continue;
                }
                if (!separator.isEmpty()) {
                    body += "<p class=\"docs-separator\">" + separator.toHtmlEscaped() + "</p>";
                    separator.clear();
                }
                names.append(param);
                body += QString("<h3 id=\"%1\">%2</h3><p class=\"docs-setting\"><code>%1</code></p>%3\n").
                        arg(param.toHtmlEscaped(), item->title.toHtmlEscaped(),
                            settingHtml(item->title, params->getParamCopy(param).description));
                if (!mSettings.contains(part + param)) {
                    mSettings.insert(part + param, id + "/#" + param);
                }
            }
            if (!body.isEmpty()) {
                html += QString("<h2 id=\"%1\">%2</h2>\n").
                        arg("group-" + HelpSearch::anchor(subgroup.first), subgroup.first.toHtmlEscaped()) + body;
            }
        }
        if (!html.isEmpty()) {
            res.append(QJsonObject({{"id", id},
                                    {"section", tr("%1 Settings").arg(name)},
                                    {"title", tr("%1 Settings: %2").arg(name, group.first)},
                                    {"summary", tr("The help texts of the settings in %1 Settings > %2 in VESC Tool.").
                                                arg(name, group.first)},
                                    {"link", "doc:/" + id},
                                    {"part", part},
                                    {"html", html}}));
        }
    }
    return res;
}

// One request for each connection, which is enough for a website on the same computer
void HelpServer::connected(QTcpSocket *socket)
{
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    connect(socket, &QObject::destroyed, this, [this]() { mConnections--; });
    if (++mConnections > kMaxConnections) {
        socket->abort();
        socket->deleteLater();
        return;
    }
    QTimer::singleShot(10000, socket, [socket]() { socket->abort(); });

    auto send = [socket](const QByteArray &status, const QByteArray &body, const QByteArray &type = "application/json") {
        socket->write("HTTP/1.1 " + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " +
                      QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
    };
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, send]() {
        const QByteArray request = socket->peek(kMaxRequest);
        if (!request.contains("\r\n\r\n")) {
            if (request.size() >= kMaxRequest) {
                disconnect(socket, &QTcpSocket::readyRead, this, nullptr);
                send("431 Request Header Fields Too Large", "{}");
            }
            return;
        }

        disconnect(socket, &QTcpSocket::readyRead, this, nullptr);
        const QList<QByteArray> line = request.left(request.indexOf("\r\n")).split(' ');
        if (line.size() != 3 || !line.at(1).startsWith('/')) {
            send("400 Bad Request", "{}");
        } else if (line.at(0) != "GET") {
            send("405 Method Not Allowed", "{}");
        } else {
            const QUrl url = QUrl::fromEncoded(line.at(1));
            const QByteArray body = get(url);
            if (body.isEmpty()) {
                send("404 Not Found", "{}");
            } else {
                // The website knows the type of a picture from its name
                send("200 OK", body, url.path().startsWith("/img/") ? "application/octet-stream" : "application/json");
            }
        }
    });
}

int HelpServer::run(int argc, char *argv[], const QString &port)
{
    bool ok = false;
    const quint16 num = port.toUShort(&ok);
    if (!ok || num == 0) {
        qCritical().noquote() << "Invalid port" << port;
        return 1;
    }

    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    HelpServer server;
    if (server.mPages.isEmpty()) {
        qCritical() << "There is no documentation in this build";
        return 1;
    }
    if (!server.mServer.listen(QHostAddress::Any, num)) {
        qCritical().noquote() << "Could not listen on port" << num << server.mServer.errorString();
        return 1;
    }
    qDebug() << "Serving the documentation on port" << num;
    return app.exec();
}
