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
#include <QMenu>
#include <QRegularExpression>

PageTerminal::PageTerminal(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageTerminal)
{
    ui->setupUi(this);

    ui->sendButton->setIcon(Utility::getIcon("icons/Send File-96.png"));
    ui->clearButton->setIcon(Utility::getIcon("icons/Delete-96.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = nullptr;

    auto addCommand = [this](const QString &command, const QString &description) {
        auto *button = new QPushButton(command, this);
        button->setFont(ui->terminalEdit->font());
        button->setToolTip(description);
        ui->quickCommands->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, command]() {
            sendCommand(command);
        });
    };

    addCommand("fault", tr("Show the current fault"));
    addCommand("faults", tr("Show stored faults and the conditions when they occurred"));
    addCommand("volt", tr("Show input and available supply voltages"));
    addCommand("hw_status", tr("Show hardware and firmware information"));
    addCommand("threads", tr("List running threads"));
    addCommand("help", tr("List commands supported by the device"));

    auto *more = new QPushButton(tr("More"), this);
    auto *menu = new QMenu(more);
    for (const QString &command : QStringList{"foc_state", "fw_info", "uptime", "mem", "crash_diag"}) {
        menu->addAction(command, this, [this, command]() {
            sendCommand(command);
        });
    }
    more->setMenu(menu);
    ui->quickCommands->addWidget(more);
    ui->quickCommands->addStretch();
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

void PageTerminal::showEvent(QShowEvent *event)
{
    QWidget::showEvent( event );
    ui->terminalEdit->setFocus();
}
