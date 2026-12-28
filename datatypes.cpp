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


#include "datatypes.h"
#include "utility.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QImage>
#include <QImageReader>
#include <QRegularExpression>
#include <QString>
#include <algorithm>
#include <functional>

static QByteArray dataMime(const QByteArray &rawBytes)
{
    QByteArray mime = "image/*"; // Wildcard fallback

    if (rawBytes.startsWith("\xFF\xD8\xFF")) {
        mime = "image/jpeg";
    } else if (rawBytes.startsWith("\x89PNG\r\n\x1A\n")) {
        mime = "image/png";
    } else if (rawBytes.startsWith("GIF87a") || rawBytes.startsWith("GIF89a")) {
        mime = "image/gif";
    } else if (rawBytes.startsWith("RIFF") && rawBytes.mid(8, 4) == "WEBP") {
        mime = "image/webp";
    } else if (rawBytes.startsWith("BM")) {
        mime = "image/bmp";
    } else if (rawBytes.trimmed().startsWith("<svg") || rawBytes.trimmed().startsWith("<?xml")) {
        mime = "image/svg+xml";
    }

    return mime;
}

static QString dataUri(const QByteArray &rawBytes)
{
    return QString::fromLatin1("data:" + dataMime(rawBytes) + ";base64," + rawBytes.toBase64());
}

// Replaces the address of each image in Markdown, and in the HTML in it. The result of f is used when it is not empty.
static QString replaceImages(const QString &md, const std::function<QString(const QString &address)> &f)
{
    // The address can have parentheses, and a title after it
    static const QRegularExpression rx("!\\[[^\\]]*\\]\\(([^()]*(?:\\([^()]*\\)[^()]*)*)\\)|<img\\b[^>]*?\\bsrc=\"([^\"]+)\"",
                                       QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression title("\\s+\"[^\"]*\"$");
    QString res;
    qsizetype last = 0;
    for (const auto &m: rx.globalMatch(md)) {
        const int part = m.hasCaptured(2) ? 2 : 1;
        const QString address = f(m.captured(part).trimmed().remove(title));
        if (!address.isEmpty()) {
            res += md.mid(last, m.capturedStart(part) - last) + address;
            last = m.capturedEnd(part);
        }
    }
    return res + md.mid(last);
}

// Everybody downloads the images of all packages, so large ones are made smaller
static QByteArray shrinkImage(const QByteArray &data)
{
    const int maxWidth = 1000;
    QBuffer in;
    in.setData(data);
    QImageReader reader(&in);
    const QSize size = reader.size();
    const QByteArray mime = dataMime(data);
    if (mime == "image/svg+xml" || mime == "image/gif" || (size.width() <= maxWidth && data.size() < 50000)) {
        return data;
    }

    reader.setAutoTransform(true);
    QImage img = reader.read();
    if (img.isNull()) {
        return data;
    }
    const bool scaled = img.width() > maxWidth;
    if (scaled) {
        img = img.scaledToWidth(maxWidth, Qt::SmoothTransformation);
    }

    auto encoded = [&img](const char *format, int quality) {
        QByteArray res;
        QBuffer out(&res);
        out.open(QIODevice::WriteOnly);
        img.save(&out, format, quality);
        return res;
    };
    QByteArray res = encoded("PNG", 0);

    // JPEG for photos. Drawings and text look better as PNG, which is not much larger for them.
    const QImage alpha = img.convertToFormat(QImage::Format_Alpha8);
    bool opaque = true;
    for (int y = 0; y < alpha.height() && opaque; y++) {
        const uchar *line = alpha.constScanLine(y);
        opaque = std::all_of(line, line + alpha.width(), [](uchar a) { return a == 255; });
    }
    if (opaque) {
        const QByteArray jpg = encoded("JPG", 85);
        if (!jpg.isEmpty() && jpg.size() < res.size() / 2) {
            res = jpg;
        }
    }
    return !res.isEmpty() && (scaled || res.size() < data.size()) ? res : data;
}

void VescPackage::addImages(const QString &dir, bool onlyNew)
{
    QMap<QString, QByteArray> found;
    replaceImages(description_md, [&](const QString &address) {
        if (found.contains(address) || address.startsWith("data:")) {
            return QString();
        }
        if (onlyNew && images.contains(address)) {
            found.insert(address, images.value(address));
            return QString();
        }

        QByteArray data = QUrl(address).scheme().startsWith("http") ? Utility::downloadUrl(address) :
                    Utility::readAllFromFile(QDir(dir).filePath(QUrl::fromPercentEncoding(address.toUtf8())));
        QBuffer buf(&data);
        if (!data.isEmpty() && QImageReader(&buf).canRead()) {
            found.insert(address, shrinkImage(data));
        } else if (images.contains(address)) {
            found.insert(address, images.value(address));
        } else if (!onlyNew) {
            qWarning().noquote() << "Image in the description not found:" << address;
        }
        return QString();
    });
    images = found;
    if (!onlyNew && !images.isEmpty()) {
        qsizetype size = 0;
        for (const auto &i: std::as_const(images)) {
            size += i.size();
        }
        qDebug() << "Images in the description:" << images.size() << "with" << size / 1000 << "kB before compression";
    }

    // For older versions of VESC Tool, which only show this
    QStringList addresses;
    description = Utility::md2html(replaceImages(description_md, [&](const QString &address) {
        addresses.append(address);
        return QString("pkgimg:%1;").arg(addresses.size() - 1);
    }));
    static const QRegularExpression rx("pkgimg:(\\d+);");
    for (auto m = rx.match(description); m.hasMatch(); m = rx.match(description, m.capturedStart())) {
        description.replace(m.capturedStart(), m.capturedLength(), addresses.value(m.captured(1).toInt()));
    }
}

QString VescPackage::descriptionHtml(int maxWidth, double pixelRatio, bool drawSvg, QMap<QString, QVariant> &pictures)
{
    if (description_md.isEmpty()) {
        const bool isHtml = description.section('\n', 0, 0).contains("<!DOCTYPE HTML PUBLIC", Qt::CaseInsensitive);
        return isHtml ? description : Utility::md2html(description);
    }

    // The images are put in when the rest is HTML. An address in code is text, and gets its name back.
    QStringList addresses;
    const QString html = Utility::md2html(replaceImages(description_md, [&](const QString &address) {
        if (!images.contains(address)) {
            return QString();
        }
        addresses.append(address);
        return QString("pkgimg:%1;").arg(addresses.size() - 1);
    }));

    static const QRegularExpression rx("<img\\b[^>]*?\\bsrc=\"pkgimg:(\\d+);\"[^>]*>|pkgimg:(\\d+);");
    static const QRegularExpression widthRx("\\bwidth=\"(\\d+)\"");
    QString res;
    qsizetype last = 0;
    for (const auto &m: rx.globalMatch(html)) {
        res += html.mid(last, m.capturedStart() - last);
        last = m.capturedEnd();
        if (m.hasCaptured(2)) {
            res += addresses.value(m.captured(2).toInt()).toHtmlEscaped();
            continue;
        }

        QByteArray data = images.value(addresses.value(m.captured(1).toInt()));
        const bool svg = dataMime(data) == "image/svg+xml";
        if (svg) {
            // Qt SVG only takes one font, and not a list
            static const QRegularExpression fontRx("(\\bfont-family=\"[^\",]+),[^\"]*\"");
            data = QString::fromUtf8(data).replace(fontRx, "\\1\"").toUtf8();
        }
        // Qt keeps drawings by name, also those of other packages
        const QString name = "pkgimg:" + QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex();
        QBuffer buf(&data);
        QImageReader reader(&buf);
        const QSize size = reader.size();
        const auto wanted = widthRx.match(m.captured());
        const int width = qBound(1, wanted.hasMatch() ? wanted.captured(1).toInt() : size.width(), qMax(1, maxWidth));
        auto height = [&size](int w) { return qMax(1, qRound(double(w) * size.height() / qMax(1, size.width()))); };
        // Qt does not smooth images that it scales. A drawing is as sharp as the screen.
        const int pixels = qRound(width * pixelRatio);
        if (!size.isEmpty() && (pixels < size.width() || svg)) {
            reader.setScaledSize(QSize(pixels, height(pixels)));
        }
        pictures.insert(name, svg && !drawSvg ? QVariant(data) : QVariant(reader.read()));
        // Without the height, Qt has to load the image to make the layout
        res += QString("<img src=\"%1\" width=\"%2\"%3/>").arg(name).arg(width).
               arg(size.isEmpty() ? QString() : QString(" height=\"%1\"").arg(height(width)));
    }
    return res + html.mid(last);
}

QString VescPackage::iconSrc()
{
    const QByteArray &rawBytes = Utility::isDarkMode() ? icon : iconLight;
    return !rawBytes.isEmpty() ? dataUri(rawBytes) : "qrc" + Utility::getThemePath() + "icons/Package-96.png";
}
