// QCodeEditor
#include <QLineNumberArea>
#include <QSyntaxStyle>
#include <QCodeEditor>
#include <QStyleSyntaxHighlighter>
#include <QCXXHighlighter>
#include <LispHighlighter>

// Qt
#include <QTextBlock>
#include <QPaintEvent>
#include <QMouseEvent>
#include <QFontDatabase>
#include <QScrollBar>
#include <QAbstractTextDocumentLayout>
#include <QTextCharFormat>
#include <QCursor>
#include <QCompleter>
#include <QAbstractItemView>
#include <QShortcut>
#include <QMimeData>
#include <QRegularExpression>
#include <QDebug>
#include <QToolTip>
#include "utility.h"

static QVector<QPair<QString, QString>> parentheses = {
    {"(", ")"},
    {"{", "}"},
    {"[", "]"},
};

QCodeEditor::QCodeEditor(QWidget* widget) :
    QPlainTextEdit(widget),
    m_highlighter(nullptr),
    m_syntaxStyle(nullptr),
    m_lineNumberArea(new QLineNumberArea(this)),
    m_completer(nullptr),
    m_searchIsCaseSensitive(false),
    m_autoIndentation(true),
    m_autoParentheses(true),
    m_replaceTab(true),
    m_tabReplace(QString(4, ' ')),
    m_commentStr("//"),
    m_indentStartStr("{"),
    m_indentEndStr("}"),
    m_separateMinus(true),
    m_highlightBlocks(false),
    m_highlightOccurrences(false)
{

    initFont();
    performConnections();

    if (Utility::isDarkMode()) {
        setSyntaxStyle(QSyntaxStyle::darkStyle());
    } else {
        setSyntaxStyle(QSyntaxStyle::defaultStyle());
    }
}

void QCodeEditor::initFont()
{    
    QFont font;
    font.setFamily("DejaVu Sans Mono");
    font.setPointSize(11);

    setFont(font);
}

void QCodeEditor::performConnections()
{
    connect(
        document(),
        &QTextDocument::blockCountChanged,
        this,
        &QCodeEditor::updateLineNumberAreaWidth
    );

    connect(
        verticalScrollBar(),
        &QScrollBar::valueChanged,
        [this](int){ m_lineNumberArea->update(); }
    );

    connect(
        this,
        &QPlainTextEdit::cursorPositionChanged,
        this,
        &QCodeEditor::updateExtraSelection
    );
}

void QCodeEditor::setHighlighter(QStyleSyntaxHighlighter* highlighter)
{
    if (m_highlighter) {
        m_highlighter->setDocument(nullptr);
    }

    m_highlighter = highlighter;

    if (m_highlighter) {
        m_highlighter->setSyntaxStyle(m_syntaxStyle);
        m_highlighter->setDocument(document());
        m_highlighter->setParent(this); // To be deleted with the editor
    }
}

void QCodeEditor::setSyntaxStyle(QSyntaxStyle* style)
{
    m_syntaxStyle = style;
    m_lineNumberArea->setSyntaxStyle(m_syntaxStyle);

    if (m_highlighter) {
        m_highlighter->setSyntaxStyle(m_syntaxStyle);
    }

    updateStyle();
}

void QCodeEditor::updateStyle()
{
    if (m_highlighter) {
        m_highlighter->rehighlight();
    }

    if (m_syntaxStyle) {
        auto currentPalette = palette();

        // Setting text format/color
        currentPalette.setColor(
            QPalette::ColorRole::Text,
            m_syntaxStyle->getFormat("Text").foreground().color()
        );

        // Setting common background
        currentPalette.setColor(
            QPalette::Base,
            m_syntaxStyle->getFormat("Text").background().color()
        );

        // Setting selection color
        currentPalette.setColor(
            QPalette::Highlight,
            m_syntaxStyle->getFormat("Selection").background().color()
        );

        setPalette(currentPalette);
    }

    updateExtraSelection();
}

void QCodeEditor::resizeEvent(QResizeEvent* e)
{
    QPlainTextEdit::resizeEvent(e);
    updateLineGeometry();
}

void QCodeEditor::showEvent(QShowEvent* e)
{
    QPlainTextEdit::showEvent(e);
    updateExtraSelection();
}

void QCodeEditor::updateLineGeometry()
{
    QRect cr = contentsRect();
    m_lineNumberArea->setGeometry(
        QRect(cr.left(),
              cr.top(),
              m_lineNumberArea->sizeHint().width(),
              cr.height()
        )
    );
}

void QCodeEditor::updateLineNumberAreaWidth(int)
{
    setViewportMargins(m_lineNumberArea->sizeHint().width(), 0, 0, 0);
}

void QCodeEditor::updateLineNumberArea(const QRect& rect)
{
    m_lineNumberArea->update(
        0,
        rect.y(),
        m_lineNumberArea->sizeHint().width(),
        rect.height()
    );
    updateLineGeometry();

    if (rect.contains(viewport()->rect()))
    {
        updateLineNumberAreaWidth(0);
    }
}

void QCodeEditor::updateExtraSelection()
{
    QList<QTextEdit::ExtraSelection> extra;

    highlightSearch(extra);
    highlightCurrentLine(extra);
    extra.append(m_markers);
    highlightOccurrences(extra);
    highlightParenthesis(extra, false);

    // Applying selections forces text layout, even while restoring a hidden editor.
    if (isVisible()) {
        setExtraSelections(extra);
    }
}

void QCodeEditor::setMarkers(const QList<QTextEdit::ExtraSelection> &markers)
{
    m_markers = markers;
    updateExtraSelection();
}

bool QCodeEditor::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto help = static_cast<QHelpEvent*>(event);
        int pos = cursorForPosition(help->pos()).position();
        for (const auto &m: m_markers) {
            if (pos >= m.cursor.selectionStart() && pos <= m.cursor.selectionEnd()) {
                QToolTip::showText(help->globalPos(), m.format.toolTip(), viewport());
                return true;
            }
        }
        QToolTip::hideText();
    }

    return QPlainTextEdit::viewportEvent(event);
}

void QCodeEditor::highlightParenthesis(
        QList<QTextEdit::ExtraSelection>& extraSelection,
        bool selectBlock)
{
    auto currentSymbol = charUnderCursor();
    auto prevSymbol = charUnderCursor(-1);

    m_highlightedBlock.clear();

    // Brackets in strings do not count, and brackets in comments only match each other so
    // that commented out code can be highlighted with ctrl and run with ctrl+r
    enum class Kind { Code, String, Comment };
    auto string = m_syntaxStyle->getFormat("String");
    auto comment = m_syntaxStyle->getFormat("Comment");
    // Lines can have thousands of brackets, so the formats of a line are only asked for once and not searched one by one
    QTextBlock block;
    QList<QTextLayout::FormatRange> formats;
    auto kindAt = [&](int position) {
        if (!block.isValid() || !block.contains(position)) {
            block = document()->findBlock(position);
            formats = block.layout()->formats();
        }
        position -= block.position();
        auto range = std::upper_bound(formats.constBegin(), formats.constEnd(), position,
                                      [](int pos, const QTextLayout::FormatRange& r) { return pos < r.start; });
        if (range == formats.constBegin() || position >= (--range)->start + range->length) {
            return Kind::Code;
        }
        return range->format == string ? Kind::String :
               range->format == comment ? Kind::Comment : Kind::Code;
    };

    for (auto& pair : parentheses) {
        int direction;

        QChar counterSymbol;
        QChar activeSymbol;
        auto position = textCursor().position();

        if (pair.first == currentSymbol) {
            direction = 1;
            counterSymbol = pair.second[0];
            activeSymbol = currentSymbol;
        } else if (pair.second == prevSymbol) {
            direction = -1;
            counterSymbol = pair.first[0];
            activeSymbol = prevSymbol;
            position--;
        } else {
            continue;
        }

        auto kind = kindAt(position);
        if (kind == Kind::String || (kind == Kind::Comment && !selectBlock)) {
            continue;
        }

        auto counter = 1;

        while (counter != 0 &&
               position + direction >= 0 &&
               position < (document()->characterCount() - 1))
        {
            // Moving position
            position += direction;

            auto character = document()->characterAt(position);
            // Checking symbol under position
            if (character == activeSymbol && kindAt(position) == kind) {
                ++counter;
            } else if (character == counterSymbol && kindAt(position) == kind) {
                --counter;
            }
        }

        auto format = m_syntaxStyle->getFormat("Parentheses");

        QList<QTextEdit::ExtraSelection> selectedParantheses;

        // Found
        if (counter == 0) {
            QTextEdit::ExtraSelection selection{};

            auto directionEnum =
                 direction < 0 ?
                 QTextCursor::MoveOperation::Left
                 :
                 QTextCursor::MoveOperation::Right;

            selection.format = format;
            selection.cursor = textCursor();
            selection.cursor.setPosition(position);

            selection.cursor.movePosition(
                QTextCursor::MoveOperation::Right,
                QTextCursor::MoveMode::KeepAnchor,
                1
            );

            selectedParantheses.append(selection);

            selection.cursor = textCursor();
            selection.cursor.clearSelection();
            selection.cursor.movePosition(
                directionEnum,
                QTextCursor::MoveMode::KeepAnchor,
                1
            );

            selectedParantheses.append(selection);
        } else {
            QTextEdit::ExtraSelection selection{};
            selection.format = m_syntaxStyle->getFormat("ParenthesesMismatch");
            selection.cursor = textCursor();
            selection.cursor.clearSelection();
            selection.cursor.movePosition(direction < 0 ? QTextCursor::Left : QTextCursor::Right,
                                          QTextCursor::KeepAnchor, 1);
            selectedParantheses.append(selection);
        }

        extraSelection.append(selectedParantheses);

        // Block contained in parantheses
        if (selectedParantheses.length() == 2) {
            int first = selectedParantheses.first().cursor.position();
            int second = selectedParantheses.at(1).cursor.position();

            if (first > second) {
                int temp = first;
                first = second - 1;
                second = temp;
            } else {
                first--;
                second++;
            }

            auto tc = textCursor();
            tc.setPosition(first);
            tc.setPosition(second, QTextCursor::MoveMode::KeepAnchor);

            if (selectBlock) {
                QTextEdit::ExtraSelection selection{};
                selection.format = m_syntaxStyle->getFormat("HighlightedBlock");
                selection.cursor = tc;
                extraSelection.append(selection);
                m_highlightedBlock = tc.selectedText().replace("\u2029", "\n");
                if (kind == Kind::Comment) {
                    m_highlightedBlock.replace(QRegularExpression("\n\\s*(" +
                        QRegularExpression::escape(m_commentStr) + ")+"), "\n");
                }
            }
        }

        break;
    }
}

void QCodeEditor::highlightOccurrences(QList<QTextEdit::ExtraSelection> &extraSelection)
{
    auto symbol = symbolUnderCursor();

    // Numbers are not symbols and highlighting them everywhere is just noise
    if (!m_highlightOccurrences || symbol.isEmpty() || symbol.at(0).isDigit() || textCursor().hasSelection()) {
        return;
    }

    // Thousands of extra selections make every cursor movement freeze the editor
    QList<QRegularExpressionMatch> found;
    auto matches = symbolRegex(symbol).globalMatch(toPlainText());
    while (matches.hasNext()) {
        if (found.size() >= 1000) {
            return;
        }
        found.append(matches.next());
    }

    for (const auto& match : std::as_const(found)) {
        QTextEdit::ExtraSelection sel;
        sel.cursor = textCursor();
        sel.cursor.setPosition(match.capturedStart());
        sel.cursor.setPosition(match.capturedEnd(), QTextCursor::KeepAnchor);
        sel.format = m_syntaxStyle->getFormat("Occurrences");
        extraSelection.append(sel);
    }
}

void QCodeEditor::highlightSearch(QList<QTextEdit::ExtraSelection> &extraSelection)
{
    if (m_searchStrNow.isEmpty()) {
        return;
    }

    auto tc = textCursor();
    tc.setPosition(0);
    auto format = m_syntaxStyle->getFormat("SearchResult");
    auto flags = m_searchIsCaseSensitive ? QTextDocument::FindCaseSensitively : QTextDocument::FindFlags();

    auto tc2 = document()->find(m_searchStrNow, tc, flags);
    auto tcLast = tc2;
    auto tcFirst = tc2;

    bool lastAbort = false;
    m_searchMatches = 0;

    while (!tc2.isNull()) {
        QTextEdit::ExtraSelection sel;
        sel.cursor = tc2;
        sel.format = format;
        extraSelection.append(sel);
        m_searchMatches++;

        if (m_searchSelectNext && tc2.position() > textCursor().position()) {
            m_searchSelectNext = false;
            setTextCursor(tc2);
        }

        if (!lastAbort && m_searchSelectPrev &&
                tc2.position() >= textCursor().position()) {

            if (!tcLast.isNull()) {
                if (tcLast.position() == textCursor().position()) {
                    lastAbort = true;
                } else {
                    m_searchSelectPrev = false;
                    setTextCursor(tcLast);
                }
            }
        }

        tcLast = tc2;
        tc2 = document()->find(m_searchStrNow, tc2, flags);
    }

    if (m_searchSelectNext && !tcFirst.isNull()) {
        m_searchSelectNext = false;

        if (!tcFirst.isNull()) {
            setTextCursor(tcFirst);
        }
    }

    if (m_searchSelectPrev) {
        m_searchSelectPrev = false;

        if (!tcLast.isNull()) {
            setTextCursor(tcLast);
        }
    }
}

void QCodeEditor::highlightCurrentLine(QList<QTextEdit::ExtraSelection>& extraSelection)
{
    if (!isReadOnly())
    {
        QTextEdit::ExtraSelection selection{};

        selection.format = m_syntaxStyle->getFormat("CurrentLine");
        selection.format.setForeground(QBrush());
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selection.cursor = textCursor();
        selection.cursor.clearSelection();

        extraSelection.append(selection);
    }
}

void QCodeEditor::paintEvent(QPaintEvent* e)
{
    updateLineNumberArea(e->rect());
    QPlainTextEdit::paintEvent(e);
}

bool QCodeEditor::proceedCompleterBegin(QKeyEvent *e)
{
    if (m_completer &&
        m_completer->popup()->isVisible())
    {
        switch (e->key())
        {
        case Qt::Key_Enter:
        case Qt::Key_Return:
        case Qt::Key_Escape:
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            e->ignore();
            return true; // let the completer do default behavior
        default:
            break;
        }
    }

    // todo: Replace with modifiable QShortcut
    auto isShortcut = ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_Space);

    return !(!m_completer || !isShortcut);

}

void QCodeEditor::proceedCompleterEnd(QKeyEvent *e)
{
    auto ctrlOrShift = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);

    auto tc = textCursor();
    tc.select(QTextCursor::WordUnderCursor);
    auto word = tc.selectedText();

    if (!m_completer ||
            (ctrlOrShift && e->text().isEmpty()) ||
            e->key() == Qt::Key_Delete)
    {
        return;
    }

    // The completions are LispBM symbols, but @VESC_C_END that ends the block is typed there
    if (isCLine(textCursor().block()) && !getCompletionWordNow(0, 0).startsWith('@')) {
        m_completer->popup()->hide();
        return;
    }

    bool isComment = false;
    for (auto f: textCursor().block().layout()->formats()) {
        int pos = textCursor().positionInBlock();
        if (pos >= f.start && pos <= (f.start + f.length)) {
            if (f.format == m_syntaxStyle->getFormat("Comment") ||
                    f.format == m_syntaxStyle->getFormat("String")) {
                isComment = true;
            }
        }
    }

    auto isShortcut = ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_Space);
    auto isDot = charUnderCursor(-1) == ".";
    auto isMinus = charUnderCursor(-1) == "-";
    auto isSpace = charUnderCursor(-1) == " " || charUnderCursor(-1) == "\t";

    if (isSpace || (word.isEmpty() && !isDot && !(!m_separateMinus && isMinus))) {
        m_completer->popup()->hide();
        return;
    }

    QString completionPrefix = getCompletionWordNow(0, 0);

    QString eow;
    if (m_separateMinus) {
        eow = R"(~!@#$%^&*()-+{}|:"<>?,/;'[]\=)";
    } else {
        eow = R"(~!@#$%^&*()+{}|:"<>?,/;'[]\=)";
    }

    if (!isShortcut &&
            (isComment ||
             e->text().isEmpty() ||
             completionPrefix.length() < 2 ||
             eow.contains(e->text().right(1))))
    {
        m_completer->popup()->hide();
        return;
    }

    if (completionPrefix != m_completer->completionPrefix())
    {
        m_completer->setCompletionPrefix(completionPrefix);
        m_completer->popup()->setCurrentIndex(m_completer->completionModel()->index(0, 0));
    }

    auto cursRect = cursorRect();
    cursRect.setWidth(
        m_completer->popup()->sizeHintForColumn(0) +
        m_completer->popup()->verticalScrollBar()->sizeHint().width()
    );

    m_completer->complete(cursRect);
}

void QCodeEditor::keyPressEvent(QKeyEvent* e) {
    const int defaultIndent = 4;

    if (e->key() == Qt::Key_Control && m_highlightBlocks) {
        QList<QTextEdit::ExtraSelection> extra;
        highlightParenthesis(extra, true);

        if (extra.length() > 1) {
            setExtraSelections(extra);
        }
    }

    if (e->key() == Qt::Key_R && e->modifiers() & Qt::ControlModifier) {
        if (!m_highlightedBlock.isEmpty()) {
            emit runBlockTriggered(m_highlightedBlock);
        }
    }

    auto completerSkip = proceedCompleterBegin(e);

    if (!completerSkip) {
        auto tcStart = textCursor();
        auto tcEnd = textCursor();
        tcStart.setPosition(textCursor().selectionStart());
        tcEnd.setPosition(textCursor().selectionEnd());

        int lineStart = tcStart.blockNumber();
        int lineEnd = tcEnd.blockNumber();

        QString keyText = QKeySequence(e->key()).toString();

        // Toggle block comment
        if (e->text() == "\u001F" ||
                ((e->modifiers() & Qt::ControlModifier) && keyText == "#") ||
                ((e->modifiers() & Qt::ControlModifier) && keyText == "/")) {
            auto editBlock = textCursor();
            editBlock.beginEditBlock();
            for (int i = lineStart;i <= lineEnd;i++) {
                auto tc = textCursor();

                tc.setPosition(0);
                tc.movePosition(QTextCursor::Down, QTextCursor::MoveAnchor, i);
                tc.select(QTextCursor::LineUnderCursor);
                auto line = tc.selectedText();
                auto commentStr = isCLine(tc.block()) ? QString("//") : m_commentStr;

                int commentPos = -1;
                int charPos = -1;

                for (int i = 0;i < line.length();i++) {
                    if (line.at(i) != " " && line.at(i) != "\t") {
                        charPos = i;
                        break;
                    }
                }

                commentPos = line.indexOf(commentStr);
                if (commentPos > charPos) {
                    commentPos = -1;
                }

                if (commentPos >= 0) {
                    if (line.length() <= (commentPos + commentStr.length()) ||
                            line.at(commentPos + commentStr.length()) == " " ||
                            line.at(commentPos + commentStr.length()) == "\t") {
                        commentPos = -1;
                        charPos = -1;
                    }
                }

                if (commentPos >= 0) {
                    line.replace(commentPos, commentStr.length(), "");
                } else if (charPos >= 0) {
                    line.insert(charPos, commentStr);
                }

                tc.insertText(line);
            }
            editBlock.endEditBlock();

            return;
        }

        // Duplicate line
        if (e->key() == Qt::Key_D &&
            (e->modifiers() & Qt::ControlModifier) &&
            (e->modifiers() & Qt::ShiftModifier)) {
            auto tc = textCursor();
            auto linepos = tc.positionInBlock();
            tc.movePosition(QTextCursor::StartOfBlock, QTextCursor::MoveAnchor);
            tc.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
            auto line = tc.selectedText();
            tc.movePosition(QTextCursor::StartOfBlock, QTextCursor::MoveAnchor);
            tc.insertText(line);
            tc.movePosition(QTextCursor::PreviousBlock, QTextCursor::MoveAnchor);
            tc.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, linepos);
            setTextCursor(tc);
            return;
        }

        bool doSave = false;

        if (e->modifiers() == Qt::ControlModifier) {
            if (e->key() == Qt::Key_S) {
                doSave = true;
            } else if (e->key() == Qt::Key_E) {
                emit runEmbeddedTriggered();
                updateExtraSelection();
                return;
            } else if (e->key() == Qt::Key_W) {
                emit runWindowTriggered();
                updateExtraSelection();
                return;
            } else if (e->key() == Qt::Key_Q) {
                emit stopTriggered();
                updateExtraSelection();
                return;
            } else if (e->key() == Qt::Key_D) {
                emit clearConsoleTriggered();
                updateExtraSelection();
                return;
            } else if (e->key() == Qt::Key_F) {
                emit searchTriggered();
                updateExtraSelection();
                return;
            }
        }

        if (e->key() == Qt::Key_F1 && e->modifiers() == Qt::NoModifier) {
            emit showDocTriggered();
            return;
        }

        if (e->key() == Qt::Key_F2 && e->modifiers() == Qt::NoModifier) {
            emit gotoDefinitionTriggered();
            return;
        }

        if (e->key() == Qt::Key_F2 && e->modifiers() == Qt::ShiftModifier) {
            emit renameTriggered();
            return;
        }

        if (e->key() == Qt::Key_Left && e->modifiers() == Qt::AltModifier) {
            emit navigateBackTriggered();
            return;
        }

        if (e->key() == Qt::Key_Right && e->modifiers() == Qt::AltModifier) {
            emit navigateForwardTriggered();
            return;
        }

        if (e->key() == Qt::Key_Plus && e->modifiers() == Qt::ControlModifier) {
            auto f = font();
            if (f.pointSize() < 50) {
                f.setPointSize(f.pointSize() + 1);
                setFont(f);
            }
            return;
        }

        if (e->key() == Qt::Key_Minus && e->modifiers() == Qt::ControlModifier) {
            auto f = font();
            if (f.pointSize() > 4) {
                f.setPointSize(f.pointSize() - 1);
                setFont(f);
            }
            return;
        }

        // Have Qt Edior like behaviour, if {|} and enter is pressed indent the two
        // parenthesis
        bool indentNext = false;
        auto charBefore = charUnderCursor(-1);
        auto charAfter = charUnderCursor();
        if (m_autoIndentation && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
                m_indentStartStr.contains(charBefore) && m_indentEndStr.contains(charAfter)) {
            insertPlainText("\n\n");
            moveCursor(QTextCursor::MoveOperation::Left);
            indentNext = true;

            auto tcStart = textCursor();
            auto tcEnd = textCursor();
            tcStart.setPosition(textCursor().selectionStart());
            tcEnd.setPosition(textCursor().selectionEnd());
            lineStart = tcStart.blockNumber();
            lineEnd = tcEnd.blockNumber() + 1;
        }

        // Auto-indent selected line or block
        if (doSave || indentNext || (e->key() == Qt::Key_I && e->modifiers() == Qt::ControlModifier)) {
            autoIndentLines(lineStart, lineEnd, doSave);

            if (doSave) {
                emit saveTriggered();
                updateExtraSelection();
            }

            return;
        }

        if (m_replaceTab && e->key() == Qt::Key_Tab &&
                e->modifiers() == Qt::NoModifier) {

            // Make indentation multiple of defaultIndent
            auto tc = textCursor();
            int col = tc.columnNumber();
            int cursorPos = tc.position();
            tc.select(QTextCursor::LineUnderCursor);
            QString line = tc.selectedText();
            int removePos = 0;
            while (line.startsWith(" ") || line.startsWith("\t")) {
                line.remove(0, 1);
                removePos++;
            }

            if (removePos >= col) {
                int indPos = 0;
                for (int i = 0; i < (col / defaultIndent);i++) {
                    line.prepend(m_tabReplace);
                    indPos += defaultIndent;
                }
                line.prepend(m_tabReplace);
                indPos += defaultIndent;
                tc.insertText(line);
                tc.setPosition(cursorPos + indPos - col);
                setTextCursor(tc);
                return;
            }

            insertPlainText(m_tabReplace);
            return;
        }

        // Auto indentation
        qsizetype indentationLevel = getIndentationSpaces();

#if QT_VERSION >= 0x050A00
        int tabCounts =
                indentationLevel * fontMetrics().averageCharWidth() / tabStopDistance();
#else
        int tabCounts =
                indentationLevel * fontMetrics().averageCharWidth() / tabStopWidth();
#endif

        // Shortcut for moving line to left
        if (m_replaceTab && e->key() == Qt::Key_Backtab) {
            indentationLevel = std::min(indentationLevel, m_tabReplace.size());

            auto cursor = textCursor();

            cursor.movePosition(QTextCursor::MoveOperation::StartOfLine);
            cursor.movePosition(QTextCursor::MoveOperation::Right,
                                QTextCursor::MoveMode::KeepAnchor, indentationLevel);

            cursor.removeSelectedText();
            return;
        }

        QPlainTextEdit::keyPressEvent(e);

        if (m_autoIndentation && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
            if (m_replaceTab)
                insertPlainText(QString(indentationLevel, ' '));
            else
                insertPlainText(QString(tabCounts, '\t'));
        }

        if (m_autoParentheses)
        {
            for (auto&& el : parentheses)
            {
                // Inserting closed brace
                if (el.first == e->text() && isBracketUnbalanced(el.first[0], el.second[0]))
                {
                    insertPlainText(el.second);
                    moveCursor(QTextCursor::MoveOperation::Left);
                    break;
                }
            }
        }
    }

    proceedCompleterEnd(e);
}

void QCodeEditor::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Control && m_highlightBlocks) {
        updateExtraSelection();
    }
}

// Indents the lines, or only removes the whitespace at the end of all lines
void QCodeEditor::autoIndentLines(int firstLine, int lastLine, bool onlyTrailing)
{
    auto tc = textCursor();
    tc.beginEditBlock();
    int depth = 0;
    bool inString = false;

    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        auto line = block.text();
        bool startsInString = inString;
        int depthStart = depth;

        for (int i: codeBrackets(line, inString)) {
            if (m_indentStartStr.contains(line.at(i))) {
                depth++;
            } else if (m_indentEndStr.contains(line.at(i))) {
                depth--;
            }
        }

        // A closing ] that does not change the depth, as in ]) after a byte array, still leads
        int leadingClose = 0;
        for (auto c: line) {
            if (m_indentEndStr.contains(c)) {
                leadingClose++;
            } else if (!c.isSpace() && c != ']') {
                break;
            }
        }

        bool inRange = block.blockNumber() >= firstLine && block.blockNumber() <= lastLine;
        auto newLine = line;

        // Trailing whitespace inside a multi-line string is part of the string
        if (!inString && (onlyTrailing || inRange)) {
            while (!newLine.isEmpty() && newLine.back().isSpace()) {
                newLine.chop(1);
            }
        }

        // Empty lines are only indented where the cursor is, so that typing can continue there
        if (!onlyTrailing && inRange && !startsInString && !m_indentStartStr.isEmpty() &&
                (!newLine.trimmed().isEmpty() || block == textCursor().block())) {
            int ws = 0;
            while (ws < newLine.size() && newLine.at(ws).isSpace()) {
                ws++;
            }
            newLine = m_tabReplace.repeated(qMax(0, depthStart - leadingClose)) + newLine.mid(ws);
        }

        if (newLine != line) {
            tc.setPosition(block.position());
            tc.setPosition(block.position() + line.size(), QTextCursor::KeepAnchor);
            tc.insertText(newLine);
        }
    }

    tc.endEditBlock();
}

// If the code is indented as autoIndentLines does it, with one level for each open bracket. Many indent by one level for
// each line that opens brackets instead. Code where both are the same counts as if it is.
bool QCodeEditor::isAutoIndented() const
{
    int depth = 0;
    bool inString = false;
    QVector<int> levels; // For each open bracket, how many lines above it opened some
    int same = 0;
    int other = 0;

    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        const auto line = block.text();
        const bool startsInString = inString;
        const int level = levels.isEmpty() ? 0 : levels.last();
        int indent = 0;
        for (auto c: line) {
            if (c == '\t') {
                indent += m_tabReplace.size();
            } else if (c == ' ') {
                indent++;
            } else {
                break;
            }
        }

        // Lines that start with a closing bracket are left out, as people place those in more ways
        const auto text = line.trimmed();
        if (!startsInString && !text.isEmpty() && !m_indentEndStr.contains(text.front()) && depth > 0) {
            if (indent != depth * m_tabReplace.size()) {
                other++;
            } else if (depth != level) {
                same++;
            }
        }

        const auto brackets = codeBrackets(line, inString);
        for (int i: brackets) {
            if (m_indentStartStr.contains(line.at(i))) {
                depth++;
                levels.append(level + 1);
            } else if (m_indentEndStr.contains(line.at(i))) {
                depth--;
                if (!levels.isEmpty()) {
                    levels.removeLast();
                }
            }
        }
        depth = qMax(0, depth);
    }

    return same >= other;
}

void QCodeEditor::setAutoIndentation(bool enabled)
{
    m_autoIndentation = enabled;
}

bool QCodeEditor::autoIndentation() const
{
    return m_autoIndentation;
}

void QCodeEditor::setAutoParentheses(bool enabled)
{
    m_autoParentheses = enabled;
}

bool QCodeEditor::autoParentheses() const
{
    return m_autoParentheses;
}

void QCodeEditor::setTabReplace(bool enabled)
{
    m_replaceTab = enabled;
}

bool QCodeEditor::tabReplace() const
{
    return m_replaceTab;
}

void QCodeEditor::setTabReplaceSize(int val)
{
    m_tabReplace.clear();

    m_tabReplace.fill(' ', val);
}

int QCodeEditor::tabReplaceSize() const
{
    return m_tabReplace.size();
}

void QCodeEditor::setCompleter(QCompleter *completer)
{
    if (m_completer)
    {
        disconnect(m_completer, nullptr, this, nullptr);
    }

    m_completer = completer;

    if (!m_completer)
    {
        return;
    }

    m_completer->setWidget(this);
    m_completer->setParent(this); // To be deleted with the editor
    m_completer->setCompletionMode(QCompleter::CompletionMode::PopupCompletion);

    connect(
        m_completer,
        QOverload<const QString&>::of(&QCompleter::activated),
        this,
        &QCodeEditor::insertCompletion
    );
}

void QCodeEditor::focusInEvent(QFocusEvent *e)
{
    if (m_completer)
    {
        m_completer->setWidget(this);
    }

    QPlainTextEdit::focusInEvent(e);
}

void QCodeEditor::insertCompletion(QString s)
{
    if (m_completer->widget() != this) {
        return;
    }

    int posStart = 0;
    int posEnd = 0;
    getCompletionWordNow(&posStart, &posEnd);
    auto tc = textCursor();
    tc.select(QTextCursor::LineUnderCursor);
    auto line = tc.selectedText();

    QString lineNew = line.mid(0, posStart + 1) + s + line.mid(posEnd + 1);
    tc.insertText(lineNew);
    tc.movePosition(QTextCursor::StartOfLine, QTextCursor::MoveAnchor);
    tc.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, posStart + s.size() + 1);
    setTextCursor(tc);
}

QCompleter *QCodeEditor::completer() const
{
    return m_completer;
}

QStyleSyntaxHighlighter *QCodeEditor::highlighter() const
{
    return m_highlighter;
}

QSyntaxStyle *QCodeEditor::syntaxStyle() const
{
    return m_syntaxStyle;
}

void QCodeEditor::searchForString(QString str)
{
    m_searchStrNow = str;
    m_searchSelectNext = false;
    m_searchSelectPrev = false;
    updateExtraSelection();
}

void QCodeEditor::searchNextResult()
{
    m_searchSelectNext = true;
    updateExtraSelection();
}

void QCodeEditor::searchPreviousResult()
{
    m_searchSelectPrev = true;
    updateExtraSelection();
}

void QCodeEditor::searchSetCaseSensitive(bool isCaseSensitive)
{
    m_searchIsCaseSensitive = isCaseSensitive;
    updateExtraSelection();
}

QChar QCodeEditor::charUnderCursor(int offset) const
{
    auto block = textCursor().blockNumber();
    auto index = textCursor().positionInBlock();
    auto text = document()->findBlockByNumber(block).text();

    index += offset;

    if (index < 0 || index >= text.size())
    {
        return {};
    }

    return text[index];
}

QString QCodeEditor::wordUnderCursor() const
{
    auto tc = textCursor();
    tc.select(QTextCursor::WordUnderCursor);
    return tc.selectedText();
}

void QCodeEditor::insertFromMimeData(const QMimeData* source)
{
    insertPlainText(source->text());
}

int QCodeEditor::getIndentationSpaces()
{
    auto blockText = textCursor().block().text();

    int indentationLevel = 0;

    for (auto i = 0;
         i < blockText.size() && QString("\t ").contains(blockText[i]);
         ++i)
    {
        if (blockText[i] == ' ')
        {
            indentationLevel++;
        }
        else
        {
#if QT_VERSION >= 0x050A00
            indentationLevel += tabStopDistance() / fontMetrics().averageCharWidth();
#else
            indentationLevel += tabStopWidth() / fontMetrics().averageCharWidth();
#endif
        }
    }

    return indentationLevel;
}

QString QCodeEditor::getCompletionWordNow(int *linePosStart, int *linePosEnd)
{
    QString lineStartChars = " \t[{\"!'";
    QString lineEndChars = " \t)]}\"!";
    auto posStart = textCursor().positionInBlock() - 1;
    auto posEnd = posStart;
    auto line = textCursor().block().text();
    int rightPCnt = 0;
    while (posStart >= 0 && !lineStartChars.contains(line.at(posStart))) {
        if (line.at(posStart) == '(') {
            if (rightPCnt == 0) {
                break;
            } else {
                rightPCnt--;
            }
        }
        if (line.at(posStart) == ')') {
            rightPCnt++;
        }
        posStart--;
    }
    while ((posEnd + 1) < line.size() && !lineEndChars.contains(line.at(posEnd + 1))) {
        posEnd++;
    }

    QString res = "";
    if (posStart >= -1 && posEnd < line.size()) {
        res = line.mid(posStart + 1, posEnd - posStart);
    }

    if (linePosStart) {
        *linePosStart = posStart;
    }

    if (linePosEnd) {
        *linePosEnd = posEnd;
    }

    return res;
}

int QCodeEditor::searchMatches() const
{
    return m_searchMatches;
}

bool QCodeEditor::highlightBlocks() const
{
    return m_highlightBlocks;
}

void QCodeEditor::setHighlightBlocks(bool newHighlightBlocks)
{
    m_highlightBlocks = newHighlightBlocks;
}

bool QCodeEditor::getSeparateMinus() const
{
    return m_separateMinus;
}

void QCodeEditor::setSeparateMinus(bool separateMinus)
{
    m_separateMinus = separateMinus;
}

void QCodeEditor::setIndentStrs(const QString &start, const QString &end)
{
    m_indentStartStr = start;
    m_indentEndStr = end;
}

bool QCodeEditor::isCLine(const QTextBlock &block) const
{
    return qobject_cast<LispHighlighter*>(m_highlighter) && LispHighlighter::isCLine(block);
}

QString QCodeEditor::getCommentStr() const
{
    return m_commentStr;
}

void QCodeEditor::setCommentStr(const QString &commentStr)
{
    m_commentStr = commentStr;
}

void QCodeEditor::setHighlightOccurrences(bool enabled)
{
    m_highlightOccurrences = enabled;
}

static const QString symbolDelimiters = "()[]{}\"'`,;";

QString QCodeEditor::symbolUnderCursor() const
{
    return symbolCursor(textCursor()).selectedText();
}

QTextCursor QCodeEditor::symbolCursor(QTextCursor tc) const
{
    auto line = tc.block().text();
    int start = tc.positionInBlock();
    int end = start;
    auto isSymbolChar = [](QChar c) { return !c.isSpace() && !symbolDelimiters.contains(c); };
    while (start > 0 && isSymbolChar(line.at(start - 1))) {
        start--;
    }
    while (end < line.size() && isSymbolChar(line.at(end))) {
        end++;
    }
    tc.setPosition(tc.block().position() + start);
    tc.setPosition(tc.block().position() + end, QTextCursor::KeepAnchor);
    return tc;
}

QRegularExpression QCodeEditor::symbolRegex(const QString &symbol)
{
    auto symbolChar = "[^\\s" + QRegularExpression::escape(symbolDelimiters) + "]";
    return QRegularExpression("(?<!" + symbolChar + ")" + QRegularExpression::escape(symbol) + "(?!" + symbolChar + ")");
}

void QCodeEditor::mouseReleaseEvent(QMouseEvent *e)
{
    QPlainTextEdit::mouseReleaseEvent(e);

    if (e->button() == Qt::LeftButton && e->modifiers() == Qt::ControlModifier && !textCursor().hasSelection()) {
        emit gotoDefinitionTriggered();
    } else if (e->button() == Qt::BackButton) {
        emit navigateBackTriggered();
    } else if (e->button() == Qt::ForwardButton) {
        emit navigateForwardTriggered();
    }
}

// The default word selection stops at -, which is part of names in Lisp
void QCodeEditor::mouseDoubleClickEvent(QMouseEvent *e)
{
    QPlainTextEdit::mouseDoubleClickEvent(e);

    if (e->button() == Qt::LeftButton && m_commentStr == ";") {
        auto tc = symbolCursor(cursorForPosition(e->position().toPoint()));
        if (tc.hasSelection()) {
            setTextCursor(tc);
        }
    }
}

// Brackets in strings, comments and character literals such as \#( are left out
QList<int> QCodeEditor::codeBrackets(const QString &line, bool &inString) const
{
    QList<int> res;

    for (int i = 0;i < line.size();i++) {
        auto c = line.at(i);
        if (inString) {
            if (c == '\\') {
                i++;
            } else if (c == '"') {
                inString = false;
            }
        } else if (!m_commentStr.isEmpty() && QStringView(line).mid(i).startsWith(m_commentStr)) {
            break;
        } else if (c == '"') {
            inString = true;
        } else if (c == '\\' && i + 1 < line.size() && line.at(i + 1) == '#') {
            i += 2;
        } else if (QStringLiteral("()[]{}").contains(c)) {
            res.append(i);
        }
    }

    return res;
}

// A top-level form starts at a line that does not start with whitespace or a closing bracket
static bool isFormStart(const QTextBlock &block)
{
    auto text = block.text();
    return !text.isEmpty() && !text.at(0).isSpace() && !QStringLiteral(")]}").contains(text.at(0));
}

// The limit keeps this fast in large files, and an invalid block is returned when the start is further up
QTextBlock QCodeEditor::topLevelFormStart(int maxLines) const
{
    auto first = textCursor().block();
    for (int lines = 0; !isFormStart(first) && first.previous().isValid(); lines++) {
        if (lines == maxLines) {
            return QTextBlock();
        }
        first = first.previous();
    }
    return first;
}

bool QCodeEditor::isBracketUnbalanced(QChar open, QChar close)
{
    // Only the top-level form at the cursor is counted, so that typing stays fast in large files
    const int maxLines = 1000;
    int lines = 0;
    auto first = topLevelFormStart(maxLines);
    auto last = textCursor().block();
    while (last.next().isValid() && !isFormStart(last.next()) && lines++ < maxLines) {
        last = last.next();
    }

    // Without the whole form the balance is unknown, so the bracket is closed as usual
    if (!first.isValid() || lines > maxLines) {
        return true;
    }

    bool inString = false;
    int balance = 0;
    for (auto block = first; block.isValid() && block.blockNumber() <= last.blockNumber(); block = block.next()) {
        auto text = block.text();
        for (int i: codeBrackets(text, inString)) {
            balance += (text.at(i) == open) - (text.at(i) == close);
        }
    }

    return balance > 0;
}
