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

#include "detectfocencoder.h"
#include "ui_detectfocencoder.h"
#include "helpdialog.h"
#include <QMessageBox>
#include "utility.h"

DetectFocEncoder::DetectFocEncoder(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::DetectFocEncoder)
{
    ui->setupUi(this);

    ui->helpButton->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->startButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->applyButton->setIcon(Utility::getIcon("icons/apply.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = 0;
}

DetectFocEncoder::~DetectFocEncoder()
{
    delete ui;
}

void DetectFocEncoder::on_helpButton_clicked()
{
    if (mVesc) {
        HelpDialog::showHelp(this, mVesc->infoConfig(), "help_foc_encoder_detect");
    }
}

void DetectFocEncoder::on_startButton_clicked()
{
    if (mVesc) {
        QMessageBox::StandardButton reply;
        reply = QMessageBox::warning(this,
                                     tr("Detect FOC Encoder Parameters"),
                                     tr("This is going to turn the motor slowly. Make "
                                        "sure that nothing is in the way."),
                                     QMessageBox::Ok | QMessageBox::Cancel);

        if (reply == QMessageBox::Ok) {
            mVesc->commands()->measureEncoder(ui->currentBox->value());
        }
    }
}

void DetectFocEncoder::on_applyButton_clicked()
{
    if (mVesc) {
        mVesc->mcConfig()->updateParamDouble("foc_encoder_offset", ui->offsetBox->value());
        mVesc->mcConfig()->updateParamDouble("foc_encoder_ratio", ui->ratioBox->value());
        mVesc->mcConfig()->updateParamBool("foc_encoder_inverted", ui->invertedBox->currentIndex() != 0);
        mVesc->emitStatusMessage(tr("Encoder Parameters Applied"), true);
        Utility::setStyleProperty(ui->applyStep, "ok", true);
        Utility::setStyleProperty(ui->applyButton, "primary", false);
        Utility::setStyleProperty(ui->applyStep, "next", false);
    }
}

VescInterface *DetectFocEncoder::vesc() const
{
    return mVesc;
}

void DetectFocEncoder::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        connect(mVesc->commands(), SIGNAL(encoderParamReceived(ENCODER_DETECT_RES)),
                this, SLOT(encoderParamReceived(ENCODER_DETECT_RES)));
    }
}

void DetectFocEncoder::encoderParamReceived(ENCODER_DETECT_RES res)
{
    // The tiles show whether the last detection worked, and Apply is the next step after a good one
    bool ok = res.offset <= 1000.0;
    for (auto *t: {ui->offsetTile, ui->ratioTile}) {
        Utility::setStyleProperty(t, "ok", ok);
        Utility::setStyleProperty(t, "failed", !ok);
    }
    Utility::setStyleProperty(ui->detectStep, "ok", ok);
    Utility::setStyleProperty(ui->detectStep, "failed", !ok);
    Utility::setStyleProperty(ui->applyStep, "ok", false);
    Utility::setStyleProperty(ui->applyButton, "primary", ok);
    Utility::setStyleProperty(ui->applyStep, "next", ok);

    if (res.offset > 1001.5) {
        mVesc->emitStatusMessage(tr("Encoder detection failed"), false);
        QMessageBox::critical(this, "Error", "Encoder detection was stopped or failed. Check that the motor can turn freely and that the encoder turns with it.");
    } else if (res.offset > 1000.0) {
        mVesc->emitStatusMessage(tr("Encoder not enabled in firmware"), false);
        QMessageBox::critical(this, "Error", "Encoder support is not enabled. Enable it in the general settings.");
    } else {
        mVesc->emitStatusMessage(tr("Encoder Result Received"), true);
        ui->offsetBox->setValue(res.offset);
        ui->ratioBox->setValue(res.ratio);
        ui->invertedBox->setCurrentIndex(res.inverted ? 1 : 0);
    }
}
