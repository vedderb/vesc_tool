#pragma once

// QCodeEditor
#include <QStyleSyntaxHighlighter> // Required for inheritance
#include <QHighlightRule>

// Qt
#include <QRegularExpression>
#include <QVector>
#include <QHash>

// std
#include <functional>

class QSyntaxStyle;

/**
 * @brief Class, that describes C++ code
 * highlighter.
 */
class LispHighlighter : public QStyleSyntaxHighlighter
{
    Q_OBJECT
public:

    /**
     * @brief Constructor.
     * @param document Pointer to document.
     */
    explicit LispHighlighter(const QStringList &docPaths = QStringList(), QTextDocument* document=nullptr);

    /**
     * @brief Calls apply(start, length, formatName) for every match in text.
     * Later matches override earlier ones where they overlap.
     * inString tells if text starts inside a string, and the return value if it ends inside one.
     */
    bool forEachMatch(const QString& text,
                      const std::function<void(int, int, const QString&)>& apply,
                      bool inString = false) const;

protected:
    void highlightBlock(const QString& text) override;

private:
    QVector<QHighlightRule> m_highlightRules;
    QHash<QString, QString> m_keywords;
    QRegularExpression m_keyRegex;

};

