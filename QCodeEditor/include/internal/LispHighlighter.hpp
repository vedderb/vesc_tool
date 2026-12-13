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
class QCXXHighlighter;
class QTextBlock;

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

    /**
     * @brief Tells if block is C code between @VESC_C_BEGIN and @VESC_C_END lines
     */
    static bool isCLine(const QTextBlock& block);

protected:
    void highlightBlock(const QString& text) override;

private:
    // Block states
    enum { InString = 1, InC = 2, InCComment = 3 };

    QVector<QHighlightRule> m_highlightRules;
    QHash<QString, QString> m_keywords;
    QRegularExpression m_keyRegex;
    // Highlights the C code blocks, made when the first one is seen
    QCXXHighlighter *m_cHighlighter = nullptr;

};

