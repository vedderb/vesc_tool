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
#include "lispaimodels.h"
#include "lispailocal.h"
#include "scripteditor.h"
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
#include <QFormLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QDesktopServices>
#include <QCheckBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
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
#include <QJsonObject>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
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
    mSettingsButton->setToolTip(tr("Settings of the language model server"));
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
            showModels();
        } else {
            QDesktopServices::openUrl(link);
        }
    });
    connect(LispAiLocal::instance(), &LispAiLocal::changed, this, &LispAssistant::render);

    mInsertButton = new QPushButton(tr("Insert"));
    mInsertButton->setToolTip(tr("Put the code of the last answer in the file: at the cursor, or in place of the code "
                                 "that was selected. Functions and globals that the file has already are replaced, and "
                                 "new ones go above the loop or function with the cursor. Undo takes it all back."));
    mNewTabButton = new QPushButton(tr("New Tab"));
    mNewTabButton->setToolTip(tr("Open the code of the last answer in a new tab"));
    mCopyButton = new QPushButton(tr("Copy"));
    mCopyButton->setToolTip(tr("Copy the code of the last answer"));

    auto codeBar = new QHBoxLayout;
    codeBar->setContentsMargins(0, 0, 0, 0);
    codeBar->addWidget(new QLabel(tr("Code:")));
    codeBar->addWidget(mInsertButton);
    codeBar->addWidget(mNewTabButton);
    codeBar->addWidget(mCopyButton);
    codeBar->addStretch();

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
    connect(mClearButton, &QToolButton::clicked, this, &LispAssistant::clear);
    connect(mSettingsButton, &QToolButton::clicked, this, &LispAssistant::showSettings);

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

    *firmware = QString("%1.%2").arg(p.major).arg(p.minor, 2, 10, QChar('0'));
    QString kind;
    switch (p.hwType) {
    case HW_TYPE_VESC: *platform = "ESC"; kind = "VESC motor controller (ESC)"; break;
    case HW_TYPE_CUSTOM_MODULE: *platform = "Express"; kind = "VESC Express"; break;
    case HW_TYPE_VESC_BMS: *platform = "BMS"; kind = "VESC BMS, whose extensions are not in the reference"; break;
    }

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
        context += "\n" + LispAiCheck::importedCode(file, fi.exists() ? fi.absolutePath() : QDir::currentPath());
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

    // Without a request it is a new explanation, of the code as it is selected now
    if (!mConv->isEmpty() && t.id == mConv->taskId() && t.id != "dbc" && !request.isEmpty()) {
        mTranscript += "**" + tr("You") + ":** " + request.toHtmlEscaped() +
                       (edit.hasSelection() ? place() : QString()) + "\n\n";
        mInput->clear();
        mAnswer.clear();
        setBusy(true);
        render();
        mEdit = edit;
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
            mConv->clear();
            auto issues = LispAiCheck::check(code, file, platform, firmware);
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
    mConv->start(t, request, code, edit, context, tgt, platform, firmware);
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
}

// Where the code of the last answer goes: in place of the selection that the request was about, also when that was
// moved by other changes, or at the cursor as it is now
LispAiEdit LispAssistant::editNow(ScriptEditor *editor) const
{
    auto cursor = editor->codeEditor()->textCursor();
    const QString file = editor->codeEditor()->toPlainText();
    if (mCodeEdit.hasSelection()) {
        if (file == mCodeEdit.file) {
            return mCodeEdit;
        }
        const QString old = mCodeEdit.selection();
        int pos = file.indexOf(old);
        if (pos >= 0 && file.indexOf(old, pos + 1) < 0) {
            return LispAiEdit(file, pos, pos + old.size());
        }
    }
    return LispAiEdit(file, cursor.selectionStart(), cursor.selectionEnd());
}

// The issues of a check as a list in markdown, which follows its heading
QString LispAssistant::issueList(const QList<LispAiCheck::Issue> &issues)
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
        const QString local = LispAiLocal::used().name;
        QString model;
        if (!local.isEmpty()) {
            model = tr("The assistant uses the language model **%1** on this computer. [Change that](local:models).")
                    .arg(local);
        } else {
            model = tr("The assistant uses a language model, now the one at **%1**. That can be any OpenAI-compatible "
                       "server, such as llama-server of llama.cpp, Ollama or LM Studio; change it under settings (the "
                       "gear).").arg(LispAiClient::settingUrl().toHtmlEscaped());
            if (LispAiLocal::isSupported()) {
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

void LispAssistant::showModels()
{
    auto d = new LispAiModels(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
}

void LispAssistant::showSettings()
{
    QSettings s;
    QDialog d(this);
    d.setWindowTitle(tr("Lisp Assistant Settings"));

    auto url = new QLineEdit(s.value("lispAi/url", "http://127.0.0.1:8080").toString());
    url->setToolTip(tr("Address of an OpenAI-compatible server, such as llama-server (port 8080), Ollama "
                       "(http://127.0.0.1:11434) or LM Studio (http://127.0.0.1:1234)"));
    auto model = new QLineEdit(s.value("lispAi/model").toString());
    model->setPlaceholderText(tr("Not needed for llama-server"));
    auto key = new QLineEdit(s.value("lispAi/apiKey").toString());
    key->setEchoMode(QLineEdit::Password);
    key->setPlaceholderText(tr("Only for servers that need one"));
    key->setToolTip(tr("Stored in the settings of VESC Tool as plain text"));

    auto start = new QCheckBox(tr("Start llama-server when the address is on this computer"));
    start->setChecked(s.value("lispAi/startServer", false).toBool());
    auto server = new QLineEdit(s.value("lispAi/serverPath", "llama-server").toString());
    auto modelPath = new QLineEdit(s.value("lispAi/modelPath").toString());
    modelPath->setPlaceholderText(tr("GGUF file"));
    auto serverArgs = new QLineEdit(s.value("lispAi/serverArgs", "-c 8192").toString());
    serverArgs->setToolTip(tr("More arguments for llama-server, such as -ngl 99 to run the model on the GPU"));

    auto browse = [&d](QLineEdit *edit, const QString &filter) {
        auto row = new QHBoxLayout;
        auto button = new QPushButton("...");
        button->setMaximumWidth(40);
        connect(button, &QPushButton::clicked, &d, [&d, edit, filter]() {
            QString path = QFileDialog::getOpenFileName(&d, tr("Choose File"), QFileInfo(edit->text()).absolutePath(),
                                                        filter);
            if (!path.isEmpty()) {
                edit->setText(path);
            }
        });
        row->addWidget(edit);
        row->addWidget(button);
        return row;
    };

    auto temperature = new QDoubleSpinBox;
    temperature->setRange(0.0, 2.0);
    temperature->setSingleStep(0.1);
    temperature->setValue(s.value("lispAi/temperature", 0.2).toDouble());
    auto maxTokens = new QSpinBox;
    maxTokens->setRange(128, 32768);
    maxTokens->setValue(s.value("lispAi/maxTokens", 1500).toInt());
    auto context = new QSpinBox;
    context->setRange(0, 100000);
    context->setSingleStep(1000);
    context->setSuffix(tr(" characters"));
    context->setValue(s.value("lispAi/contextChars", 6000).toInt());
    context->setToolTip(tr("How much documentation and example code goes in a prompt. More helps the model, but "
                           "makes the answer start later and needs a larger context (-c) in the server."));
    auto fixes = new QSpinBox;
    fixes->setRange(0, 5);
    fixes->setValue(s.value("lispAi/fixAttempts", 2).toInt());
    fixes->setToolTip(tr("How many times the model is asked to fix code in which the check finds errors"));
    auto noThinking = new QCheckBox(tr("Ask models that think before answering not to"));
    noThinking->setChecked(s.value("lispAi/noThinking", true).toBool());
    noThinking->setToolTip(tr("Small models can think for thousands of words even about simple requests, which takes "
                              "minutes and often does not get to an answer."));

    auto testLabel = new QLabel;
    testLabel->setWordWrap(true);
    auto testButton = new QPushButton(tr("Test Connection"));
    auto net = new QNetworkAccessManager(&d);
    connect(testButton, &QPushButton::clicked, &d, [=]() {
        QString base = url->text().trimmed();
        while (base.endsWith('/')) {
            base.chop(1);
        }
        if (base.endsWith("/v1")) {
            base.chop(3);
        }
        QNetworkRequest req(QUrl(base + "/v1/models"));
        if (!key->text().trimmed().isEmpty()) {
            req.setRawHeader("Authorization", "Bearer " + key->text().trimmed().toUtf8());
        }
        testLabel->setText(tr("Connecting..."));
        auto reply = net->get(req);
        connect(reply, &QNetworkReply::finished, testLabel, [reply, testLabel]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) {
                testLabel->setText(tr("Failed: %1").arg(reply->errorString()));
                return;
            }
            QStringList names;
            for (const auto &m: QJsonDocument::fromJson(reply->readAll()).object()["data"].toArray()) {
                names.append(m.toObject()["id"].toString());
            }
            testLabel->setText(tr("Connected. Models: %1").arg(names.isEmpty() ? tr("none listed") : names.join(", ")));
        });
    });

    auto localLabel = new QLabel;
    localLabel->setWordWrap(true);
    auto localButton = new QPushButton(tr("Local Language Model..."));
    auto updateLocal = [localLabel]() {
        const QString name = LispAiLocal::used().name;
        localLabel->setText(name.isEmpty() ? tr("Not used") :
                                             tr("%1 is used, and not the server below").arg(name));
    };
    updateLocal();
    connect(LispAiLocal::instance(), &LispAiLocal::changed, localLabel, updateLocal);
    connect(localButton, &QPushButton::clicked, &d, [&d]() { LispAiModels(&d).exec(); });

    auto form = new QFormLayout;
    if (LispAiLocal::isSupported()) {
        form->addRow(localButton, localLabel);
    }
    form->addRow(tr("Server address"), url);
    form->addRow(tr("Model name"), model);
    form->addRow(tr("API key"), key);
    form->addRow(start);
    form->addRow(tr("llama-server program"), browse(server, tr("All files (*)")));
    form->addRow(tr("Model file"), browse(modelPath, tr("GGUF files (*.gguf);;All files (*)")));
    form->addRow(tr("llama-server arguments"), serverArgs);
    form->addRow(tr("Temperature"), temperature);
    form->addRow(tr("Longest answer (tokens)"), maxTokens);
    form->addRow(tr("Reference in prompts"), context);
    form->addRow(tr("Fix attempts"), fixes);
    form->addRow(noThinking);
    form->addRow(testButton, testLabel);

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto layout = new QVBoxLayout(&d);
    layout->addLayout(form);
    layout->addWidget(buttons);
    d.resize(600, d.sizeHint().height());

    if (d.exec() != QDialog::Accepted) {
        return;
    }

    bool serverChanged = s.value("lispAi/modelPath").toString() != modelPath->text().trimmed() ||
                         s.value("lispAi/serverArgs").toString() != serverArgs->text().trimmed() ||
                         s.value("lispAi/serverPath").toString() != server->text().trimmed() ||
                         s.value("lispAi/url").toString() != url->text().trimmed() ||
                         s.value("lispAi/startServer", false).toBool() != start->isChecked();

    s.setValue("lispAi/url", url->text().trimmed());
    s.setValue("lispAi/model", model->text().trimmed());
    s.setValue("lispAi/apiKey", key->text().trimmed());
    s.setValue("lispAi/startServer", start->isChecked());
    s.setValue("lispAi/serverPath", server->text().trimmed());
    s.setValue("lispAi/modelPath", modelPath->text().trimmed());
    s.setValue("lispAi/serverArgs", serverArgs->text().trimmed());
    s.setValue("lispAi/temperature", temperature->value());
    s.setValue("lispAi/maxTokens", maxTokens->value());
    s.setValue("lispAi/contextChars", context->value());
    s.setValue("lispAi/fixAttempts", fixes->value());
    s.setValue("lispAi/noThinking", noThinking->isChecked());

    // A server that VESC Tool started is started again with the new model or arguments, or not at all
    if (serverChanged) {
        if (mConv->isBusy()) {
            // The request that runs is to the server as it was
            mConv->stop();
            failed(mAnswer, tr("Stopped, as the server was changed in the settings."));
        }
        mConv->client()->stopServer();
    }
    render();
}
