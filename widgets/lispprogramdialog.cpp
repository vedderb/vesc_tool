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

#include "lispprogramdialog.h"
#include "lisptools/lispindex.h"
#include "llm/llmmodels.h"
#include "utility.h"
#include <QDialogButtonBox>
#include <QFile>
#include <QFontDatabase>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <functional>

namespace {

struct Row {
    QStringList cells; // Three
    QString detail; // Is shown when the row is selected
    QString color;
    QString fileName; // Empty for the tab that the dialog is about
    int line = 0; // 0 when there is nothing to go to
    QList<Row> rows;
};

// A tree puts the widget of an item in the place of its text, which is narrower than the cell, so a button
// sized to the cell does not fit. This gives it the whole cell, less a gap to the buttons next to it.
class CellWidgetDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        editor->setGeometry(option.rect.adjusted(2, 2, -2, -2));
    }
};

QString count(int num, const QString &what)
{
    return QString("%1 %2%3").arg(num).arg(what, num == 1 ? "" : "s");
}

// A line with those before and after it
QString around(const QStringList &lines, int line)
{
    QString res;
    for (int n = qMax(1, line - 3);n <= qMin(int(lines.size()), line + 3);n++) {
        res += QString("\n%1 %2  %3").arg(n == line ? ">" : " ").arg(n, 5).arg(lines.at(n - 1));
    }
    return res;
}

} // namespace

// Rows in groups with a button that goes to the line of each, and the details of the selected one
class LispRowView : public QSplitter
{
public:
    LispRowView(Qt::Orientation orientation, const QStringList &headers, int wideColumn,
                const std::function<void(const Row &row)> &goTo) :
        QSplitter(orientation), mGoTo(goTo)
    {
        mTree = new QTreeWidget;
        mTree->setHeaderLabels(headers + QStringList(""));
        mTree->setItemDelegateForColumn(3, new CellWidgetDelegate(mTree));
        // As the last column it would only get the space that is left, which can be less than the button
        mTree->header()->setStretchLastSection(false);
        mTree->header()->setSectionResizeMode(wideColumn, QHeaderView::Stretch);
        mText = new QPlainTextEdit;
        mText->setReadOnly(true);
        mText->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        connect(mTree, &QTreeWidget::currentItemChanged, mText, [this](QTreeWidgetItem *item) {
            mText->setPlainText(item ? item->data(0, Qt::UserRole).toString() : "");
        });
        addWidget(mTree);
        addWidget(mText);
        setSizes({500, orientation == Qt::Horizontal ? 500 : 250});
    }

    // The same row is selected again, as long as the rows stayed the same
    void setRows(const QList<Row> &groups)
    {
        const auto current = mTree->currentIndex();
        const bool isFirst = !current.isValid();
        const int groupRow = current.parent().isValid() ? current.parent().row() : qMax(0, current.row());
        const int childRow = current.parent().isValid() ? current.row() : -1;
        const int treeScroll = mTree->verticalScrollBar()->value();
        const int textScroll = mText->verticalScrollBar()->value();

        mTree->clear();
        QSize cell;
        for (const auto &g: groups) {
            auto group = add(nullptr, g, &cell);
            for (const auto &r: g.rows) {
                add(group, r, &cell);
            }
            group->setExpanded(true);
        }
        // Every row, also those without a button, gets the height of the ones with
        if (cell.isValid()) {
            for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
                (*it)->setSizeHint(3, cell);
            }
        }
        for (int i = 0;i < 4;i++) {
            mTree->resizeColumnToContents(i);
        }

        auto group = mTree->topLevelItem(groupRow);
        auto item = group && childRow >= 0 ? group->child(childRow) : group;
        if (isFirst && group && groups.first().detail.isEmpty()) {
            item = group->child(0);
        }
        mTree->setCurrentItem(item ? item : mTree->topLevelItem(0));
        mTree->verticalScrollBar()->setValue(treeScroll);
        mText->verticalScrollBar()->setValue(textScroll);
    }

private:
    QTreeWidget *mTree;
    QPlainTextEdit *mText;
    std::function<void(const Row &row)> mGoTo;

    QTreeWidgetItem *add(QTreeWidgetItem *parent, const Row &row, QSize *cell)
    {
        auto item = parent ? new QTreeWidgetItem(parent, row.cells) : new QTreeWidgetItem(mTree, row.cells);
        item->setData(0, Qt::UserRole, row.detail);
        for (int i = 0;i < 3 && !row.color.isEmpty();i++) {
            item->setForeground(i, Utility::getAppQColor(row.color));
        }
        if (row.line > 0) {
            auto go = new QPushButton(tr("Go to line"));
            go->setAutoDefault(false);
            connect(go, &QPushButton::clicked, this, [this, row]() { mGoTo(row); });
            mTree->setItemWidget(item, 3, go);
            // Its size is only known once the style sheet is applied. The cell has room for the gap.
            go->ensurePolished();
            *cell = go->sizeHint() + QSize(4, 4);
        }
        return item;
    }
};

struct LispProgramDialog::Check {
    QStringList files; // The first one is the tab
    int next = 0;
    int errors = 0;
    int warnings = 0;
    QList<Row> groups;

    // The comments of all files are checked in one go, and this is where they are from
    struct SpellingFile {
        QStringList lines;
        QVector<int> lineStarts;
        int firstText = 0;
        Row group;
    };
    QList<SpellingFile> spellingFiles;
    int spellings = 0;
};

LispProgramDialog::LispProgramDialog(ScriptEditor *editor, CodeLoader *loader, QWidget *parent) :
    QDialog(parent), mEditor(editor), mLoader(loader), mSpelling(nullptr)
{
    const QString file = QFileInfo(editor->fileNow()).fileName();
    setWindowTitle(file.isEmpty() ? tr("Check Program") : tr("Check Program: %1").arg(file));
    resize(1000, 650);

    auto goTo = [this](const Row &row) {
        if (mEditor || !row.fileName.isEmpty()) {
            emit lineTriggered(row.fileName.isEmpty() ? mEditor.data() : nullptr, row.fileName, row.line);
        }
    };
    mTabs = new QTabWidget;
    auto addTab = [this](const QString &name, LispRowView *view) {
        auto page = new QWidget;
        auto layout = new QVBoxLayout(page);
        auto info = new QLabel;
        info->setWordWrap(true);
        layout->addWidget(info);
        layout->addWidget(view, 1);
        mTabs->addTab(page, name);
        return info;
    };
    mProblems = new LispRowView(Qt::Vertical, {tr("Problem"), tr("Line"), tr("Type")}, 0, goTo);
    mProblemInfo = addTab(tr("Problems"), mProblems);
    mBytecode = new LispRowView(Qt::Horizontal, {tr("Function"), tr("Line"), tr("Result")}, 2, goTo);
    mBytecodeInfo = addTab(tr("Bytecode"), mBytecode);
    if (LlmSpelling::isEnabled()) {
        mSpellings = new LispRowView(Qt::Vertical, {tr("Suggestion"), tr("Line"), tr("Comment")}, 2, goTo);
        mSpellingInfo = addTab(tr("Spelling"), mSpellings);
        connect(mSpellingInfo, &QLabel::linkActivated, this, [this]() { LlmModels::open(this); });
        connect(&mSpelling, &LlmSpelling::progress, this, [this](int percent) {
            mSpellingInfo->setText(tr("Checking the spelling in the comments of %1, %2 %...").
                                   arg(count(mCheck->spellingFiles.size(), "file")).arg(percent));
        });
        connect(&mSpelling, &LlmSpelling::answered, this, [this](int, int, const QVector<LlmSpelling::Suggestion> &found) {
            spellingAnswered(found);
        });
        connect(&mSpelling, &LlmSpelling::done, this, &LispProgramDialog::spellingDone);
    }

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto refreshButton = buttons->addButton(tr("Refresh"), QDialogButtonBox::ActionRole);
    refreshButton->setAutoDefault(false);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(refreshButton, &QPushButton::clicked, this, &LispProgramDialog::refresh);
    connect(mTabs, &QTabWidget::currentChanged, this, &LispProgramDialog::showBytecode);
    connect(mTabs, &QTabWidget::currentChanged, this, &LispProgramDialog::checkSpelling);
    connect(&mCheckTimer, &QTimer::timeout, this, &LispProgramDialog::checkNext);

    auto layout = new QVBoxLayout(this);
    layout->addWidget(mTabs);
    layout->addWidget(buttons);
    refresh();
}

void LispProgramDialog::refresh()
{
    if (!mEditor) {
        return;
    }
    mSpelling.stop();
    mCheck.reset(new Check);
    mCheck->files = QStringList(mEditor->fileNow()) + mEditor->program(mEditor->contentAsText(), mEditor->fileNow()).files;
    mCheckTimer.start(0);
    mBytecodeDone = false;
    showBytecode();
    mSpellingDone = false;
    checkSpelling();
}

// The code of one of the files, where another tab can have changes that are not saved
QString LispProgramDialog::codeOf(int file) const
{
    if (file == 0) {
        return mEditor->contentAsText();
    }
    const QFileInfo info(mCheck->files.at(file));
    for (auto e: parentWidget()->findChildren<ScriptEditor*>()) {
        if (QFileInfo(e->fileNow()) == info) {
            return e->contentAsText();
        }
    }
    QFile f(info.filePath());
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

QString LispProgramDialog::nameOf(int file) const
{
    const QString name = mCheck->files.at(file);
    return name.isEmpty() ? tr("Program") : QDir(mEditor->importDir()).relativeFilePath(name);
}

// Finds the problems in the next file, and shows all of them after the last one
void LispProgramDialog::checkNext()
{
    if (!mEditor || mCheck->next >= mCheck->files.size()) {
        mCheckTimer.stop();
        if (mEditor) {
            const int problems = mCheck->errors + mCheck->warnings;
            mProblems->setRows(mCheck->groups);
            mTabs->setTabText(0, problems > 0 ? tr("Problems (%1)").arg(problems) : tr("Problems"));
            mProblemInfo->setText(tr("Checked %1, with the files that this one imports and those that load it: %2 and %3.").
                                  arg(count(mCheck->files.size(), "file"), count(mCheck->errors, "error"),
                                      count(mCheck->warnings, "warning")));
        }
        return;
    }

    mProblemInfo->setText(tr("Checking file %1 of %2...").arg(mCheck->next + 1).arg(mCheck->files.size()));
    const bool isTab = mCheck->next == 0;
    const QString file = mCheck->files.at(mCheck->next++);
    const QString code = codeOf(mCheck->next - 1);

    Row group;
    QStringList hidden;
    int hiddenLine = 0, errors = 0, warnings = 0;
    const auto lines = code.split('\n');
    for (const auto &i: mEditor->issues(code, mEditor->program(code, file))) {
        if (i.hidden) {
            hidden.append(tr("Line %1: %2").arg(i.line).arg(i.text));
            hiddenLine = hiddenLine > 0 ? hiddenLine : i.line;
            continue;
        }

        const bool isError = i.error && !i.unknown;
        (isError ? errors : warnings)++;
        if (group.rows.size() >= 200) {
            continue; // Each row has a button, which takes too long for thousands of them
        }
        group.rows.append({{i.text.section('\n', 0, 0), QString::number(i.line), isError ? tr("Error") : tr("Warning")},
                           i.text + "\n" + around(lines, i.line),
                           isError ? "red" : "orange", isTab ? QString() : file, i.line, {}});
    }
    if (errors + warnings > group.rows.size()) {
        group.rows.append({{tr("And %1 in this file").arg(count(errors + warnings - int(group.rows.size()), "more problem")),
                            "", tr("Note")}, "", "", "", 0, {}});
    }
    if (!hidden.isEmpty()) {
        group.rows.append({{tr("%1 not found, which can be in a part of the program that is not known").
                            arg(count(hidden.size(), "name")), QString::number(hiddenLine), tr("Note")},
                           tr("The names are not marked in the editor, as a file that the code imports is missing or the rest "
                              "of the program is not known. Open the script that loads this file once. For functions of the "
                              "hardware, name its file in a comment such as ; @hw ../conf/hw_conf.c.") + "\n\n" +
                           hidden.join('\n'), "", isTab ? QString() : file, hiddenLine, {}});
    }
    if (!group.rows.isEmpty()) {
        group.cells = QStringList({nameOf(mCheck->next - 1), "", ""});
        mCheck->groups.append(group);
        mCheck->errors += errors;
        mCheck->warnings += warnings;
    }
}

// Only when it is looked at, as an import that cannot be packed gives a message
void LispProgramDialog::showBytecode()
{
    if (mTabs->currentIndex() != 1 || mBytecodeDone || !mEditor) {
        return;
    }
    mBytecodeDone = true;

    const QString code = mEditor->contentAsText();
    const QString dir = mEditor->importDir();
    QHash<QString, QString> files;
    const auto plain = mLoader->lispPackImports(code, dir, false, &files);
    if (plain.isEmpty()) {
        mBytecode->setRows({});
        mBytecodeInfo->setText(tr("The program cannot be uploaded, so there is no bytecode."));
        return;
    }

    // The functions come from the code without reduction, as the reduction moves the lines of the editor
    QList<QPair<QString, LispBytecode>> units;
    mLoader->lispCompile(plain, &units);
    const auto upload = QSettings().value("reduceLisp", false).toBool() ? mLoader->lispPackImports(code, dir, true) : plain;
    int compiled = 0, total = 0;
    QList<Row> groups;
    for (const auto &[name, bc]: units) {
        compiled += bc.compiledNum();
        total += bc.functions.size();
        Row group = {{name, "", bc.error.isEmpty() ? tr("%1 of %2 compiled").arg(bc.compiledNum()).arg(bc.functions.size()) :
                                                     tr("Not compiled")}, bc.error.isEmpty() ? bc.lisp : bc.error, "", "", 0, {}};
        // The first one is the program, which is the tab itself, as it can be unsaved. Package imports are not files, so
        // their lines cannot be shown.
        const bool hasLines = groups.isEmpty() || files.contains(name);
        for (const auto &f: bc.functions) {
            group.rows.append({{f.name, QString::number(f.line), f.compiled ? tr("%1 bytes").arg(f.code.size()) : f.reason},
                               f.compiled ? LispBytecode::disassemble(f.code) + "\nconsts: " + f.consts :
                                            tr("Not compiled: %1\nAt line %2, column %3:\n\n%4").
                                            arg(f.reason).arg(f.atLine).arg(f.atCol).arg(f.atSrc),
                               f.compiled ? "" : "red", groups.isEmpty() ? QString() : files.value(name),
                               hasLines ? f.line : 0, {}});
        }
        groups.append(group);
    }
    mBytecode->setRows(groups);
    mBytecodeInfo->setText(tr("Compiled %1 of %2 function definitions, which makes the upload %3 bytes instead of %4. %5").
                           arg(compiled).arg(total).arg(mLoader->lispCompile(upload).size()).arg(upload.size()).
                           arg(mLoader->lispBytecodeSupported() ?
                                   tr("The firmware supports this bytecode version.") :
                                   tr("The firmware does not support this bytecode version, so the code is uploaded uncompiled.")));
}

// Only when it is looked at, as it takes some time and needs the language model
void LispProgramDialog::checkSpelling()
{
    if (!mSpellings || mTabs->currentWidget() != mSpellings->parentWidget() || mSpellingDone || !mEditor) {
        return;
    }
    mSpellingDone = true;

    mSpellings->setRows({});
    mTabs->setTabText(mTabs->currentIndex(), tr("Spelling"));
    QVector<LlmSpelling::Text> texts;
    QSet<QString> names;
    LispIndex::instance().update();
    for (const auto &n: LispIndex::instance().names()) {
        names.insert(n);
    }
    for (int i = 0;i < mCheck->files.size();i++) {
        const QString code = codeOf(i);
        Check::SpellingFile f;
        f.lines = code.split('\n');
        int start = 0;
        for (const auto &line: std::as_const(f.lines)) {
            f.lineStarts.append(start);
            start += line.size() + 1;
        }
        f.firstText = texts.size();
        f.group.cells = QStringList({nameOf(i), "", ""});
        f.group.fileName = i == 0 ? QString() : mCheck->files.at(i);
        mCheck->spellingFiles.append(f);
        texts += LlmSpelling::texts(code, LlmSpelling::LispBM, &names);
    }
    mSpelling.start(texts, names, false);
}

void LispProgramDialog::spellingAnswered(const QVector<LlmSpelling::Suggestion> &found)
{
    for (const auto &s: found) {
        int i = mCheck->spellingFiles.size() - 1;
        while (mCheck->spellingFiles[i].firstText > s.text) {
            i--;
        }
        auto &f = mCheck->spellingFiles[i];
        const int line = std::upper_bound(f.lineStarts.begin(), f.lineStarts.end(), s.start) - f.lineStarts.begin();
        const QString text = f.lines.at(line - 1);
        const QString change = text.mid(s.start - f.lineStarts.at(line - 1), s.end - s.start) + QString(" \u2192 ") + s.right;
        f.group.rows.append({{change, QString::number(line), text.trimmed()}, change + "\n" + around(f.lines, line), "",
                             f.group.fileName, line, {}});
        mCheck->spellings++;
    }
    if (found.isEmpty()) {
        return;
    }

    QList<Row> groups;
    for (const auto &f: std::as_const(mCheck->spellingFiles)) {
        if (!f.group.rows.isEmpty()) {
            groups.append(f.group);
        }
    }
    mSpellings->setRows(groups);
    mTabs->setTabText(mTabs->indexOf(mSpellings->parentWidget()), tr("Spelling (%1)").arg(mCheck->spellings));
    if (mCheck->spellings >= 200) {
        mSpelling.stop();
        spellingDone(LlmSpelling::Finished, QString());
    }
}

void LispProgramDialog::spellingDone(LlmSpelling::Result result, const QString &error)
{
    if (result == LlmSpelling::Finished) {
        mSpellingInfo->setText(tr("Checked the comments of %1: %2. The language model can be wrong, and nothing is changed "
                                  "by itself.").
                               arg(count(mCheck->spellingFiles.size(), "file"), count(mCheck->spellings, "suggestion")));
    } else if (result == LlmSpelling::Failed) {
        mSpellingInfo->setText(error.toHtmlEscaped().replace('\n', "<br>") + QString(" <a href=\"settings\">%1</a>").
                               arg(tr("Settings")));
    } else {
        mSpellingInfo->setText(result == LlmSpelling::Busy ?
                                   tr("The language model is busy. Press Refresh when it is done.") :
                                   tr("The spelling check was stopped, as the language model was asked something else. "
                                      "Press Refresh to start it again."));
    }
}
