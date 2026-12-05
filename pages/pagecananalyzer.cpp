/*
    Copyright 2020 Benjamin Vedder	benjamin@vedder.se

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

#include "pagecananalyzer.h"
#include "ui_pagecananalyzer.h"
#include "utility.h"
#include <QMessageBox>

PageCanAnalyzer::PageCanAnalyzer(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageCanAnalyzer)
{
    ui->setupUi(this);

    ui->clearRxButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->sendButton->setIcon(Utility::getIcon("icons/Send File-96.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    ui->msgTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->canBaudNoteIcon->setPixmap(QIcon(Utility::getIcon("icons/About-96.png")).pixmap(16, 16));
    mVesc = nullptr;
}

PageCanAnalyzer::~PageCanAnalyzer()
{
    delete ui;
}

// On a small window the data bytes of the frame to send go on a row of their own
void PageCanAnalyzer::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::StyleChange) {
        bool compact = window()->property("compact").toBool();
        auto put = [this](QWidget *w, int row, int column, int span) {
            ui->gridLayout->removeWidget(w);
            ui->gridLayout->addWidget(w, row, column, 1, span);
        };

        const QList<QWidget*> labels = {ui->label_3, ui->label_4, ui->label_5, ui->label_6,
                                        ui->label_7, ui->label_8, ui->label_9, ui->label_10};
        const QList<QWidget*> boxes = {ui->sendD0Box, ui->sendD1Box, ui->sendD2Box, ui->sendD3Box,
                                       ui->sendD4Box, ui->sendD5Box, ui->sendD6Box, ui->sendD7Box};
        for (int i = 0;i < 8;i++) {
            put(labels.at(i), compact ? 2 : 0, compact ? i : i + 2, 1);
            put(boxes.at(i), compact ? 3 : 1, compact ? i : i + 2, 1);
        }
        put(ui->label_2, 0, 1, compact ? 6 : 1);
        put(ui->sendIdEdit, 1, 1, compact ? 6 : 1);
        put(ui->sendButton, 1, compact ? 7 : 10, 1);
        ui->horizontalLayout_3->setStretch(0, compact ? 0 : 1);
    }

    QWidget::changeEvent(event);
}

VescInterface *PageCanAnalyzer::vesc() const
{
    return mVesc;
}

void PageCanAnalyzer::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        reloadParams();
        connect(mVesc->commands(), SIGNAL(canFrameRx(QByteArray,quint32,bool)),
                this, SLOT(canFrameRx(QByteArray,quint32,bool)));
        connect(mVesc->commands(), SIGNAL(canFrameRx(QByteArray,quint32,bool)),
                ui->dbcEditor, SLOT(canFrameRx(QByteArray,quint32,bool)));
        connect(ui->dbcEditor, SIGNAL(canFrameTx(QByteArray,quint32,bool)),
                mVesc->commands(), SLOT(forwardCanFrame(QByteArray,quint32,bool)));
    }
}

void PageCanAnalyzer::openDbc(QString fileName)
{
    ui->tabWidget->setCurrentWidget(ui->dbcEditor);
    ui->dbcEditor->open(fileName);
}

void PageCanAnalyzer::reloadParams()
{
    if (mVesc) {
        ui->paramTable->clearParams();
        ui->paramTable->addParamRow(mVesc->appConfig(), "can_mode");
        ui->paramTable->addParamRow(mVesc->appConfig(), "can_baud_rate");
    }
}

void PageCanAnalyzer::canFrameRx(QByteArray data, quint32 id, bool isExtended)
{
    while (ui->msgTable->rowCount() > 3999) {
        ui->msgTable->removeRow(0);
    }

    ui->msgTable->setRowCount(ui->msgTable->rowCount() + 1);

    ui->msgTable->setItem(ui->msgTable->rowCount() - 1, 0,
                          new QTableWidgetItem(QString(isExtended ? "Yes" : "No")));
    ui->msgTable->setItem(ui->msgTable->rowCount() - 1, 1,
                          new QTableWidgetItem(QString("0x%1").
                                               arg(id, 8, 16, QLatin1Char('0'))));
    ui->msgTable->setItem(ui->msgTable->rowCount() - 1, 2,
                          new QTableWidgetItem(QString("%1").arg(data.size())));

    for (int i = 0;i < data.size();i++) {
        ui->msgTable->setItem(ui->msgTable->rowCount() - 1, i + 3,
                              new QTableWidgetItem(QString("0x%1").
                                                   arg(quint8(data.at(i)),
                                                       2, 16, QLatin1Char('0'))));
    }

    if (ui->autoScrollBox->isChecked()) {
        ui->msgTable->scrollToBottom();
    }
}

void PageCanAnalyzer::on_sendButton_clicked()
{
    if (mVesc) {
        VByteArray vb;
        QVector<int> bytes;

        bytes.append(ui->sendD0Box->value());
        bytes.append(ui->sendD1Box->value());
        bytes.append(ui->sendD2Box->value());
        bytes.append(ui->sendD3Box->value());
        bytes.append(ui->sendD4Box->value());
        bytes.append(ui->sendD5Box->value());
        bytes.append(ui->sendD6Box->value());
        bytes.append(ui->sendD7Box->value());

        for (auto i: bytes) {
            if (i >= 0) {
                vb.vbAppendUint8(quint8(i));
            } else {
                break;
            }
        }

        QString idTxt = ui->sendIdEdit->text().toLower().replace(" ", "");
        quint32 id = 0;
        bool ok = false;

        if (idTxt.startsWith("0x")) {
            idTxt.remove(0, 2);
            id = idTxt.toUInt(&ok, 16);
        } else {
            id = idTxt.toUInt(&ok, 10);
        }

        if (ok) {
            mVesc->commands()->forwardCanFrame(vb, id, ui->sendExtBox->currentIndex() == 1);
        } else {
            mVesc->emitMessageDialog("Send CAN",
                                     "Unable to parse ID. ID must be a decimal number, or "
                                     "a hexadecimal number starting with 0x",
                                     false);
        }
    }
}

void PageCanAnalyzer::on_clearRxButton_clicked()
{
    ui->msgTable->setRowCount(0);
}

void PageCanAnalyzer::on_updateCanBaudButton_clicked()
{
    if (mVesc) {
        QMessageBox::StandardButton reply;
        reply = QMessageBox::information(this,
                                         tr("Update CAN Baudrate"),
                                         tr("This is going to update the CAN-bus baudrate on all connected "
                                            "VESC-based devices. This is only supported in firmware 6.06 or "
                                            "later. If the update fails the CAN-bus might become unusable until "
                                            "it is reconfigured manually. Do you want to continue?"),
                                         QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

        if (reply == QMessageBox::Yes) {
            ui->updateCanBaudButton->setEnabled(false);
            Utility::canUpdateBaudAllBlocking(mVesc, ui->canBaudBox->currentText().toInt());
            ui->updateCanBaudButton->setEnabled(true);

            QTimer::singleShot(1000, [this]() {
                if (mVesc->getLastFwRxParams().hwType == HW_TYPE_VESC) {
                    mVesc->commands()->getAppConf();
                } else {
                    mVesc->commands()->customConfigGet(0, false);
                }
            });
        }
    }
}

