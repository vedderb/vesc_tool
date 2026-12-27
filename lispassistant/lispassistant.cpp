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

#include "lispassistant.h"
#include "llm/llmmodels.h"
#include "llm/llmlocal.h"
#include "widgets/scripteditor.h"
#include "vescinterface.h"
#include "dbcfile.h"
#include "utility.h"
#include <QComboBox>
#include <QTextBrowser>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QListWidget>
#include <QMessageBox>
#include <QSettings>
#include <QKeyEvent>
#include <QScrollBar>
#include <QClipboard>
#include <QApplication>
#include <QTextCursor>

LispAssistant::LispAssistant(QWidget *parent) : QWidget(parent)
{
    mConv = new LispAiConversation(this);

    mTaskBox = new QComboBox;
    for (const auto &t: LispAiPrompt::tasks()) {
        if (!t.name.isEmpty()) {
            mTaskBox->addItem(t.name, t.id);
        }
    }
    mTaskBox->setToolTip(tr("What the assistant does. Another choice starts a new conversation."));
    mTaskBox->setCurrentIndex(qMax(0, mTaskBox->findData(QSettings().value("lispAi/task", "ask"))));

    mSettingsButton = new QToolButton;
    mSettingsButton->setIcon(Utility::getIcon("icons/Settings-96.png"));
    mSettingsButton->setToolTip(tr("Choose and set up the language model"));
    mSettingsButton->setAutoRaise(true);

    mClearButton = new QToolButton;
    mClearButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    mClearButton->setToolTip(tr("Start a new conversation"));
    mClearButton->setAutoRaise(true);

    auto closeButton = new QToolButton;
    closeButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
    closeButton->setToolTip(tr("Close the assistant. The conversation is kept until VESC Tool is closed."));
    closeButton->setAutoRaise(true);
    connect(closeButton, &QToolButton::clicked, this, &LispAssistant::closeClicked);

    auto top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->addWidget(mTaskBox, 1);
    top->addWidget(mClearButton);
    top->addWidget(mSettingsButton);
    top->addWidget(closeButton);

    mView = new QTextBrowser;
    mView->setOpenLinks(false);
    connect(mView, &QTextBrowser::anchorClicked, this, [this](const QUrl &link) {
        if (link.scheme() == "local") {
            LlmModels::open(this);
        } else {
            QDesktopServices::openUrl(link);
        }
    });
    connect(LlmLocal::instance(), &LlmLocal::changed, this, &LispAssistant::render);

    mInsertButton = new QPushButton(tr("Insert"));
    mInsertButton->setToolTip(tr("Put the code of the last answer in the file: at the cursor, or in place of the code "
                                 "that was selected. Functions and globals that the file has already are replaced, and "
                                 "new ones go above the loop or function with the cursor. Undo takes it all back."));
    mNewTabButton = new QPushButton(tr("New Tab"));
    mNewTabButton->setToolTip(tr("Open the code of the last answer in a new tab"));
    mCopyButton = new QPushButton(tr("Copy"));
    mCopyButton->setToolTip(tr("Copy the code of the last answer"));
    mRetryButton = new QPushButton(tr("Try Again"));
    mRetryButton->setToolTip(tr("Ask for the last answer again when it is not right. The model starts over without the "
                                "answer that it gave, and a new program is written in another way. What is written in "
                                "the request field goes with it as what is wrong with the answer. Code of the answer "
                                "that was inserted stays in the file until the new code is inserted, which replaces it "
                                "unless the file was changed after that."));

    auto codeBar = new QHBoxLayout;
    codeBar->setContentsMargins(0, 0, 0, 0);
    codeBar->addWidget(new QLabel(tr("Code:")));
    codeBar->addWidget(mInsertButton);
    codeBar->addWidget(mNewTabButton);
    codeBar->addWidget(mCopyButton);
    codeBar->addStretch();
    codeBar->addWidget(mRetryButton);

    mInput = new QPlainTextEdit;
    mInput->setMaximumHeight(fontMetrics().lineSpacing() * 5);
    mInput->installEventFilter(this);

    mSendButton = new QPushButton(tr("Send"));
    mSendButton->setToolTip(tr("Send the request (Enter). Shift+Enter makes a new line."));

    mStatus = new QLabel;
    mStatus->setWordWrap(true);

    mFileBox = new QCheckBox(tr("With file"));
    mFileBox->setToolTip(tr("The code of the model is made to fit in the open file, and is checked and tried there. The "
                            "model gets the file when code is selected, when the cursor is in a function or loop or when "
                            "the request sounds like it is about the file. Turn this off for code that has nothing to do "
                            "with the file."));
    mFileBox->setChecked(QSettings().value("lispAi/withFile", true).toBool());
    connect(mFileBox, &QCheckBox::toggled, this, [](bool checked) {
        QSettings().setValue("lispAi/withFile", checked);
    });

    auto bottom = new QHBoxLayout;
    bottom->setContentsMargins(0, 0, 0, 0);
    bottom->addWidget(mStatus, 1);
    bottom->addWidget(mFileBox);
    bottom->addWidget(mSendButton);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(top);
    layout->addWidget(mView, 1);
    layout->addLayout(codeBar);
    layout->addWidget(mInput);
    layout->addLayout(bottom);

    mRenderTimer.setSingleShot(true);
    mRenderTimer.setInterval(150);
    connect(&mRenderTimer, &QTimer::timeout, this, &LispAssistant::render);

    auto updatePlaceholder = [this]() {
        auto t = LispAiPrompt::task(mTaskBox->currentData().toString());
        mInput->setPlaceholderText(t.placeholder);
        QSettings().setValue("lispAi/task", t.id);
    };
    updatePlaceholder();
    connect(mTaskBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, updatePlaceholder);

    connect(mSendButton, &QPushButton::clicked, this, &LispAssistant::send);
    connect(mRetryButton, &QPushButton::clicked, this, &LispAssistant::retry);
    connect(mClearButton, &QToolButton::clicked, this, &LispAssistant::clear);
    connect(mSettingsButton, &QToolButton::clicked, this, [this]() { LlmModels::open(this); });

    connect(mInsertButton, &QPushButton::clicked, this, &LispAssistant::insert);
    connect(mNewTabButton, &QPushButton::clicked, this, [this]() { emit openInNewTab(mLastCode); });
    connect(mCopyButton, &QPushButton::clicked, this, [this]() { QApplication::clipboard()->setText(mLastCode); });

    connect(mConv, &LispAiConversation::status, mStatus, &QLabel::setText);
    connect(mConv, &LispAiConversation::token, this, [this](QString text) {
        mAnswer += text;
        if (!mRenderTimer.isActive()) {
            mRenderTimer.start();
        }
    });
    connect(mConv, &LispAiConversation::discarded, this, [this]() {
        mAnswer.clear();
        if (!mRenderTimer.isActive()) {
            mRenderTimer.start();
        }
    });
    connect(mConv, &LispAiConversation::answered, this, &LispAssistant::answered);
    connect(mConv, &LispAiConversation::failed, this, &LispAssistant::failed);

    setCode(QString());
    setBusy(false);
    render();
}

bool LispAssistant::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == mInput && event->type() == QEvent::KeyPress) {
        auto e = static_cast<QKeyEvent*>(event);
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !(e->modifiers() & Qt::ShiftModifier)) {
            if (!mConv->isBusy()) {
                send();
            }
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

// A description of the connected device for the prompt, and its platform and firmware as the documentation
// names them for the check
QString LispAssistant::target(QString *platform, QString *firmware) const
{
    if (!mVesc || !mVesc->isPortConnected()) {
        return QString();
    }

    auto p = mVesc->getLastFwRxParams();
    if (p.major <= 0) {
        return QString();
    }

    *platform = LispCheck::platform(p);
    *firmware = LispCheck::firmware(p);
    const QString kind = *platform == "ESC" ? "VESC motor controller (ESC)" : (*platform == "Express" ? "VESC Express" :
                                                                  "VESC BMS, whose extensions are not in the reference");

    return QString("%1, hardware %2, firmware %3").arg(kind, p.hw, *firmware);
}

void LispAssistant::send()
{
    if (mConv->isBusy()) {
        mConv->stop();
        failed(mAnswer, tr("Stopped."));
        mStatus->setText(tr("Stopped"));
        return;
    }

    QString request = mInput->toPlainText().trimmed();
    auto t = LispAiPrompt::task(mTaskBox->currentData().toString());
    auto editor = mEditor ? mEditor() : nullptr;
    LispAiEdit here;
    if (editor) {
        auto cursor = editor->codeEditor()->textCursor();
        here = LispAiEdit(editor->codeEditor()->toPlainText(), cursor.selectionStart(), cursor.selectionEnd());
    }
    const QString file = here.file;

    QString platform, firmware;
    QString tgt = target(&platform, &firmware);

    // The code of the model can use what the file and its imports define. A selection is always meant.
    LispAiEdit edit;
    if (mFileBox->isChecked() || here.hasSelection()) {
        edit = here;
    }
    QString context = edit.isEmpty() ? file : QString();
    if (editor) {
        QFileInfo fi(editor->fileNow());
        // Without a device the file can say what it is for
        const auto program = editor->program(file);
        if (platform.isEmpty()) {
            platform = program.platform;
            tgt = LispAiPrompt::namedTarget(platform);
        }
        context += "\n" + program.extensions +
                LispCheck::importedCode(file, fi.exists() ? fi.absolutePath() : QDir::currentPath());
    }
    auto place = [&]() {
        if (edit.isEmpty()) {
            return QString();
        }
        if (!edit.isAbout(request)) {
            return tr(" *(as new code for the file)*");
        }
        return (edit.hasSelection() ? tr(" *(selected code at line %1)*") :
                                      tr(" *(with the file, cursor at line %1)*")).arg(edit.line());
    };

    // The code that is in the file is not of the request that is asked now
    auto newRequest = [this]() {
        mInserted.clear();
        mCodeIsLast = false;
    };

    // Without a request it is a new explanation, of the code as it is selected now
    if (!mConv->isEmpty() && t.id == mConv->taskId() && t.id != "dbc" && !request.isEmpty()) {
        mTranscript += "**" + tr("You") + ":** " + request.toHtmlEscaped() +
                       (edit.hasSelection() ? place() : QString()) + "\n\n";
        mInput->clear();
        mAnswer.clear();
        setBusy(true);
        render();
        mEdit = edit;
        newRequest();
        mConv->followUp(request, edit, context);
        return;
    }

    QString code;
    mEdit = edit;

    if (t.id == "dbc") {
        if (!codeFromDbc(&code)) {
            return;
        }
        // The functions from the DBC file are code to use, so the rest of the file is only for the check
        edit = LispAiEdit();
        context = file + "\n" + code + "\n" + context; // The imports last, as they are marked with their file names
        mDbcCode = code;

        // Without a request the code from the DBC file is the answer
        if (request.isEmpty()) {
            newRequest();
            mConv->clear();
            setBusy(false);
            auto issues = LispCheck::check(code, file, platform, firmware);
            mTranscript += "```lisp\n" + code + "\n```\n\n";
            if (!issues.isEmpty()) {
                mTranscript += "**" + tr("Check") + ":**" + issueList(issues);
            }
            setCode(code);
            render();
            return;
        }
    } else if (t.usesCode && !edit.hasSelection()) {
        code = file;
        edit = LispAiEdit();
        if (code.trimmed().isEmpty()) {
            mStatus->setText(tr("Open a file or select code in the editor first."));
            return;
        }
    }

    if (t.id == "ask" && request.isEmpty()) {
        mStatus->setText(tr("Write what the code should do."));
        return;
    }

    if (t.id != "dbc") {
        mTranscript += "---\n\n**" + t.name + "**" + (request.isEmpty() ? "" : ": " + request.toHtmlEscaped()) +
                       (code.isEmpty() ? place() : tr(" *(the file)*")) + "\n\n";
    } else {
        mTranscript += "**" + tr("You") + ":** " + request.toHtmlEscaped() + "\n\n";
    }

    mInput->clear();
    mAnswer.clear();
    setBusy(true);
    render();
    newRequest();
    mConv->start(t, request, code, edit, context, tgt, platform, firmware);
}

// Asks the last request again, when its answer is not what was asked for
void LispAssistant::retry()
{
    if (!mConv->canRetry()) {
        return;
    }

    const QString hint = mInput->toPlainText().trimmed();
    mTranscript += "**" + tr("Try again") + (hint.isEmpty() ? "**" : ":** " + hint.toHtmlEscaped()) + "\n\n";
    mInput->clear();
    mAnswer.clear();
    setBusy(true);
    render();
    mConv->retry(hint);
}

// Puts the code of the last answer in the file as it was checked, in one step to undo
void LispAssistant::insert()
{
    auto editor = mEditor ? mEditor() : nullptr;
    if (!editor) {
        emit openInNewTab(mLastCode);
        return;
    }

    auto code = editor->codeEditor();
    auto edit = editNow(editor);
    // The code of an answer that was asked again replaces the code of the answer before. The undo can also be of
    // something else, as when the insert changed nothing.
    if (mReplaces && !mInserted.isEmpty() && edit.file == mInserted) {
        code->undo();
        if (code->toPlainText() == mInsertedAt.file) {
            edit = mInsertedAt;
        } else {
            code->redo();
        }
    }
    const auto parts = edit.parts(mLastCode);
    auto cursor = code->textCursor();
    // The model indents by one level for each line that opens brackets, and auto-indent by one for each bracket
    const bool autoIndent = code->isAutoIndented();

    cursor.beginEditBlock();
    for (int i = parts.size() - 1; i >= 0; i--) {
        cursor.setPosition(parts.at(i).from);
        cursor.setPosition(parts.at(i).to, QTextCursor::KeepAnchor);
        cursor.insertText(parts.at(i).text);
    }

    // Positions as a line and the characters after its indentation, which indenting does not change
    auto doc = code->document();
    auto indentation = [](const QTextBlock &b) {
        const QString text = b.text();
        int num = 0;
        while (num < text.size() && text.at(num).isSpace()) {
            num++;
        }
        return num;
    };
    struct Place {
        int line;
        int column;
    };
    auto place = [&](int pos) {
        auto b = doc->findBlock(pos);
        return Place({b.blockNumber(), pos - b.position() - indentation(b)});
    };
    auto position = [&](const Place &p) {
        auto b = doc->findBlockByNumber(p.line);
        return b.position() + indentation(b) + p.column;
    };

    // The parts without the empty lines around them
    QVector<QPair<Place, Place>> places;
    int largest = -1;
    int size = 0;
    int moved = 0;
    for (const auto &p: parts) {
        int start = p.from + moved;
        int end = start + p.text.size();
        moved += p.text.size() - (p.to - p.from);
        while (start < end && doc->characterAt(start).isSpace()) {
            start++;
        }
        while (end > start && doc->characterAt(end - 1).isSpace()) {
            end--;
        }
        if (start < end) {
            if (end - start > size) {
                size = end - start;
                largest = places.size();
            }
            places.append({place(start), place(end)});
        }
    }

    for (const auto &p: places) {
        if (autoIndent) {
            // A line that starts with code of the file stays as it is
            code->autoIndentLines(p.first.line + (p.first.column > 0 ? 1 : 0), p.second.line);
        }
    }
    cursor.endEditBlock();

    // The new code is selected, so that it can be seen and the next request is about it
    if (largest >= 0) {
        cursor.setPosition(position(places.at(largest).first));
        cursor.setPosition(position(places.at(largest).second), QTextCursor::KeepAnchor);
    }
    code->setTextCursor(cursor);
    code->centerCursor();
    code->setFocus();

    mReplaces = false;
    mInserted.clear();
    if (mCodeIsLast) {
        mInserted = code->toPlainText();
        mInsertedAt = edit;
    }
}

// Where the code of the last answer goes: in place of the selection that the request was about, also when that was
// moved by other changes, or at the cursor as it is now
LispAiEdit LispAssistant::editNow(ScriptEditor *editor) const
{
    auto cursor = editor->codeEditor()->textCursor();
    const QString file = editor->codeEditor()->toPlainText();
    LispAiEdit res(file, cursor.selectionStart(), cursor.selectionEnd());
    if (mCodeEdit.hasSelection()) {
        if (file == mCodeEdit.file) {
            return mCodeEdit;
        }
        const QString old = mCodeEdit.selection();
        int pos = file.indexOf(old);
        if (pos >= 0 && file.indexOf(old, pos + 1) < 0) {
            res = LispAiEdit(file, pos, pos + old.size());
        }
    }
    res.without = mCodeEdit.without;
    return res;
}

// The issues of a check as a list in markdown, which follows its heading
QString LispAssistant::issueList(const QList<LispCheck::Issue> &issues)
{
    QString res = "\n\n";
    for (const auto &i: issues) {
        res += "- " + QString(i.error ? "" : tr("(warning) ")) + i.text + "\n";
    }
    return res + "\n";
}

void LispAssistant::answered(const LispAiConversation::Answer &answer)
{
    const QString &code = answer.code;
    const auto &issues = answer.issues;
    mAnswer.clear();
    mTranscript += answer.text + "\n\n";

    if (!code.isEmpty() && LispAiPrompt::task(mConv->taskId()).writesCode) {
        if (issues.isEmpty()) {
            mTranscript += "**" + tr("Check") + ":** " +
                           tr("the code compiles and only uses functions that are documented or defined.") +
                           (answer.tried ? " " + tr("It ran in the simulation without errors.") : QString()) + "\n\n";
        } else {
            mTranscript += "**" + tr("Check") + ":**" + issueList(issues);
        }
        if (!answer.where.isEmpty() && !answer.fixing) {
            mTranscript += "**" + tr("Insert") + ":** " + answer.where.toHtmlEscaped() + "\n\n";
        }
    }

    if (answer.reviewed) {
        // From the check itself, as the model can leave a problem out or make one up
        mTranscript += "**" + tr("Check") + ":**";
        if (issues.isEmpty()) {
            mTranscript += " " + tr("no problems found. The code compiles, all functions that it calls exist and every "
                                    "endless loop sleeps.") + "\n\n";
        } else {
            mTranscript += issueList(issues);
        }
    }

    if (answer.fixing) {
        mTranscript += "*" + tr("Asking the model to fix it (%1 of %2)...")
                .arg(answer.attempt).arg(LispAiConversation::maxFixAttempts()) + "*\n\n";
        render();
        return;
    }

    setBusy(false);
    if (!code.isEmpty()) {
        // The code of the model calls the functions from the DBC file, so they are inserted together
        mEdit.without = answer.without;
        setCode(mConv->taskId() == "dbc" ? mDbcCode + "\n" + code : code);
    }
    render();
}

void LispAssistant::failed(const QString &text, const QString &error)
{
    setBusy(false);
    // The text can be mAnswer itself, when the answer was stopped. A code block that it did not get to the end of
    // would take the error in.
    QString shown = text;
    if (shown.count("```") % 2 == 1) {
        shown += "\n```";
    }
    mAnswer.clear();
    mTranscript += shown + "\n\n**" + tr("Error") + ":** " + QString(error).toHtmlEscaped()
            .replace("\n", "<br>") + "\n\n";
    render();
}

void LispAssistant::setCode(const QString &code)
{
    mLastCode = code;
    mCodeIsLast = true;
    mReplaces = true;
    // Of the request that the code answers, as a later request can be about another place and get no code
    mCodeEdit = mEdit;
    mInsertButton->setEnabled(!code.isEmpty());
    mNewTabButton->setEnabled(!code.isEmpty());
    mCopyButton->setEnabled(!code.isEmpty());
}

void LispAssistant::render()
{
    QString md = mTranscript + mAnswer;
    if (md.isEmpty()) {
        const QString local = LlmLocal::used().name;
        QString model;
        if (!local.isEmpty()) {
            model = tr("The assistant uses the language model **%1** on this computer. [Change that](local:models).")
                    .arg(local);
        } else {
            model = tr("The assistant uses a language model, now the one at **%1**. That can be any OpenAI-compatible "
                       "server, such as llama-server of llama.cpp, Ollama or LM Studio; change it under settings (the "
                       "gear).").arg(LlmClient::settingUrl().toHtmlEscaped());
            if (LlmLocal::isSupported()) {
                model += " " + tr("[Download a model](local:models) to run it on this computer instead, which works "
                                  "without internet.");
            }
        }
        md = tr("Choose above if the assistant writes or explains code, write what you need and press Enter. For throttle "
                "curves, filters, plots in Experiment Plot and hill hold it has extra help. The assistant reads the documentation of "
                "VESC Tool, the examples and the packages to answer, and checks the code that it writes with the "
                "LispBM compiler and the documentation. Put the cursor where new code should go, or select the "
                "code to change or to ask about.") + "\n\n" + model + "\n\n" +
             tr("The code of a model can be wrong. Read it and test it with the motor off the ground first.");
    }

    auto bar = mView->verticalScrollBar();
    bool atEnd = bar->value() >= bar->maximum() - 30;
    int value = bar->value();
    mView->setHtml(Utility::md2html(md));
    bar->setValue(atEnd ? bar->maximum() : value);
}

void LispAssistant::clear()
{
    mConv->clear();
    setBusy(false);
    mTranscript.clear();
    mAnswer.clear();
    mStatus->clear();
    setCode(QString());
    render();
}

void LispAssistant::setBusy(bool busy)
{
    mSendButton->setText(busy ? tr("Stop") : tr("Send"));
    mTaskBox->setEnabled(!busy);
    mClearButton->setEnabled(!busy);
    mRetryButton->setEnabled(!busy && mConv->canRetry());
}

bool LispAssistant::codeFromDbc(QString *code)
{
    QSettings s;
    QString path = QFileDialog::getOpenFileName(this, tr("Open DBC File"), s.value("lispAi/dbcDir").toString(),
                                                tr("DBC files (*.dbc);;All files (*)"));
    if (path.isEmpty()) {
        return false;
    }
    s.setValue("lispAi/dbcDir", QFileInfo(path).absolutePath());

    DbcFile dbc;
    if (!dbc.load(path) || dbc.messages.isEmpty()) {
        QMessageBox::warning(this, tr("DBC File"), tr("Could not read any messages from %1.").arg(path));
        return false;
    }

    QDialog d(this);
    d.setWindowTitle(tr("Messages for LispBM"));
    auto list = new QListWidget;
    for (const auto &m: dbc.messages) {
        auto item = new QListWidgetItem(QString("%1 (0x%2, %3 signals)").arg(m.name).arg(m.id, 0, 16)
                                        .arg(m.sigs.size()));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        list->addItem(item);
    }
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto layout = new QVBoxLayout(&d);
    layout->addWidget(new QLabel(tr("The functions to send and read these messages are made from the file:")));
    layout->addWidget(list);
    layout->addWidget(buttons);
    d.resize(450, 400);

    if (d.exec() != QDialog::Accepted) {
        return false;
    }

    QList<int> inds;
    for (int i = 0; i < list->count(); i++) {
        if (list->item(i)->checkState() == Qt::Checked) {
            inds.append(i);
        }
    }
    if (inds.isEmpty()) {
        return false;
    }

    *code = dbc.toLisp(inds);
    mTranscript += "---\n\n**" + tr("CAN messages from %1").arg(QFileInfo(path).fileName().toHtmlEscaped()) +
                   "** (" + tr("%1 messages").arg(inds.size()) + ")\n\n";
    return true;
}
