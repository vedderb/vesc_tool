// QCodeEditor
#include <LispHighlighter>
#include <QSyntaxStyle>
#include <QLanguage>
#include <QLispCompleter>
#include <QCXXHighlighter>

// Qt
#include <QFile>
#include <QTextBlock>


LispHighlighter::LispHighlighter(const QStringList &docPaths, QTextDocument* document) :
    QStyleSyntaxHighlighter(document),
    m_highlightRules(),
    m_keywords(),
    m_keyRegex(R"(("[^\r\n:]+?")\s*:)")
{
    Q_INIT_RESOURCE(qcodeeditor_resources);
    QFile fl(":/languages/lisp.xml");

    if (!fl.open(QIODevice::ReadOnly))
    {
        return;
    }

    QLanguage language(&fl);

    if (!language.isLoaded())
    {
        return;
    }

    auto keys = language.keys();
    for (auto&& key : keys)
    {
        for (auto&& name : language.names(key))
        {
            m_keywords[name] = key;
        }
    }

    for (auto &entry: QLispCompleter::readDoc(docPaths))
    {
        if (!m_keywords.contains(entry.name))
        {
            m_keywords[entry.name] = "Type";
        }
    }

    // Numbers
    m_highlightRules.append({
        QRegularExpression(R"((?<=\b|\s|^)(?i)(?:(?:(?:(?:(?:\d+(?:'\d+)*)?\.(?:\d+(?:'\d+)*)(?:e[+-]?(?:\d+(?:'\d+)*))?)|(?:(?:\d+(?:'\d+)*)\.(?:e[+-]?(?:\d+(?:'\d+)*))?)|(?:(?:\d+(?:'\d+)*)(?:e[+-]?(?:\d+(?:'\d+)*)))|(?:0x(?:[0-9a-f]+(?:'[0-9a-f]+)*)?\.(?:[0-9a-f]+(?:'[0-9a-f]+)*)(?:p[+-]?(?:\d+(?:'\d+)*)))|(?:0x(?:[0-9a-f]+(?:'[0-9a-f]+)*)\.?(?:p[+-]?(?:\d+(?:'\d+)*))))[lf]?)|(?:(?:(?:[1-9]\d*(?:'\d+)*)|(?:0[0-7]*(?:'[0-7]+)*)|(?:0x[0-9a-f]+(?:'[0-9a-f]+)*)|(?:0b[01]+(?:'[01]+)*))(?:u?l{0,2}|l{0,2}u?)))(?=\b|\s|$))"),
        "Number"
    });
}

void LispHighlighter::highlightBlock(const QString& text)
{
    auto apply = [this](int start, int length, const QString& format) {
        setFormat(start, length, syntaxStyle()->getFormat(format));
    };
    int prev = previousBlockState();
    auto trimmed = text.trimmed();

    if ((prev == InC || prev == InCComment) && trimmed != "@VESC_C_END") {
        if (!m_cHighlighter) {
            m_cHighlighter = new QCXXHighlighter();
            m_cHighlighter->setParent(this);
        }
        setCurrentBlockState(m_cHighlighter->forEachMatch(text, apply, prev == InCComment) ? InCComment : InC);
        return;
    }

    bool inString = forEachMatch(text, apply, prev == InString);
    setCurrentBlockState(trimmed == "@VESC_C_BEGIN" ? InC : inString ? InString : 0);
}

bool LispHighlighter::isCLine(const QTextBlock& block)
{
    int prev = block.previous().userState();
    return (prev == InC || prev == InCComment) && block.text().trimmed() != "@VESC_C_END";
}

bool LispHighlighter::forEachMatch(const QString& text,
                                   const std::function<void(int, int, const QString&)>& apply,
                                   bool inString) const
{
    // Looking up each symbol is hundreds of times faster than matching one expression per keyword
    static const QRegularExpression symbolRegex(R"([^\s()\[\]{}"'`,;]+)");
    auto symbols = symbolRegex.globalMatch(text);

    while (symbols.hasNext()) {
        auto match = symbols.next();
        auto keyword = m_keywords.constFind(match.captured());

        if (keyword != m_keywords.constEnd()) {
            apply(match.capturedStart(), match.capturedLength(), keyword.value());
        }
    }

    for (auto&& rule : m_highlightRules) {
        auto matchIterator = rule.pattern.globalMatch(text);

        while (matchIterator.hasNext()) {
            auto match = matchIterator.next();

            apply(
                match.capturedStart(),
                match.capturedLength(),
                rule.formatName
            );
        }
    }

    // Strings, comments and character literals such as \#( are scanned in order, as each can contain
    // the characters that start the others
    int stringStart = 0;
    for (int i = 0; i < text.size(); i++) {
        if (inString) {
            if (text.at(i) == '\\') {
                i++;
            } else if (text.at(i) == '"') {
                apply(stringStart, i + 1 - stringStart, "String");
                inString = false;
            }
        } else if (text.at(i) == '"') {
            inString = true;
            stringStart = i;
        } else if (text.at(i) == ';') {
            apply(i, text.size() - i, "Comment");
            break;
        } else if (QStringView(text).mid(i).startsWith(QStringLiteral("\\#"))) {
            apply(i, qMin(3, int(text.size()) - i), "String");
            i += 2;
        }
    }

    if (inString) {
        apply(stringStart, text.size() - stringStart, "String");
    }

    // Special treatment for key regex
    auto matchIterator = m_keyRegex.globalMatch(text);

    while (matchIterator.hasNext()) {
        auto match = matchIterator.next();

        apply(
            match.capturedStart(1),
            match.capturedLength(1),
            "Keyword"
        );
    }

    return inString;
}
