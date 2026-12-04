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

#include "ppmmap.h"
#include "ui_ppmmap.h"
#include "helpdialog.h"
#include "utility.h"
#include <QMessageBox>

PpmMap::PpmMap(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PpmMap)
{
    ui->setupUi(this);

    ui->helpButton->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->resetButton->setIcon(Utility::getIcon("icons/Restart-96.png"));
    ui->applyButton->setIcon(Utility::getIcon("icons/Ok-96.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = 0;
    mResetDone = true;

    ui->plot->setChannel(tr("Pulse width"), "ms", 2, 0.5, 2.5);
    on_dualBox_toggled(ui->dualBox->isChecked());
    updateStatus();
}

PpmMap::~PpmMap()
{
    delete ui;
}

VescInterface *PpmMap::vesc() const
{
    return mVesc;
}

void PpmMap::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        connect(mVesc->commands(), SIGNAL(decodedPpmReceived(double,double)),
                this, SLOT(decodedPpmReceived(double,double)));
    }
}

void PpmMap::decodedPpmReceived(double value, double last_len)
{
    double min_now = mVesc->appConfig()->getParamDouble("app_ppm_conf.pulse_start");
    double max_now = mVesc->appConfig()->getParamDouble("app_ppm_conf.pulse_end");
    double center_now = mVesc->appConfig()->getParamDouble("app_ppm_conf.pulse_center");

    double p = 0.0;
    double p2 = 0.0;

    if (ui->dualBox->isChecked()) {
        if (last_len < center_now) {
            p = Utility::map(last_len, min_now, center_now, -100.0, 0.0);
        } else {
            p = Utility::map(last_len, center_now, max_now, 0.0, 100.0);
        }

        p2 = value * 100.0;
    } else {
        p = Utility::map(last_len, min_now, max_now, 0.0, 100.0);
        p2 = (value + 1.0) * 50.0;
    }

    ui->plot->setNote(tr("VESC Tool %1 %").arg(p, 0, 'f', 1));
    ui->plot->setValues(last_len, p2);

    // The firmware reports 0 until it has received a pulse
    if (last_len < 1e-3) {
        return;
    }

    if (mResetDone) {
        mResetDone = false;
        ui->minBox->setValue(last_len);
        ui->maxBox->setValue(last_len);
    } else {
        if (last_len < ui->minBox->value()) {
            ui->minBox->setValue(last_len);
        }

        if (last_len > ui->maxBox->value()) {
            ui->maxBox->setValue(last_len);
        }
    }

    double range = ui->maxBox->value() - ui->minBox->value();
    double pos = last_len - ui->minBox->value();

    if (pos > (range / 4.0) && pos < ((3.0 * range) / 4.0)) {
        ui->centerBox->setValue(last_len);
    } else {
        ui->centerBox->setValue(range / 2.0 + ui->minBox->value());
    }

    ui->plot->setRange(ui->minBox->value(), ui->maxBox->value(), ui->centerBox->value());
    updateStatus();
}

// In a narrow place the status gets a line of its own
void PpmMap::setNarrow()
{
    ui->verticalLayout->insertWidget(1, ui->hintLabel);
    ui->horizontalLayout->insertStretch(1);
}

void PpmMap::on_helpButton_clicked()
{
    if (mVesc) {
        HelpDialog::showHelp(this, mVesc->infoConfig(), "app_ppm_mapping_help");
    }
}

void PpmMap::on_resetButton_clicked()
{
    mResetDone = true;
    ui->minBox->setValue(0.0);
    ui->maxBox->setValue(0.0);
    ui->plot->setRange(0.0, 0.0);
    updateStatus();
}

void PpmMap::on_applyButton_clicked()
{
    if (mVesc) {
        if ((ui->maxBox->value() - ui->minBox->value()) > 0.4) {
            mVesc->appConfig()->updateParamDouble("app_ppm_conf.pulse_start", ui->minBox->value());
            mVesc->appConfig()->updateParamDouble("app_ppm_conf.pulse_end", ui->maxBox->value());
            mVesc->appConfig()->updateParamDouble("app_ppm_conf.pulse_center", ui->centerBox->value());
            mVesc->emitStatusMessage(tr("Start, End and Center Pulselengths Applied"), true);
        } else {
            mVesc->emitStatusMessage(tr("Applying Pulselengths Failed"), false);
            QMessageBox::warning(this,
                                 tr("Apply Pulselengths"),
                                 tr("Please activate RT app data and measure the pulselengths first."));
        }
    }
}

void PpmMap::on_dualBox_toggled(bool checked)
{
    ui->plot->setCentered(checked);
}

void PpmMap::updateStatus()
{
    bool valid = (ui->maxBox->value() - ui->minBox->value()) > 0.4;
    ui->hintLabel->setText(QString("<span style=\"color:%1\">\u25CF</span>&nbsp; %2").
                           arg(Utility::getAppHexColor(valid ? "green" : "lightAccent"),
                               valid ? tr("Let it return to the center, then apply") :
                                       tr("Move the throttle to both ends of its travel")));
}
