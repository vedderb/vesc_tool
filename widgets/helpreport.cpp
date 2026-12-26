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

#include "helpreport.h"
#include "llm/llmhelplog.h"
#include "llm/llmmodels.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

HelpReport::HelpReport(const QJsonObject &report, QWidget *parent) : QDialog(parent), mReport(report)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Feedback"));

    const QJsonObject page = report.value("page").toObject();
    const QString question = report.value("question").toString();
    auto title = new QLabel(question.isEmpty() ? page.value("title").toString() : question);
    title->setTextFormat(Qt::PlainText);
    title->setProperty("dialogTitle", true);
    title->setWordWrap(true);

    auto newLabel = [](const QString &text) {
        auto label = new QLabel(text);
        label->setTextFormat(Qt::PlainText);
        label->setProperty("muted", true);
        label->setWordWrap(true);
        label->setVisible(!text.isEmpty());
        return label;
    };
    // A long text is only shortened here
    auto shorten = [](const QString &text) {
        const QString line = text.simplified();
        return line.size() > 300 ? line.left(300).trimmed() + "..." : line;
    };
    const QString selected = shorten(report.value("selected").toString());
    auto place = newLabel(question.isEmpty() ? page.value("place").toString() : tr("Answer of the language model"));
    auto quote = newLabel(selected.isEmpty() ? QString() : "\"" + selected + "\"");

    auto newEdit = [this](const QString &placeholder) {
        auto edit = new QPlainTextEdit;
        edit->setPlaceholderText(placeholder);
        edit->setTabChangesFocus(true);
        edit->setMinimumHeight(edit->fontMetrics().lineSpacing() * 5);
        connect(edit, &QPlainTextEdit::textChanged, this, [this]() { mSave->setEnabled(!isEmpty()); });
        return edit;
    };
    mSave = new QPushButton(tr("Save"));
    mSave->setEnabled(false);
    mCancel = new QPushButton(tr("Cancel"));
    mCancel->setAutoDefault(false);
    mExport = new QPushButton(tr("Export as Text..."));
    mExport->setAutoDefault(false);
    mExport->hide();
    mIncorrect = newEdit(tr("A mistake and how you know, something that is missing, or an idea"));
    mCorrect = newEdit(tr("Optional"));

    mForm = new QWidget;
    auto form = new QVBoxLayout(mForm);
    form->setContentsMargins(0, 6, 0, 0);
    form->addWidget(new QLabel(tr("What is wrong or could be better?")));
    form->addWidget(mIncorrect, 1);
    form->addWidget(new QLabel(tr("What should it say?")));
    form->addWidget(mCorrect, 1);
    mStatus = newLabel(tr("This is saved on this computer and not sent to anyone. It can be exported as a text file to "
                          "pass it on."));

    auto buttons = new QHBoxLayout;
    buttons->addWidget(mExport);
    buttons->addStretch();
    buttons->addWidget(mCancel);
    buttons->addWidget(mSave);

    auto layout = new QVBoxLayout(this);
    layout->addWidget(title);
    layout->addWidget(place);
    layout->addWidget(quote);
    layout->addWidget(mForm, 1);
    layout->addWidget(mStatus);
    layout->addLayout(buttons);
    resize(480, qMax(420, layout->totalMinimumHeightForWidth(480)));

    connect(mSave, &QPushButton::clicked, this, &HelpReport::save);
    connect(mCancel, &QPushButton::clicked, this, &HelpReport::reject);
    connect(mExport, &QPushButton::clicked, this, [this]() {
        QString message;
        LlmModels::exportHelp(this, &message);
        if (!message.isEmpty()) {
            mStatus->setText(message);
        }
    });
}

bool HelpReport::isEmpty() const
{
    return (mIncorrect->toPlainText() + mCorrect->toPlainText()).trimmed().isEmpty();
}

void HelpReport::save()
{
    mReport.insert("incorrect", mIncorrect->toPlainText().trimmed());
    mReport.insert("correct", mCorrect->toPlainText().trimmed());
    if (!LlmHelpLog::addReport(mReport)) {
        QMessageBox::warning(this, windowTitle(), tr("The feedback could not be saved."));
        return;
    }

    mSaved = true;
    int questions = 0, reports = 0;
    LlmHelpLog::count(&questions, &reports);
    QString text = tr("Saved on this computer.");
    if (reports > 1) {
        text += " " + tr("There are %1 entries now.").arg(reports);
    }
    text += " " + tr("To pass it on, export it as a text file, now or later from the Log tab of the Language Model "
                     "window.");
    if (questions > 0) {
        text += " " + tr("The file also has the questions to the help that are in the log.");
    }
    mStatus->setText(text);
    mForm->hide();
    mSave->hide();
    mExport->show();
    mCancel->setText(tr("Close"));
    mCancel->setFocus();
    layout()->activate();
    resize(width(), layout()->totalHeightForWidth(width()));
}

// Also for Esc and the close button of the window
void HelpReport::reject()
{
    if (!mSaved && !isEmpty() &&
            QMessageBox::question(this, windowTitle(), tr("Close without saving what you wrote?")) != QMessageBox::Yes) {
        return;
    }
    QDialog::reject();
}
