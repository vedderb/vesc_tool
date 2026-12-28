/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <string>

#include "maddy/lineparser.h"

#include <QStandardPaths>
#include <QRegularExpression>
#include <QFile>
#include <QFileInfo>
#include "utility.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * ImageParser
 *
 * Has to be used before the `LinkParser`.
 *
 * @class
 */
class ImageParser : public LineParser
{
public:
    /**
   * Parse
   *
   * From Markdown: `![text](http://example.com/a.png)`
   *
   * To HTML: `<img src="http://example.com/a.png" alt="text"/>`
   *
   * @method
   * @param {std::string&} line The line to interpret
   * @return {void}
   */
    void
    Parse(std::string& line) override
    {
        static QRegularExpression req(R"(\!\[([^\]]*)\]\(([^()]*(?:\([^()]*\)[^()]*)*)\))");
        const QString in = QString::fromStdString(line);
        QString out;
        qsizetype last = 0;

        // A line can have several images
        for (const auto &match: req.globalMatch(in)) {
            QString imgPath = match.captured(2);

            if (!QFileInfo::exists(imgPath) && QUrl(imgPath).scheme().startsWith("http")) {
                QByteArray address = imgPath.toUtf8();
                const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/img/";
                const QString cached = dir + QString::number(Utility::crc32c((uint8_t*)address.data(), address.size())) +
                        "." + QFileInfo(QUrl(imgPath).path()).suffix();

                if (!QFileInfo::exists(cached)) {
                    QDir().mkpath(dir);
                    Utility::downloadUrlEventloop(imgPath, cached);
                }

                if (QFileInfo::exists(cached)) {
                    imgPath = cached;
                }
            }

            out += in.mid(last, match.capturedStart() - last) +
                    QString("<img src=\"%1\" alt=\"%2\"/>").arg(imgPath, match.captured(1));
            last = match.capturedEnd();
        }

        if (last > 0) {
            line = (out + in.mid(last)).toStdString();
        }
    }
}; // class ImageParser

// -----------------------------------------------------------------------------

} // namespace maddy
