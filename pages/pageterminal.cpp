/*
    Copyright 2016 - 2017 Benjamin Vedder	benjamin@vedder.se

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

#include "pageterminal.h"
#include "ui_pageterminal.h"
#include "utility.h"
#include <QRegularExpression>
#include <QShortcut>

PageTerminal::PageTerminal(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageTerminal)
{
    ui->setupUi(this);

    ui->findButton->setIcon(Utility::getIcon("icons/search.png"));
    ui->sendButton->setIcon(Utility::getIcon("icons/Send File-96.png"));
    ui->clearButton->setIcon(Utility::getIcon("icons/Delete-96.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = nullptr;

    for (const QString &command : QStringList{"faults", "threads", "help", "hw_status"}) {
        auto *button = new QPushButton(command, this);
        button->setFont(ui->terminalEdit->font());
        ui->quickCommands->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, command]() {
            sendCommand(command);
        });
    }

    ui->terminalFind->hide();
    connect(ui->findButton, &QPushButton::toggled, this, [this](bool visible) {
        ui->findButton->setText(visible ? tr("Close") : tr("Find"));
        ui->findButton->setIcon(Utility::getIcon(visible ? "icons/cross.png" : "icons/search.png"));
        ui->terminalFind->setVisible(visible);
        if (visible) {
            ui->terminalFind->setFocus();
            ui->terminalFind->selectAll();
        } else {
            ui->terminalEdit->setFocus();
        }
    });
    new QShortcut(QKeySequence::Find, this, [this]() {
        ui->findButton->click();
    }, Qt::WidgetWithChildrenShortcut);
    connect(ui->terminalFind, &QLineEdit::returnPressed, this, [this]() {
        findOutput(false);
    });
    auto *previous = new QShortcut(ui->terminalFind);
    previous->setKeys({Qt::SHIFT | Qt::Key_Return, Qt::SHIFT | Qt::Key_Enter});
    previous->setContext(Qt::WidgetShortcut);
    connect(previous, &QShortcut::activated, this, [this]() {
        findOutput(true);
    });
}

PageTerminal::~PageTerminal()
{
    delete ui;
}

void PageTerminal::clearTerminal()
{
    ui->terminalBrowser->clear();
    ui->terminalEdit->setFocus();
}

VescInterface *PageTerminal::vesc() const
{
    return mVesc;
}

void PageTerminal::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        connect(mVesc->commands(), SIGNAL(printReceived(QString)),
                this, SLOT(printReceived(QString)));
    }
}

void PageTerminal::printReceived(QString str)
{
    // The echo of a command is drawn in the info colour and fault codes in the bad colour
    QStringList lines;
    for (auto line: str.split("\n")) {
        QString html = line.toHtmlEscaped().replace(" ", "&nbsp;");
        if (line.startsWith("-> ")) {
            html = "<font color=\"" + Utility::getAppHexColor("infoText") + "\">" + html + "</font>";
        } else {
            html.replace(QRegularExpression("(FAULT_CODE_\\w+)"),
                         "<font color=\"" + Utility::getAppHexColor("dangerText") + "\">\\1</font>");
        }
        lines.append(html);
    }
    ui->terminalBrowser->queueConsoleText(lines.join("<br>") + "<br>", true);
}

void PageTerminal::on_sendButton_clicked()
{
    if (sendCommand(ui->terminalEdit->text())) {
        ui->terminalEdit->clear();
    }
}

bool PageTerminal::sendCommand(const QString &command)
{
    ui->terminalEdit->setFocus();
    if (command.trimmed().isEmpty()) {
        return false;
    }

    if (!mVesc || !mVesc->isPortConnected()) {
        ui->terminalBrowser->append(tr("Device not connected"));
        return false;
    }

    ui->terminalEdit->addToHistory(command);
    mVesc->commands()->sendTerminalCmd(command);
    return true;
}

void PageTerminal::findOutput(bool backward)
{
    const QString text = ui->terminalFind->text();
    if (text.isEmpty()) {
        return;
    }

    auto *browser = ui->terminalBrowser;
    auto *doc = browser->document();
    const auto flags = backward ? QTextDocument::FindBackward : QTextDocument::FindFlags();
    QTextCursor match = doc->find(text, browser->textCursor(), flags);
    if (match.isNull()) {
        match = doc->find(text, backward ? doc->characterCount() - 1 : 0, flags);
    }
    if (!match.isNull()) {
        browser->setTextCursor(match);
    } else if (mVesc) {
        mVesc->emitStatusMessage(tr("No matches in terminal output"), false);
    }
}

void PageTerminal::showEvent(QShowEvent *event)
{
    QWidget::showEvent( event );
    ui->terminalEdit->setFocus();
}
