/*
    Copyright 2016 - 2021 Benjamin Vedder	benjamin@vedder.se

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

#include "adcmap.h"
#include "ui_adcmap.h"
#include "helpdialog.h"
#include "utility.h"
#include <QMessageBox>

AdcMap::AdcMap(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::AdcMap)
{
    ui->setupUi(this);

    ui->helpButton->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->resetButton->setIcon(Utility::getIcon("icons/Restart-96.png"));
    ui->applyButton->setIcon(Utility::getIcon("icons/Ok-96.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = 0;
    mResetDone = true;

    ui->plotCh1->setChannel(tr("ADC 1"), "V", 2, 0.0, 3.3);
    ui->plotCh2->setChannel(tr("ADC 2"), "V", 2, 0.0, 3.3);
    on_dualBox_toggled(ui->dualBox->isChecked());
    updateStatus();
}

AdcMap::~AdcMap()
{
    delete ui;
}

VescInterface *AdcMap::vesc() const
{
    return mVesc;
}

void AdcMap::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        connect(mVesc->commands(), SIGNAL(decodedAdcReceived(double,double,double,double)),
                this, SLOT(decodedAdcReceived(double,double,double,double)));
    }
}

void AdcMap::decodedAdcReceived(double value, double voltage, double value2, double voltage2)
{
    if (mResetDone) {
        mResetDone = false;
        ui->minCh1Box->setValue(voltage);
        ui->maxCh1Box->setValue(voltage);
        ui->minCh2Box->setValue(voltage2);
        ui->maxCh2Box->setValue(voltage2);
    } else {
        if (voltage < ui->minCh1Box->value()) {
            ui->minCh1Box->setValue(voltage);
        }

        if (voltage > ui->maxCh1Box->value()) {
            ui->maxCh1Box->setValue(voltage);
        }

        if (voltage2 < ui->minCh2Box->value()) {
            ui->minCh2Box->setValue(voltage2);
        }

        if (voltage2 > ui->maxCh2Box->value()) {
            ui->maxCh2Box->setValue(voltage2);
        }
    }

    double range = ui->maxCh1Box->value() - ui->minCh1Box->value();
    double pos = voltage - ui->minCh1Box->value();

    if (pos > (range / 4.0) && pos < ((3.0 * range) / 4.0)) {
        ui->centerCh1Box->setValue(voltage);
    } else {
        ui->centerCh1Box->setValue(range / 2.0 + ui->minCh1Box->value());
    }

    ui->plotCh1->setValues(voltage, ui->dualBox->isChecked() ? (value - 0.5) * 200.0 : value * 100.0);
    ui->plotCh1->setRange(ui->minCh1Box->value(), ui->maxCh1Box->value(), ui->centerCh1Box->value());
    ui->plotCh2->setValues(voltage2, value2 * 100.0);
    ui->plotCh2->setRange(ui->minCh2Box->value(), ui->maxCh2Box->value());
    updateStatus();
}

// In a narrow place the status gets a line of its own and each plot goes under the fields of its input at the
// full width
void AdcMap::setNarrow()
{
    ui->verticalLayout->insertWidget(1, ui->hintLabel);
    ui->horizontalLayout_2->insertStretch(1);
    ui->gridLayout->addWidget(ui->plotCh1, 1, 0, 1, 4);
    ui->gridLayout->addWidget(ui->minCh2BoxFrame, 2, 0);
    ui->gridLayout->addWidget(ui->maxCh2BoxFrame, 2, 1);
    ui->gridLayout->addWidget(ui->plotCh2, 3, 0, 1, 4);
    ui->gridLayout->setColumnStretch(3, 0);
}

void AdcMap::on_helpButton_clicked()
{
    if (mVesc) {
        HelpDialog::showHelp(this, mVesc->infoConfig(), "app_adc_mapping_help");
    }
}

void AdcMap::on_resetButton_clicked()
{
    mResetDone = true;
    ui->minCh1Box->setValue(0.0);
    ui->maxCh1Box->setValue(0.0);
    ui->minCh2Box->setValue(0.0);
    ui->maxCh2Box->setValue(0.0);
    ui->plotCh1->setRange(0.0, 0.0);
    ui->plotCh2->setRange(0.0, 0.0);
    updateStatus();
}

void AdcMap::on_applyButton_clicked()
{
    if (mVesc) {
        if ((ui->maxCh1Box->value() - ui->minCh1Box->value()) > 0.3) {
            mVesc->appConfig()->updateParamDouble("app_adc_conf.voltage_start", ui->minCh1Box->value());
            mVesc->appConfig()->updateParamDouble("app_adc_conf.voltage_end", ui->maxCh1Box->value());
            mVesc->appConfig()->updateParamDouble("app_adc_conf.voltage_center", ui->centerCh1Box->value());
            if ((ui->maxCh2Box->value() - ui->minCh2Box->value()) > 0.3) {
                mVesc->appConfig()->updateParamDouble("app_adc_conf.voltage2_start", ui->minCh2Box->value());
                mVesc->appConfig()->updateParamDouble("app_adc_conf.voltage2_end", ui->maxCh2Box->value());
            }
            mVesc->emitStatusMessage(tr("Start, End and Center ADC Voltages Applied"), true);
        } else {
            mVesc->emitStatusMessage(tr("Applying Pulselengths Failed"), false);
            QMessageBox::warning(this,
                                 tr("Apply Voltages"),
                                 tr("Please activate RT app data and measure the ADC voltages first."));
        }
    }
}

void AdcMap::on_dualBox_toggled(bool checked)
{
    ui->plotCh1->setCentered(checked);
}

void AdcMap::updateStatus()
{
    bool valid = (ui->maxCh1Box->value() - ui->minCh1Box->value()) > 0.3;
    ui->hintLabel->setText(QString("<span style=\"color:%1\">\u25CF</span>&nbsp; %2").
                           arg(Utility::getAppHexColor(valid ? "green" : "lightAccent"),
                               valid ? tr("Release the throttle, then apply") :
                                       tr("Move the throttle and brake through their full travel")));
}
