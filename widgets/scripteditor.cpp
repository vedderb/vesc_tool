/*
    Copyright 2021 - 2022 Benjamin Vedder	benjamin@vedder.se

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

#include "scripteditor.h"
#include "ui_scripteditor.h"

#include <QmlHighlighter>
#include <LispHighlighter>
#include <QVescCompleter>
#include <QLispCompleter>
#include <QMessageBox>
#include <QFileDialog>
#include <QSettings>
#include <QSyntaxStyle>
#include <QHBoxLayout>
#include <QToolButton>
#include <QToolTip>
#include <QAbstractItemView>
#include <QInputDialog>
#include <QRegularExpression>
#include "utility.h"
#include "codeloader.h"
#include "lispbytecode.h"

// var is kept apart as it defines a local
static const QString lispDefinitionForms = "define|def|defun|defunret|defmacro|defstruct";

// Without a symbol every definition matches
static QRegularExpression lispDefinitionRegex(QString symbol = QString(), QString forms = lispDefinitionForms + "|var")
{
    QString name = symbol.isEmpty() ? "[^\\s()\\[\\]{}\"'`,;]+" : QRegularExpression::escape(symbol);
    return QRegularExpression("(?m)^[^;\\n]*\\((?:" + forms + ")\\s+(" + name + ")(?=[\\s()]|$)");
}

// The documentation of a definition is its first line and the comment lines right above it
static void appendLispDefinitions(QList<LispDoc> &defs, const QString &code, const QString &fileName,
                                  const QRegularExpression &rx, int firstLine = 0)
{
    auto lines = code.split('\n');
    int line = 0;
    int lastPos = 0;
    auto matches = rx.globalMatch(code);

    while (matches.hasNext()) {
        auto match = matches.next();
        line += QStringView(code).mid(lastPos, match.capturedStart() - lastPos).count('\n');
        lastPos = match.capturedStart();

        static const QRegularExpression commentStart("^;+ ?");
        QStringList comment;
        for (int i = line - 1; i >= 0 && lines.at(i).trimmed().startsWith(';'); i--) {
            comment.prepend(lines.at(i).trimmed().remove(commentStart));
        }

        defs.append({match.captured(1), QString("### %1\n\n%2\n\n```clj\n%3\n```\n\n*%4, line %5*").
                     arg(match.captured(1), comment.join('\n'), lines.at(line).trimmed(),
                         QFileInfo(fileName).fileName(), QString::number(firstLine + line + 1)), QString()});
    }
}

ScriptEditor::ScriptEditor(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::ScriptEditor)
{
    ui->setupUi(this);
    mIsModeLisp = false;

    ui->searchHideButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
    ui->fileChangedReloadButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->fileChangeIgnoreButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
    ui->fileChangedWidget->setStyleSheet("background-color:rgba(200, 52, 52, 100);");
    ui->searchWidget->setVisible(false);
    ui->fileChangedWidget->setVisible(false);
    ui->codeEdit->setTabReplaceSize(4);

    // The code is drawn on the well colour of the page in the app colours, with a faint current line
    QSyntaxStyle *style = Utility::isDarkMode() ? QSyntaxStyle::darkStyle() : QSyntaxStyle::defaultStyle();
    QColor well = Utility::getAppQColor("wellBackground");
    QColor title = Utility::getAppQColor("titleText");
    auto onWell = [&well](QColor c, double f) {
        return QColor::fromRgbF(well.redF() * (1.0 - f) + c.redF() * f, well.greenF() * (1.0 - f) + c.greenF() * f,
                                well.blueF() * (1.0 - f) + c.blueF() * f);
    };
    QColor currentLine = onWell(title, 0.045);
    QString scheme = "<style-scheme>";
    auto addStyle = [&scheme](QString names, QString attributes) {
        for (auto n: names.split(" ")) {
            scheme += QString("<style name=\"%1\" %2/>").arg(n, attributes);
        }
    };
    addStyle("Text", QString("foreground=\"%1\" background=\"%2\"").
             arg(Utility::getAppHexColor("lightText"), well.name()));
    addStyle("CurrentLine", QString("background=\"%1\"").arg(currentLine.name()));
    addStyle("Keyword Preprocessor", QString("foreground=\"%1\"").arg(Utility::getAppHexColor("infoText")));
    addStyle("Function Type", QString("foreground=\"%1\"").arg(Utility::getAppHexColor("warningText")));
    addStyle("Number", QString("foreground=\"%1\"").arg(Utility::getAppHexColor("positiveText")));
    addStyle("String", QString("foreground=\"%1\"").arg(Utility::getAppHexColor("accentText")));
    addStyle("Comment", QString("foreground=\"%1\" italic=\"true\"").arg(Utility::getAppHexColor("mutedText")));
    addStyle("LineNumber", QString("foreground=\"%1\"").arg(Utility::getAppHexColor("mutedText")));
    addStyle("Parentheses", QString("foreground=\"%1\" background=\"%2\"").
             arg(title.name(), onWell(Utility::getAppQColor("accent"), 0.5).name()));
    addStyle("Occurrences", QString("background=\"%1\"").arg(onWell(Utility::getAppQColor("accent"), 0.25).name()));
    addStyle("ParenthesesMismatch", QString("foreground=\"%1\" background=\"%2\"").
             arg(Utility::getAppHexColor("white"), Utility::getAppHexColor("danger")));
    addStyle("CurrentLineNumber", QString("foreground=\"%1\"").arg(Utility::getAppHexColor("lightText")));
    style->load(scheme + "</style-scheme>");
    ui->codeEdit->setSyntaxStyle(style);

    connect(ui->codeEdit, &QCodeEditor::saveTriggered, [this]() {
        save();
    });

    connect(ui->codeEdit, &QCodeEditor::searchTriggered, [this]() {
        ui->searchWidget->setVisible(true);
        auto selected = ui->codeEdit->textCursor().selectedText();
        if (!selected.isEmpty()) {
            ui->searchEdit->setText(selected);
        }
        ui->codeEdit->searchForString(ui->searchEdit->text());
        ui->searchEdit->setFocus();
        ui->searchEdit->selectAll();
    });

    connect(ui->codeEdit, &QCodeEditor::gotoDefinitionTriggered, [this]() {
        auto symbol = ui->codeEdit->symbolUnderCursor();
        if (!mIsModeLisp || symbol.isEmpty()) {
            return;
        }

        int from = ui->codeEdit->textCursor().position();

        // A var is local, so the closest one above the cursor in the same top-level form is the one in scope
        int scopeStart = 0;
        auto locals = lispDefinitionRegex(symbol, "var").globalMatch(localScopeCode(&scopeStart));
        QRegularExpressionMatch local;
        while (locals.hasNext()) {
            local = locals.next();
        }

        if (local.hasMatch()) {
            emit navigatedFrom(from);
            jumpTo(scopeStart + local.capturedStart(1), scopeStart + local.capturedEnd(1));
            return;
        }

        if (gotoDefinition(symbol)) {
            emit navigatedFrom(from);
            return;
        }

        auto definition = lispDefinitionRegex(symbol);
        for (const auto &fileName: importedLispFiles()) {
            QFile file(fileName);
            if (file.open(QIODevice::ReadOnly) && definition.match(QString::fromUtf8(file.readAll())).hasMatch()) {
                emit navigatedFrom(from);
                emit gotoDefinitionInFile(file.fileName(), symbol);
                return;
            }
        }

        QToolTip::showText(ui->codeEdit->viewport()->mapToGlobal(ui->codeEdit->cursorRect().bottomLeft()),
                           tr("No definition of %1 found").arg(symbol), ui->codeEdit);
    });

    // Rescanning after a pause in typing keeps the completion of definitions current without slowing down typing
    mDefinitionTimer.setSingleShot(true);
    mDefinitionTimer.setInterval(500);
    connect(ui->codeEdit, &QCodeEditor::textChanged, &mDefinitionTimer, qOverload<>(&QTimer::start));
    // QSettings does not notify about changes, so the setting from the preferences is polled
    connect(&mCompileLispTimer, &QTimer::timeout, [this]() {
        if (QSettings().value("compileLisp", true).toBool() != mCompileLisp) {
            updateBytecodeMarkers();
        }
    });

    connect(&mDefinitionTimer, &QTimer::timeout, [this]() {
        auto completer = qobject_cast<QLispCompleter*>(ui->codeEdit->completer());
        if (!mIsModeLisp || !completer) {
            return;
        }

        // Replacing the items while the list is shown would change the selection under the user
        if (completer->popup()->isVisible()) {
            mDefinitionTimer.start();
            return;
        }

        auto forms = lispDefinitionRegex(QString(), lispDefinitionForms);
        mFileDefinitions.clear();
        appendLispDefinitions(mFileDefinitions, ui->codeEdit->toPlainText(), fileNow(), forms);
        for (const auto &fileName: importedLispFiles()) {
            QFile file(fileName);
            if (file.open(QIODevice::ReadOnly)) {
                appendLispDefinitions(mFileDefinitions, QString::fromUtf8(file.readAll()), fileName, forms);
            }
        }
        completer->setDefinitions(mLocalDefinitions + mFileDefinitions);
        updateBytecodeMarkers();
    });

    // A var is local, so only the ones above the cursor in the same top-level form are offered. They are
    // updated right away, as moving to another function changes them.
    connect(ui->codeEdit, &QCodeEditor::cursorPositionChanged, [this]() {
        auto completer = qobject_cast<QLispCompleter*>(ui->codeEdit->completer());
        if (!mIsModeLisp || !completer) {
            return;
        }

        // The cursor line is left out, so that a var that is being typed does not complete itself
        int start = 0;
        auto code = localScopeCode(&start);
        QList<LispDoc> defs;
        appendLispDefinitions(defs, code.left(code.lastIndexOf('\n') + 1), fileNow(), lispDefinitionRegex(QString(), "var"),
                              ui->codeEdit->document()->findBlock(start).blockNumber());

        auto same = [](const LispDoc &a, const LispDoc &b) { return a.name == b.name && a.doc == b.doc; };
        if (!std::equal(defs.begin(), defs.end(), mLocalDefinitions.begin(), mLocalDefinitions.end(), same)) {
            mLocalDefinitions = defs;
            completer->setDefinitions(mLocalDefinitions + mFileDefinitions);
        }
    });

    connect(ui->codeEdit, &QCodeEditor::renameTriggered, [this]() {
        auto symbol = ui->codeEdit->symbolUnderCursor();
        if (!mIsModeLisp || symbol.isEmpty()) {
            return;
        }

        bool ok = false;
        auto name = QInputDialog::getText(this, tr("Rename Symbol"), tr("Rename %1 in this file to").arg(symbol),
                                          QLineEdit::Normal, symbol, &ok);
        if (!ok || name.isEmpty() || name == symbol) {
            return;
        }

        // Replacing from the end keeps the positions of the earlier matches valid
        QList<int> starts;
        auto matches = QCodeEditor::symbolRegex(symbol).globalMatch(ui->codeEdit->toPlainText());
        while (matches.hasNext()) {
            starts.prepend(matches.next().capturedStart());
        }

        auto tc = ui->codeEdit->textCursor();
        tc.beginEditBlock();
        for (int start: starts) {
            tc.setPosition(start);
            tc.setPosition(start + symbol.size(), QTextCursor::KeepAnchor);
            tc.insertText(name);
        }
        tc.endEditBlock();
    });

    connect(&mFsWatcher, &QFileSystemWatcher::fileChanged, [this](const QString &path) {
        (void)path;

        if (hasUnsavedContent()) {
            ui->fileChangedWidget->setVisible(true);
            ui->codeEdit->setEnabled(false);
        }

        if (!mFsWatcher.files().contains(path)) {
            mFsWatcher.addPath(path);
        }
    });
}

ScriptEditor::~ScriptEditor()
{
    delete ui;
}

QWidget *ScriptEditor::fileButtons(QTabWidget *tabs, QWidget *first)
{
    // The file buttons act on the editor in the open tab
    QWidget *w = new QWidget;
    QHBoxLayout *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 8, 0);
    l->setSpacing(2);
    l->addWidget(first);

    auto addButton = [tabs, l](QString icon, QString toolTip, void (ScriptEditor::*slot)()) {
        QToolButton *b = new QToolButton;
        b->setIcon(Utility::getIcon(icon));
        b->setToolTip(toolTip);
        l->addWidget(b);
        connect(b, &QToolButton::clicked, [tabs, slot]() {
            ScriptEditor *editor = qobject_cast<ScriptEditor*>(tabs->currentWidget());
            if (editor) {
                (editor->*slot)();
            }
        });
    };

    addButton("icons/Open Folder-96.png", tr("Open file..."), &ScriptEditor::openFile);
    addButton("icons/Save-96.png", tr("Save file"), &ScriptEditor::save);
    addButton("icons/Save as-96.png", tr("Save file as..."), &ScriptEditor::saveAs);
    addButton("icons/Refresh-96.png", tr("Refresh editor with file content. Warning: This will replace unsaved changes in the editor."), &ScriptEditor::reload);

    return w;
}

QCodeEditor *ScriptEditor::codeEditor()
{
    return ui->codeEdit;
}

QString ScriptEditor::fileNow()
{
    return ui->fileNowLabel->text();
}

void ScriptEditor::setFileNow(QString fileName)
{
    ui->fileNowLabel->setText(fileName);

    if (!mFsWatcher.files().isEmpty()) {
        mFsWatcher.removePaths(mFsWatcher.files());
    }

    QFileInfo f(fileName);
    if (f.exists()) {
        mFsWatcher.addPath(fileName);
    }

    emit fileNameChanged(fileName);
}

void ScriptEditor::setModeQml()
{
    ui->codeEdit->setHighlighter(new QmlHighlighter);
    ui->codeEdit->setCompleter(new QVescCompleter);
    ui->codeEdit->setHighlightBlocks(false);
    mIsModeLisp = false;
}

void ScriptEditor::setModeLisp()
{
    ui->codeEdit->setHighlighter(new LispHighlighter(CodeLoader::lispDocPaths()));
    ui->codeEdit->setCompleter(new QLispCompleter(CodeLoader::lispDocPaths()));
    ui->codeEdit->setCommentStr(";");
    ui->codeEdit->setIndentStrs("{(", "})");
    ui->codeEdit->setAutoParentheses(true);
    ui->codeEdit->setSeparateMinus(false);
    ui->codeEdit->setHighlightBlocks(true);
    ui->codeEdit->setHighlightOccurrences(true);
    mIsModeLisp = true;
    mDefinitionTimer.start();
    mCompileLispTimer.start(1000);
}

void ScriptEditor::reloadLispDocs()
{
    if (!mIsModeLisp) {
        return;
    }

    // The editor does not delete a replaced highlighter or completer
    auto oldHighlighter = ui->codeEdit->highlighter();
    auto oldCompleter = ui->codeEdit->completer();
    setModeLisp();
    delete oldHighlighter;
    delete oldCompleter;
}

QString ScriptEditor::contentAsText()
{
    QString res = ui->codeEdit->toPlainText();

    if (!QSettings().value("scripting/uploadContentEditor", true).toBool()) {
        QString fileName = fileNow();

        QFileInfo fi(fileName);
        if (!fi.exists()) {
            return res;
        }

        QFile file(fileName);
        if (!file.open(QIODevice::ReadOnly)) {
            return res;
        }

        res = file.readAll();

        file.close();
    }

    return res;
}

bool ScriptEditor::hasUnsavedContent()
{
    bool res = false;

    QString fileName = fileNow();
    QFileInfo fi(fileName);
    if (!fi.exists()) {
        // Use a threshold of 5 characters
        if (ui->codeEdit->toPlainText().size() > 5) {
            res = true;
        }
    } else {
        QFile file(fileName);
        if (file.open(QIODevice::ReadOnly)) {
            if (QString::fromUtf8(file.readAll()) !=
                    ui->codeEdit->toPlainText().toUtf8()) {
                res = true;
            }
        }
    }

    return res;
}

// Imported lisp files are usually loaded with read-eval-program, so their definitions are in scope too
QStringList ScriptEditor::importedLispFiles()
{
    QStringList res;
    auto imports = QRegularExpression("(?m)^\\s*\\(\\s*import\\s+\"([^\"]+)\"").globalMatch(ui->codeEdit->toPlainText());

    while (imports.hasNext()) {
        // Only regular lisp files, as reading a device such as /dev/zero would never end
        QFileInfo fi(QFileInfo(fileNow()).dir(), imports.next().captured(1));
        if (fi.isFile() && QStringList({"lbm", "lisp"}).contains(fi.suffix(), Qt::CaseInsensitive)) {
            res.append(fi.absoluteFilePath());
        }
    }

    return res;
}

// Only the symbol that stops a definition from being compiled is underlined, as underlining the whole
// expression would cover entire functions for e.g. recv
void ScriptEditor::updateBytecodeMarkers()
{
    QList<QTextEdit::ExtraSelection> markers;
    mCompileLisp = QSettings().value("compileLisp", true).toBool();
    if (!mCompileLisp) {
        ui->codeEdit->setMarkers(markers);
        return;
    }

    auto code = ui->codeEdit->toPlainText();
    static const QRegularExpression noCompileFile("(?m)^\\s*;+\\s*no-compile-file\\s*$");
    if (code.contains(noCompileFile)) {
        ui->codeEdit->setMarkers(markers);
        return;
    }

    static const QRegularExpression symbolRe("[^\\s()\\[\\]{}\"'`,;]+");
    for (const auto &fn: LispBytecode::compile(code, "editor").functions) {
        // Underlines are applied again on every cursor move, so too many of them make the editor slow
        if (markers.size() >= 200) {
            break;
        }

        if (fn.compiled || fn.atLine < 1) {
            continue;
        }

        // Definitions marked with no-compile are left uncompiled on purpose
        auto prev = ui->codeEdit->document()->findBlockByNumber(fn.line - 2);
        while (prev.isValid() && prev.text().trimmed().isEmpty()) {
            prev = prev.previous();
        }
        if (prev.isValid() && LispBytecode::isNoCompileFlag(prev.text())) {
            continue;
        }

        auto block = ui->codeEdit->document()->findBlockByNumber(fn.atLine - 1);
        auto text = block.text();
        // The column of the compiler counts UTF-8 bytes
        int col = QString::fromUtf8(text.toUtf8().left(fn.atCol - 1)).size();
        auto symbol = symbolRe.match(text, col);

        // A reason that applies to the whole definition is shown on its name. Only the definition itself starts
        // at the first character of its line.
        static const QRegularExpression nonSpace("\\S");
        if (fn.atLine == fn.line && col == text.indexOf(nonSpace)) {
            symbol = symbolRe.match(text, symbol.capturedEnd());
        }

        if (!symbol.hasMatch()) {
            continue;
        }

        QTextEdit::ExtraSelection m;
        m.cursor = QTextCursor(block);
        m.cursor.setPosition(block.position() + symbol.capturedStart());
        m.cursor.setPosition(block.position() + symbol.capturedEnd(), QTextCursor::KeepAnchor);
        m.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        m.format.setUnderlineColor(QColor(230, 150, 0));
        m.format.setToolTip(tr("%1 is not compiled to bytecode: %2").arg(fn.name, fn.reason));
        markers.append(m);
    }

    ui->codeEdit->setMarkers(markers);
}

// The vars in scope are defined between the start of the top-level form at the cursor and the cursor
QString ScriptEditor::localScopeCode(int *start)
{
    auto first = ui->codeEdit->topLevelFormStart(1000);
    *start = first.isValid() ? first.position() : ui->codeEdit->textCursor().position();

    auto tc = ui->codeEdit->textCursor();
    tc.setPosition(*start);
    tc.setPosition(ui->codeEdit->textCursor().position(), QTextCursor::KeepAnchor);
    return tc.selectedText().replace(QChar::ParagraphSeparator, '\n');
}

bool ScriptEditor::gotoDefinition(QString symbol)
{
    auto match = lispDefinitionRegex(symbol).match(ui->codeEdit->toPlainText());
    if (match.hasMatch()) {
        jumpTo(match.capturedStart(1), match.capturedEnd(1));
    }
    return match.hasMatch();
}

void ScriptEditor::jumpTo(int start, int end)
{
    // The text may have shrunk since the position was stored
    int last = ui->codeEdit->document()->characterCount() - 1;
    auto tc = ui->codeEdit->textCursor();
    tc.setPosition(qMin(start, last));
    tc.setPosition(qMin(end, last), QTextCursor::KeepAnchor);
    ui->codeEdit->setTextCursor(tc);
    ui->codeEdit->setFocus();
}

void ScriptEditor::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (ui->searchEdit->hasFocus() || ui->replaceEdit->hasFocus()) {
            on_searchHideButton_clicked();
        }
    }
}

void ScriptEditor::openFile()
{
    QString path = fileNow();
    if (path.isEmpty()) {
        path = QSettings().value("scripting/lastPath", "").toString();
    }

    QString fileName = QFileDialog::getOpenFileName(this,
                                                    tr("Open %1 File").arg(mIsModeLisp ? "LispBM" : "Qml"), path,
                                                    mIsModeLisp ? tr("LispBM files (*.lbm *.lisp)") : tr("QML files (*.qml)"));

    if (!fileName.isEmpty()) {
        QFile file(fileName);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::critical(this, tr("Open %1 File").arg(mIsModeLisp ? "LispBM" : "Qml"),
                                  "Could not open\n" + fileName + "\nfor reading");
            return;
        }

        QSettings().setValue("scripting/lastPath", QFileInfo(file).canonicalPath());

        // Keep unsaved edits and open the file in a new tab instead
        if (hasUnsavedContent()) {
            emit openInNewTab(fileName);
            return;
        }

        ui->codeEdit->setPlainText(file.readAll());
        setFileNow(fileName);

        emit fileOpened(fileName);

        file.close();
    }
}

void ScriptEditor::save()
{
    QString fileName = fileNow();

    QFileInfo fi(fileName);
    if (!fi.exists()) {
        saveAs();
        return;
    }

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::critical(this, tr("Save %1 File").arg(mIsModeLisp ? "LispBM" : "Qml"),
                              "Could not open\n" + fileName + "\nfor writing");
        return;
    }

    if (!mFsWatcher.files().isEmpty()) {
        mFsWatcher.removePaths(mFsWatcher.files());
    }

    file.write(ui->codeEdit->toPlainText().toUtf8());
    file.close();
    mFsWatcher.addPath(fileName);

    emit fileSaved(fileName);
}

void ScriptEditor::saveAs()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save %1").arg(mIsModeLisp ? "LispBM" : "Qml"), fileNow(),
                                                    mIsModeLisp ? tr("LispBM files (*.lbm *.lisp)") : tr("QML files (*.qml)"));

    if (!fileName.isEmpty()) {
        QString extension = mIsModeLisp ? ".lbm" : ".qml";
        bool hasExtension;
        if (mIsModeLisp) {
            hasExtension = fileName.endsWith(".lbm", Qt::CaseInsensitive)
                || fileName.endsWith(".lisp", Qt::CaseInsensitive);
        } else {
            hasExtension = fileName.endsWith(".qml", Qt::CaseInsensitive);
        }

        if (!hasExtension) {
            fileName.append(extension);
        }

        QFile file(fileName);
        if (!file.open(QIODevice::WriteOnly)) {
            QMessageBox::critical(this, tr("Save %1 File").arg(mIsModeLisp ? "LispBM" : "Qml"),
                                  "Could not open\n" + fileName + "\nfor writing");
            return;
        }

        if (!mFsWatcher.files().isEmpty()) {
            mFsWatcher.removePaths(mFsWatcher.files());
        }

        file.write(ui->codeEdit->toPlainText().toUtf8());
        file.close();

        setFileNow(fileName);
        emit fileSaved(fileName);
    }
}

void ScriptEditor::on_searchEdit_textChanged(const QString &arg1)
{
    ui->codeEdit->searchForString(arg1);
}

void ScriptEditor::on_searchPrevButton_clicked()
{
    ui->codeEdit->searchPreviousResult();
    ui->codeEdit->setFocus();
}

void ScriptEditor::on_searchNextButton_clicked()
{
    ui->codeEdit->searchNextResult();
    ui->codeEdit->setFocus();
}

void ScriptEditor::on_replaceThisButton_clicked()
{
    if (ui->codeEdit->textCursor().selectedText().compare(ui->searchEdit->text(),
                                                          ui->searchCaseSensitiveBox->isChecked() ?
                                                              Qt::CaseSensitive : Qt::CaseInsensitive) == 0) {
        ui->codeEdit->textCursor().insertText(ui->replaceEdit->text());
        ui->codeEdit->searchNextResult();
    }
}

void ScriptEditor::on_replaceAllButton_clicked()
{
    auto matches = ui->codeEdit->searchMatches();
    for (int i = 0;i < matches;i++) {
        ui->codeEdit->searchNextResult();
        ui->codeEdit->textCursor().insertText(ui->replaceEdit->text());
    }
}

void ScriptEditor::on_searchHideButton_clicked()
{
    ui->searchWidget->setVisible(false);
    ui->codeEdit->searchForString("");
    ui->codeEdit->setFocus();
}

void ScriptEditor::on_searchCaseSensitiveBox_toggled(bool checked)
{
    ui->codeEdit->searchSetCaseSensitive(checked);
}

void ScriptEditor::reload()
{
    QString fileName = fileNow();

    QFileInfo fi(fileName);
    if (!fi.exists()) {
        QMessageBox::warning(this, tr("Refresh File"), tr("No file is open."));
        return;
    }

    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, tr("Refresh File"),
                              "Could not open\n" + fileName + "\nfor reading.");
        return;
    }

    ui->codeEdit->setPlainText(QString::fromUtf8(file.readAll()));
    file.close();
    emit fileOpened(fileName);
}

void ScriptEditor::on_searchEdit_returnPressed()
{
    if (QApplication::keyboardModifiers() == Qt::ControlModifier) {
        ui->codeEdit->searchPreviousResult();
    } else {
        ui->codeEdit->searchNextResult();
    }
}

void ScriptEditor::on_fileChangeIgnoreButton_clicked()
{
    ui->fileChangedWidget->setVisible(false);
    ui->codeEdit->setEnabled(true);
    ui->codeEdit->setFocus();
}

void ScriptEditor::on_fileChangedReloadButton_clicked()
{
    reload();
    on_fileChangeIgnoreButton_clicked();
}
