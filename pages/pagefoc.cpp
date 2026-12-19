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

#include "pagefoc.h"
#include "hfilab.h"
#include "ui_pagefoc.h"
#include <QMessageBox>

PageFoc::PageFoc(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageFoc)
{
    ui->setupUi(this);
    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = nullptr;
}

PageFoc::~PageFoc()
{
    delete ui;
}

VescInterface *PageFoc::vesc() const
{
    return mVesc;
}

void PageFoc::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        ui->detectFoc->setVesc(mVesc);
        ui->detectFocHall->setVesc(mVesc);
        ui->detectFocEncoder->setVesc(mVesc);
        auto runner = mVesc->hfiLabRunner();
        ui->hfiLab->setVesc(mVesc, runner);
        ui->fluxLab->setVesc(mVesc, runner, HfiLab::OpFlux);
        reloadParams();
    }
}

void PageFoc::reloadParams()
{
    if (mVesc) {
        ui->generalTab->clearParams();
        ui->sensorlessTab->clearParams();
        ui->hallTab->clearParams();
        ui->encoderTab->clearParams();
        ui->vssTab->clearParams();
        ui->filterTab->clearParams();
        ui->offsetTab->clearParams();
        ui->fwTab->clearParams();
        ui->advancedTab->clearParams();

        ui->generalTab->addParamSubgroup(mVesc->mcConfig(), "foc", "general");
        auto p = mVesc->mcConfig();
        if (HfiLab::hasOverlay(p)) {
            ui->sensorlessTab->addRowSeparator(tr("Sensorless"));
            for (const QString &name: p->getParamsFromSubgroup("foc", "sensorless")) {
                if (name == "foc_sat_comp_mode") {
                    ui->sensorlessTab->addRowSeparator(tr("Flux Observer"));
                    ui->sensorlessTab->addParamRow(p, "foc_observer_type");
                }
                ui->sensorlessTab->addParamRow(p, name);
                if (name == "foc_sat_comp") {
                    ui->sensorlessTab->addParamRow(p, "foc_flux_lq");
                }
            }
        } else {
            ui->sensorlessTab->addParamSubgroup(p, "foc", "sensorless");
        }
        ui->hallTab->addParamSubgroup(mVesc->mcConfig(), "foc", "hall sensors");
        ui->encoderTab->addParamSubgroup(mVesc->mcConfig(), "foc", "encoder");
        reloadHfiParams();
        ui->vssTab->addParamSubgroup(mVesc->mcConfig(), "foc", "vss");
        ui->filterTab->addParamSubgroup(mVesc->mcConfig(), "foc", "filters");
        ui->offsetTab->addParamSubgroup(mVesc->mcConfig(), "foc", "offsets");
        ui->fwTab->addParamSubgroup(mVesc->mcConfig(), "foc", "field weakening");
        ui->advancedTab->addParamSubgroup(mVesc->mcConfig(), "foc", "advanced");

        ui->hfiLab->reloadParams();
        ui->fluxLab->reloadParams();
    }
}

void PageFoc::reloadHfiParams()
{
    auto table = ui->hfiTab;
    auto p = mVesc->mcConfig();
    table->clearParams();
    if (!HfiLab::hasOverlay(p)) {
        table->addParamSubgroup(p, "foc", "hfi");
        return;
    }

    table->addRowSeparator(tr("HFI Saturation"));
    table->addParamRow(p, "foc_hfi_sat_invert");
    table->addParamRow(p, "foc_hfi_sat_current");
    table->addParamRow(p, "foc_hfi_sat_load");
    for (int i = 1; i <= HfiLab::terms; i++) {
        table->addParamRow(p, QString("foc_hfi_sat_cross_%1").arg(i));
    }
    table->addParamRow(p, "foc_hfi_sat_slot");
    table->addParamRow(p, "foc_hfi_sat_bias");
    table->addParamRow(p, "foc_hfi_sat_floor");
    table->addParamRow(p, "foc_sl_erpm_hfi");
    table->addRowSeparator(tr("Other HFI modes"));
    for (const QString &name: p->getParamsFromSubgroup("foc", "hfi")) {
        if (name != "foc_sl_erpm_hfi") {
            table->addParamRow(p, name);
        }
    }
}

// Keep the edits and show the HFI tab if the motor is missing a valid fit.
bool PageFoc::checkHfiWrite()
{
    ConfigParams *p = mVesc->mcConfig();
    if (!HfiLab::hasOverlay(p) || p->getParamEnum("foc_sensor_mode") != HfiLab::sensorMode) {
        return true;
    }
    bool selected = HfiLab::hasProfile(p);
    if (!selected || !HfiLab::referenceFits(p)) {
        ui->tabWidget->setCurrentWidget(ui->tab_6);
        QString message;
        if (mVesc->hasHfiCalibration()) {
            message = selected ? tr("Check the measured reference and absolute current limit or recalibrate.") :
                                 tr("Calibrate the motor or set Reference Current.");
        } else {
            message = selected ? tr("Check the measured reference and absolute current limit.") :
                                 tr("Set Reference Current and the profile of this motor.");
        }
        mVesc->emitStatusMessage(message, false);
        return false;
    }
    return true;
}

void PageFoc::on_openloopOldButton_clicked()
{
    if (mVesc) {
        mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm", 700.0);
        mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm_low", 0.0);
        mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_hyst", 0.1);
        mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time", 0.1);
        mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_lock", 0.0);
        mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_ramp", 0.0);
    }
}

void PageFoc::on_openloopGenericButton_clicked()
{
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm", 1200.0);
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm_low", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_hyst", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time", 0.05);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_lock", 0.0);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_ramp", 0.1);
}

void PageFoc::on_openloopFastStartButton_clicked()
{
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm", 1500.0);
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm_low", 0.0);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_hyst", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_lock", 0.0);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_ramp", 0.0);
}

void PageFoc::on_openloopPropellerButton_clicked()
{
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm", 1500.0);
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm_low", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_hyst", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_lock", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_ramp", 0.1);
}

void PageFoc::on_openloopHeavyInertialButton_clicked()
{
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm", 1500.0);
    mVesc->mcConfig()->updateParamDouble("foc_openloop_rpm_low", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_hyst", 0.1);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time", 0.2);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_lock", 0.5);
    mVesc->mcConfig()->updateParamDouble("foc_sl_openloop_time_ramp", 0.5);
}

void PageFoc::on_offsetMeasureButton_clicked()
{
    if (mVesc) {
        if (!mVesc->isPortConnected()) {
            QMessageBox::critical(this,
                                  tr("Connection Error"),
                                  tr("The device is not connected. Please connect it."));
            return;
        }

        QMessageBox::StandardButton reply;
        reply = QMessageBox::information(this,
                                         tr("Measure Offsets"),
                                         tr("This is going to measure and store all offsets. Make sure "
                                            "that the motor is not moving or disconnected. Motor rotation "
                                            "during the measurement will cause an invalid result. Do you "
                                            "want to continue?"),
                                         QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

        if (reply == QMessageBox::Yes) {
            ui->offsetMeasureButton->setEnabled(false);
            mVesc->commands()->sendTerminalCmd("foc_dc_cal");
            QTimer::singleShot(5000, [this]() {
                mVesc->commands()->getMcconf();
                ui->offsetMeasureButton->setEnabled(true);
            });
        }
    }
}
