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
#include "helplog.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QUrl>
#include <QVBoxLayout>

HelpReport::HelpReport(const QJsonObject &report, QWidget *parent) : QDialog(parent), mReport(report)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Feedback"));

    const QJsonObject page = report.value("page").toObject();
    const QString question = report.value("question").toString();
    const bool isMissing = report.contains("missing");
    auto title = new QLabel(isMissing ? tr("I cannot find what I'm looking for") :
                            question.isEmpty() ? page.value("title").toString() : question);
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
        connect(edit, &QPlainTextEdit::textChanged, this, [this]() { mSave->setEnabled(!written().isEmpty()); });
        return edit;
    };
    mSave = new QPushButton(tr("Save"));
    mSave->setEnabled(false);
    mCancel = new QPushButton(tr("Cancel"));
    mCancel->setAutoDefault(false);
    mExport = new QPushButton(tr("Export as Text..."));
    mExport->setToolTip(tr("Export the feedback that was saved before, to pass it on"));
    mExport->setAutoDefault(false);
    int questions = 0, reports = 0;
    HelpLog::count(&questions, &reports);
    mExport->setVisible(reports > 0);
    mIncorrect = newEdit(isMissing ? tr("What you want to know, or what the feature should do and what you need it for") :
                                     tr("A mistake and how you know, something that is missing, or an idea"));
    mCorrect = newEdit(tr("Optional"));

    mForm = new QWidget;
    auto form = new QVBoxLayout(mForm);
    form->setContentsMargins(0, 6, 0, 0);
    if (isMissing) {
        auto documentation = new QRadioButton(tr("Something in the documentation"));
        documentation->setChecked(true);
        mFeature = new QRadioButton(tr("A new feature in VESC Tool or the firmware"));
        form->addWidget(new QLabel(tr("What are you looking for?")));
        form->addWidget(documentation);
        form->addWidget(mFeature);
        form->addSpacing(6);
    }
    form->addWidget(new QLabel(isMissing ? tr("Describe it") : tr("What is wrong or could be better?")));
    form->addWidget(mIncorrect, 1);
    auto correct = new QLabel(tr("What should it say?"));
    form->addWidget(correct);
    form->addWidget(mCorrect, 1);
    correct->setVisible(!isMissing);
    mCorrect->setVisible(!isMissing);

    // The page has its own form on the website, and the search finds it by its title
    QString address = "https://vesc-project.com/docs/";
    const QString pageTitle = page.value("title").toString();
    if (pageTitle.isEmpty()) {
        address += "#report";
    } else {
        address += "search/?q=" + QString::fromLatin1(QUrl::toPercentEncoding(pageTitle));
    }
    mStatus = newLabel(tr("This is saved on this computer and not sent to anyone. To send it to us, use the form "
                          "<a href=\"%1\">on the website</a>. It can also be exported as a text file to pass it on.").
                       arg(address));
    mStatus->setTextFormat(Qt::RichText);
    mStatus->setOpenExternalLinks(true);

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
    resize(480, qMax(isMissing ? 0 : 420, layout->totalMinimumHeightForWidth(480)));

    connect(mSave, &QPushButton::clicked, this, &HelpReport::save);
    connect(mCancel, &QPushButton::clicked, this, &HelpReport::reject);
    connect(mExport, &QPushButton::clicked, this, [this]() {
        QString message;
        HelpLog::exportText(this, &message);
        if (!message.isEmpty()) {
            mStatus->setText(message);
        }
    });

    mIncorrect->setPlainText(report.value("missing").toString());
    mIncorrect->moveCursor(QTextCursor::End);
}

QString HelpReport::written() const
{
    return (mIncorrect->toPlainText() + mCorrect->toPlainText()).trimmed();
}

void HelpReport::save()
{
    if (mReport.contains("missing")) {
        mReport.insert("missing", written());
        mReport.insert("feature", mFeature->isChecked());
    } else {
        mReport.insert("incorrect", mIncorrect->toPlainText().trimmed());
        mReport.insert("correct", mCorrect->toPlainText().trimmed());
    }
    if (!HelpLog::addReport(mReport)) {
        QMessageBox::warning(this, windowTitle(), tr("The feedback could not be saved."));
        return;
    }

    mSaved = true;
    int questions = 0, reports = 0;
    HelpLog::count(&questions, &reports);
    QString text = tr("Saved on this computer.");
    if (reports > 1) {
        text += " " + tr("There are %1 entries now.").arg(reports);
    }
    text += " " + tr("To pass it on, export it as a text file, now or the next time that you open Feedback.");
    if (questions > 0) {
        text += " " + tr("The file also has the questions to the help that are in the log.");
    }
    mStatus->setTextFormat(Qt::PlainText);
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
    // The search that is there from the start is not lost
    const QString text = written();
    if (!mSaved && !text.isEmpty() && text != mReport.value("missing").toString() &&
            QMessageBox::question(this, windowTitle(), tr("Close without saving what you wrote?")) != QMessageBox::Yes) {
        return;
    }
    QDialog::reject();
}
