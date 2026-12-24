/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <algorithm>
#include <functional>
#include <string>
#include <regex>

#include <LispHighlighter>
#include <QSyntaxStyle>

#include "maddy/blockparser.h"
#include "utility.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * CodeBlockParser
 *
 * From Markdown: 3 times surrounded code (without space in the beginning)
 *
 * ```
 *  ```
 * some code
 *  ```
 * ```
 *
 * To HTML:
 *
 * ```
 * <pre><code>
 * some code
 * </code></pre>
 * ```
 *
 * @class
 */
class CodeBlockParser : public BlockParser
{
public:
    /**
   * ctor
   *
   * @method
   * @param {std::function<void(std::string&)>} parseLineCallback
   * @param {std::function<std::shared_ptr<BlockParser>(const std::string& line)>} getBlockParserForLineCallback
   */
    CodeBlockParser(
            std::function<void(std::string&)> parseLineCallback,
            std::function<std::shared_ptr<BlockParser>(const std::string& line)> getBlockParserForLineCallback
            )
        : BlockParser(parseLineCallback, getBlockParserForLineCallback)
        , isStarted(false)
        , isFinished(false)
    {}

    /**
   * IsStartingLine
   *
   * If the line starts with three code signs, then it is a code block.
   *
   * ```
   *  ```
   * ```
   *
   * @method
   * @param {const std::string&} line
   * @return {bool}
   */
    static bool
    IsStartingLine(const std::string& line)
    {
        static std::regex re("^[ \\t]*(?:`){3}[^`]*$");
        return std::regex_match(line, re);
    }

    /**
   * IsFinished
   *
   * @method
   * @return {bool}
   */
    bool
    IsFinished() const override
    {
        return this->isFinished;
    }

    bool
    IsInCode() const override
    {
        return this->isStarted && !this->isFinished;
    }

protected:
    bool
    isInlineBlockAllowed() const override
    {
        return false;
    }

    bool
    isLineParserAllowed() const override
    {
        return false;
    }

    void
    parseBlock(std::string& line) override
    {
        if (!this->isStarted) {
            this->indentation = getIndentationWidth(line);
            this->language = QString::fromStdString(line.substr(this->indentation + 3)).trimmed();
            this->isStarted = true;
            line = "";
            return;
        }

        if (QString::fromStdString(line).trimmed() != "```") {
            // Without the spaces that the start of the block has too
            this->code.append(QString::fromStdString(line.substr(std::min(this->indentation, getIndentationWidth(line)))));
            line = "";
            return;
        }

        QString cls = this->language.isEmpty() ? "" : " class=\"" + this->language.toHtmlEscaped() + "\"";
        QString code = codeToHtml();
        code.chop(1);
        // A cell gives the code padding. Qt also paints the cell color behind block elements and text directly in
        // the cell, which shows twice with a translucent color, so the code is in a span and not in a pre.
        line = "<table width=\"100%\"><tr><td class=\"code\" bgcolor=\"#26808080\"><span" + cls.toStdString() + ">" +
                code.toStdString() + "</span></td></tr></table>";
        this->isFinished = true;
    }

private:
    bool isStarted;
    bool isFinished;
    uint32_t indentation = 0;
    QString language;
    QStringList code;

    // Escapes the code and, for LispBM blocks, colors it like the Lisp editor
    QString
    codeToHtml() const
    {
        // Language models use other names too, or leave it out
        static const QStringList lisp = {"clj", "lisp", "lispbm", "lbm", "clojure", "scheme"};
        const QString first = this->code.value(0);
        const bool isLisp = lisp.contains(this->language.toLower()) ||
                (this->language.isEmpty() && (first.startsWith('(') || first.startsWith(';')));
        QSyntaxStyle *syntaxStyle = Utility::isDarkMode() ?
                    QSyntaxStyle::darkStyle() : QSyntaxStyle::defaultStyle();
        QString html;

        bool inString = false;

        for (const QString &text: this->code) {
            QVector<QString> formats(text.size());

            if (isLisp) {
                static const LispHighlighter highlighter;
                inString = highlighter.forEachMatch(text, [&formats](int start, int length, const QString &format) {
                    std::fill(formats.begin() + start, formats.begin() + start + length, format);
                }, inString);
            }

            for (int start = 0, end = 0; start < text.size(); start = end) {
                while (end < text.size() && formats.at(end) == formats.at(start)) {
                    end++;
                }

                QString part = text.mid(start, end - start).toHtmlEscaped();
                QBrush color = syntaxStyle->getFormat(formats.at(start)).foreground();
                if (color.style() != Qt::NoBrush) {
                    part = QString("<span style=\"color:%1;\">%2</span>").arg(color.color().name(), part);
                }
                html += part;
            }

            html += "\n";
        }

        return html;
    }
}; // class CodeBlockParser

// -----------------------------------------------------------------------------

} // namespace maddy
