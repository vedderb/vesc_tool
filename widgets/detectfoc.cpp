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

#include "detectfoc.h"
#include "ui_detectfoc.h"
#include "helpdialog.h"
#include "utility.h"

#include <QMessageBox>

DetectFoc::DetectFoc(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::DetectFoc)
{
    ui->setupUi(this);

    ui->helpButton->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->lambdaButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->applyAllButton->setIcon(Utility::getIcon("icons/apply.png"));
    ui->calcApplyLocalButton->setIcon(Utility::getIcon("icons/Calculator-96.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = nullptr;
    mLastCalcOk = false;
    mAllValuesOk = false;
    mLastOkValuesApplied = false;
    mRunning = false;
    mTempMotorLast = -100.0;
    mEncoderValuesOk = false;
    updateColors();
}

DetectFoc::~DetectFoc()
{
    delete ui;
}

// A compact window has the results in two rows, with "Calc Apply Old" at the end of the second one
void DetectFoc::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange) {
        bool compact = window()->property("compact").toBool();
        QWidget *tiles[] = {ui->kpTile, ui->kiTile, ui->obsGainTile};
        for (int i = 0;i < 3;i++) {
            ui->resultLayout->addWidget(tiles[i], compact, compact ? i : i + 4);
            ui->resultLayout->setColumnStretch(i + 4, !compact);
        }
        if (compact) {
            ui->resultLayout->addWidget(ui->calcApplyLocalButton, 1, 3);
        } else {
            ui->inputLayout->insertWidget(4, ui->calcApplyLocalButton);
        }
        // The step buttons get the room of the step names, which are hidden in a compact window
        for (QHBoxLayout *step: {ui->rlStepLayout, ui->lambdaStepLayout, ui->calcStepLayout}) {
            step->setStretch(1, compact ? 0 : 3);
        }
    }
}

void DetectFoc::on_rlButton_clicked()
{
    if (mVesc) {
        if (!mVesc->isPortConnected()) {
            QMessageBox::critical(this,
                                  tr("Connection Error"),
                                  tr("The device is not connected. Please connect it."));
            return;
        }

        QMessageBox::StandardButton reply = QMessageBox::warning(this,
                                     tr("Measure R & L"),
                                     tr("When measuring R & L the motor is going to make some noises, but "
                                        "not rotate. These noises are completely normal, so don't unplug "
                                        "anything unless you see smoke."),
                                     QMessageBox::Ok | QMessageBox::Cancel);

        if (reply == QMessageBox::Ok) {
            mVesc->commands()->measureRL();
            mRunning = true;
        }
    }
}

void DetectFoc::on_lambdaButton_clicked()
{
    if (mVesc) {
        if (!mVesc->isPortConnected()) {
            QMessageBox::critical(this,
                                  tr("Connection Error"),
                                  tr("The device is not connected. Please connect it."));
            return;
        }

        QMessageBox::StandardButton reply = QMessageBox::Cancel;
        if (ui->currentBox->value() > 0.001) {
            if (ui->resistanceBox->value() < 1e-10) {
                QMessageBox::critical(this,
                                      tr("Measure Error"),
                                      tr("R is 0. Please measure it first."));
                return;
            }

            reply = QMessageBox::warning(this,
                                         tr("Warning"),
                                         tr("<font color=\"red\">Warning: </font>"
                                            "This is going to spin up the motor. Make "
                                            "sure that nothing is in the way."),
                                         QMessageBox::Ok | QMessageBox::Cancel);
        } else {
            reply = QMessageBox::warning(this,
                                         tr("Warning"),
                                         tr("As the current is 0 this is going to perform passive flux "
                                            "linkage measurement. Make sure that the motor is driven "
                                            "externally."),
                                         QMessageBox::Ok | QMessageBox::Cancel);
        }

        if (reply == QMessageBox::Ok) {
            mVesc->commands()->measureLinkageOpenloop(ui->currentBox->value(),
                                                      ui->erpmBox->value(),
                                                      ui->dutyBox->value(),
                                                      ui->resistanceBox->value() / 1e3,
                                                      ui->inductanceBox->value() / 1e6);

            mRunning = true;
        }
    }
}

void DetectFoc::on_helpButton_clicked()
{
    if (mVesc) {
        HelpDialog::showHelp(this, mVesc->infoConfig(), "help_foc_detect", false);
    }
}

VescInterface *DetectFoc::vesc() const
{
    return mVesc;
}

void DetectFoc::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        connect(mVesc->commands(), SIGNAL(motorRLReceived(double,double,double)),
                this, SLOT(motorRLReceived(double,double,double)));
        connect(mVesc->commands(), SIGNAL(motorLinkageReceived(double)),
                this, SLOT(motorLinkageReceived(double)));
        connect(mVesc->commands(), SIGNAL(encoderParamReceived(ENCODER_DETECT_RES)),
                this, SLOT(encoderParamReceived(ENCODER_DETECT_RES)));
        connect(mVesc->mcConfig(), SIGNAL(paramChangedDouble(QObject*,QString,double)),
                this, SLOT(paramChangedDouble(QObject*,QString,double)));
        connect(mVesc->mcConfig(), &ConfigParams::paramChanged, this, &DetectFoc::updateTcToolTip);
        connect(mVesc->mcConfig(), &ConfigParams::updated, this, &DetectFoc::updateTcToolTip);
        for (auto box: {ui->resistanceBox, ui->inductanceBox, ui->inductanceDiffBox}) {
            connect(box, &QDoubleSpinBox::valueChanged, this, &DetectFoc::updateTcToolTip);
        }
        updateTcToolTip();

        ui->currentBox->setValue(mVesc->mcConfig()->getParamDouble("l_current_max") / 3.0);
    }
}

void DetectFoc::motorRLReceived(double r, double l, double ld_lq_diff)
{
    if (!mRunning) {
        return;
    }

    mRunning = false;

    if (r < 1e-9 && l < 1e-9) {
        mVesc->emitStatusMessage(tr("Bad FOC Detection Result Received"), false);
        setFailed({ui->resistanceTile, ui->inductanceTile, ui->inductanceDiffTile}, true);
        QMessageBox::critical(this,
                              tr("Bad Detection Result"),
                              tr("Could not measure the motor resistance and inductance."));
    } else {
        mVesc->emitStatusMessage(tr("FOC Detection Result Received"), true);
        setFailed({ui->resistanceTile, ui->inductanceTile, ui->inductanceDiffTile}, false);
        ui->resistanceBox->setValue(r * 1e3);
        ui->inductanceBox->setValue(l);
        ui->inductanceDiffBox->setValue(ld_lq_diff);
        ui->kpBox->setValue(0.0);
        ui->kiBox->setValue(0.0);
        on_calcKpKiButton_clicked();

        auto val = Utility::getMcValuesBlocking(mVesc);
        if (val.temp_motor > 1.0) {
            mTempMotorLast = val.temp_motor;
        } else {
            mTempMotorLast = -100.0;
        }

        // TODO: Use some rule to calculate time constant?
//        if (l > 50.0) {
//            ui->tcBox->setValue(2000);
//        } else {
//            ui->tcBox->setValue(1000);
//        }
    }

    mLastOkValuesApplied = false;
    updateColors();
}

void DetectFoc::motorLinkageReceived(double flux_linkage)
{
    if (!mRunning) {
        return;
    }

    mRunning = false;

    if (flux_linkage < 1e-9) {
        mVesc->emitStatusMessage(tr("Bad FOC Detection Result Received"), false);
        setFailed({ui->lambdaTile}, true);
        QMessageBox::critical(this,
                              tr("Bad Detection Result"),
                              tr("Could not measure the flux linkage properly. Adjust the start parameters "
                                 "according to the help text and try again."));
    } else {
        mVesc->emitStatusMessage(tr("FOC Detection Result Received"), true);
        setFailed({ui->lambdaTile}, false);
        ui->lambdaBox->setValue(flux_linkage * 1e3);
        ui->obsGainBox->setValue(0.0);
        on_calcGainButton_clicked();
    }

    mLastOkValuesApplied = false;
    updateColors();
}

void DetectFoc::encoderParamReceived(ENCODER_DETECT_RES res)
{
    // An offset above 1000 means that the detection failed, see Utility::encoderDetectError
    if (res.offset > 1000.0) {
        res.offset = -1.0;
        res.ratio = -1.0;
    }

    ui->encOffsetBox->setValue(res.offset);
    ui->encRatioBox->setValue(res.ratio);
    ui->encInvertedBox->setCurrentIndex(res.inverted ? 1 : 0);
    updateColors();
}

void DetectFoc::paramChangedDouble(QObject *src, QString name, double newParam)
{
    (void)src;

    if (name == "l_current_max") {
        ui->currentBox->setValue(newParam / 3.0);
    }
}

void DetectFoc::on_applyAllButton_clicked()
{
    if (mVesc) {
        double r = ui->resistanceBox->value() / 1e3;
        double l = ui->inductanceBox->value();
        double ld_lq_diff = ui->inductanceDiffBox->value();
        double lambda = ui->lambdaBox->value() / 1e3;

        if (r < 1e-10) {
            QMessageBox::critical(this,
                                  tr("Apply Error"),
                                  tr("R is 0. Please measure it first."));
            return;
        }

        if (l < 1e-10) {
            QMessageBox::critical(this,
                                  tr("Apply Error"),
                                  tr("L is 0. Please measure it first."));
            return;
        }

        if (lambda < 1e-10) {
            QMessageBox::critical(this,
                                  tr("Apply Error"),
                                  tr(u8"\u03BB is 0. Please measure it first."));
            return;
        }

        mVesc->mcConfig()->updateParamDouble("foc_motor_r", r);
        mVesc->mcConfig()->updateParamDouble("foc_motor_l", l / 1e6);
        mVesc->mcConfig()->updateParamDouble("foc_motor_ld_lq_diff", ld_lq_diff / 1e6);
        mVesc->mcConfig()->updateParamDouble("foc_motor_flux_linkage", lambda);

        mVesc->emitStatusMessage(tr(u8"R, L and \u03BB applied"), true);

        if (mTempMotorLast > -10.0) {
            mVesc->mcConfig()->updateParamDouble("foc_temp_comp_base_temp", mTempMotorLast);
            mVesc->emitStatusMessage(tr("Temp comp base temp applied"), true);
        }

        on_calcKpKiButton_clicked();
        on_calcGainButton_clicked();

        if (mLastCalcOk) {
            mVesc->mcConfig()->updateParamDouble("foc_current_kp", ui->kpBox->value());
            mVesc->mcConfig()->updateParamDouble("foc_current_ki", ui->kiBox->value());
            mVesc->mcConfig()->updateParamDouble("foc_observer_gain", ui->obsGainBox->value() * 1e6);
            mVesc->emitStatusMessage(tr("KP, KI and Observer Gain Applied"), true);
            mLastOkValuesApplied = true;

            if (mEncoderValuesOk) {
                mVesc->mcConfig()->updateParamDouble("foc_encoder_offset", ui->encOffsetBox->value());
                mVesc->mcConfig()->updateParamDouble("foc_encoder_ratio", ui->encRatioBox->value());
                mVesc->mcConfig()->updateParamBool("foc_encoder_inverted", ui->encInvertedBox->currentIndex() != 0);
                mVesc->emitStatusMessage(tr("Encoder Parameters Applied"), true);
            }
        } else {
            mVesc->emitStatusMessage(tr("Apply Parameters Failed"), false);
        }

        updateColors();
    }
}

bool DetectFoc::lastOkValuesApplied() const
{
    return mLastOkValuesApplied;
}

bool DetectFoc::allValuesOk() const
{
    return mAllValuesOk;
}

void DetectFoc::updateColors()
{
    bool r_ok = ui->resistanceBox->value() > 1e-10;
    bool l_ok = ui->inductanceBox->value() > 1e-10;
    bool l_diff_ok = ui->inductanceDiffBox->value() > 1e-10;
    bool lambda_ok = ui->lambdaBox->value() > 1e-10;
    bool gain_ok = ui->obsGainBox->value() > 1e-10;
    bool kp_ok = ui->kpBox->value() > 1e-10;
    bool ki_ok = ui->kiBox->value() > 1e-10;
    bool enc_offset_ok = ui->encOffsetBox->value() >= 0.0;
    bool enc_ratio_ok = ui->encRatioBox->value() >= 0.0;

    // A tile is outlined green when it has a value
    Utility::setStyleProperty(ui->resistanceTile, "ok", r_ok);
    Utility::setStyleProperty(ui->inductanceTile, "ok", l_ok);
    Utility::setStyleProperty(ui->inductanceDiffTile, "ok", l_diff_ok);
    Utility::setStyleProperty(ui->lambdaTile, "ok", lambda_ok);
    Utility::setStyleProperty(ui->obsGainTile, "ok", gain_ok);
    Utility::setStyleProperty(ui->kpTile, "ok", kp_ok);
    Utility::setStyleProperty(ui->kiTile, "ok", ki_ok);
    Utility::setStyleProperty(ui->encOffsetTile, "ok", enc_offset_ok);
    Utility::setStyleProperty(ui->encRatioTile, "ok", enc_ratio_ok);

    mAllValuesOk = r_ok && l_ok && lambda_ok && gain_ok && kp_ok && ki_ok;
    mEncoderValuesOk = enc_offset_ok && enc_ratio_ok;

    // A step gets a tick when its results are there; the step to run next is marked and its button is the primary one
    bool rl_done = r_ok && l_ok;
    bool calc_done = kp_ok && ki_ok && gain_ok;
    Utility::setStyleProperty(ui->rlStep, "ok", rl_done);
    Utility::setStyleProperty(ui->lambdaStep, "ok", lambda_ok);
    Utility::setStyleProperty(ui->calcStep, "ok", calc_done);
    Utility::setStyleProperty(ui->rlButton, "primary", !rl_done);
    Utility::setStyleProperty(ui->rlStep, "next", !rl_done);
    Utility::setStyleProperty(ui->lambdaButton, "primary", rl_done && !lambda_ok);
    Utility::setStyleProperty(ui->lambdaStep, "next", rl_done && !lambda_ok);
    Utility::setStyleProperty(ui->applyAllButton, "primary", mAllValuesOk && !mLastOkValuesApplied);
}

void DetectFoc::setFailed(QList<QWidget*> tiles, bool failed)
{
    for (auto *t: tiles) {
        Utility::setStyleProperty(t, "failed", failed);
    }
}

/*
 * With KP and KI from L and R the controller cancels the pole of the motor, so the open loop is
 * 1 / (tc * s) with the output delay. Its phase margin is 90 degrees minus the delay over tc in radians.
 */
void DetectFoc::updateTcToolTip()
{
    // As p_out_delay in the firmware. The duty cycle is written in the interrupt of the sample, but takes
    // effect at the next timer update and is then held, so the voltage is centred this long after the sample.
    // V0 and V7 only samples twice per PWM period on hardware with phase shunts.
    const double tPwm = 2.0 / mVesc->mcConfig()->getParamDouble("foc_f_zv");
    const int sampleMode = mVesc->mcConfig()->getParamEnum("foc_control_sample_mode");
    const bool halfPeriod = sampleMode != 0;
    const double delay = (halfPeriod ? 0.75 : 1.0) * tPwm * 1e6;
    const double tcMin = 5.0 * delay;

    const double r = ui->resistanceBox->value() / 1e3;
    const double ld = (ui->inductanceBox->value() - 0.5 * ui->inductanceDiffBox->value()) / 1e6;
    const double tauD = r > 1e-9 && ld > 1e-12 ? ld / r * 1e6 : 0.0;
    const double tcMax = tauD / 5.0;

    // In the middle on a logarithmic scale, as faster gives more noise and slower a slower torque response
    double tcSuggested = tcMin;
    if (tcMax > tcMin) {
        tcSuggested = sqrt(tcMin * tcMax);
    }

    auto us = [](double val) { return QString::number(val, 'f', 0) + " µs"; };

    QString tip = tr("<p>Time constant for calculating KP and KI, which is how fast the current follows its target.</p>");
    tip += tr("<p><b>Lower: %1</b><br>5 times the delay from the current sample to the centre of the voltage computed "
              "from it, which is %2 from f_zv and the sample mode%3. The duty cycle is written in the same interrupt, "
              "but takes effect at the next timer update and is then held. That gives a phase margin of about 80 "
              "degrees, and about 65 degrees when saturation halves the inductance.</p>").
            arg(us(tcMin), us(delay), sampleMode == 1 ? tr(" (with phase shunts, otherwise the delay is one PWM period)") : "");
    if (tauD > 0.0) {
        tip += tr("<p><b>Upper: %1</b><br>A fifth of the d axis time constant Ld / R = %2 of the motor. With a time "
                  "constant near that the controller is not faster than the motor with a fixed voltage.</p>").
                arg(us(tcMax), us(tauD));
    } else {
        tip += tr("<p><b>Upper:</b> unknown, as it comes from the motor resistance and inductance.</p>");
    }

    if (tcMax > tcMin) {
        tip += tr("<p><b>Suggested: %1</b><br>The middle of the range on a logarithmic scale. Lower gives a faster "
                  "torque response and more noise, higher the opposite.</p>").arg(us(tcSuggested));
    } else {
        tip += tr("<p><b>Suggested: %1</b><br>The lower limit.%2</p>").arg(us(tcSuggested),
                tauD > 0.0 ? tr(" The motor time constant is short for this control rate, a higher f_zv allows "
                                 "a faster current loop.") : "");
    }

    ui->tcBox->setToolTip(tip);
}

void DetectFoc::on_calcKpKiButton_clicked()
{
    double r = ui->resistanceBox->value() / 1e3;
    double l = ui->inductanceBox->value();

    mLastCalcOk = false;

    if (r < 1e-10) {
        QMessageBox::critical(this,
                              tr("Calculate Error"),
                              tr("R is 0. Please measure it first."));
        return;
    }

    if (l < 1e-10) {
        QMessageBox::critical(this,
                              tr("Calculate Error"),
                              tr("L is 0. Please measure it first."));
        return;
    }

    l /= 1e6;

    // https://e2e.ti.com/blogs_/b/motordrivecontrol/archive/2015/07/20/teaching-your-pi-controller-to-behave-part-ii
    double tc = ui->tcBox->value();
    double bw = 1.0 / (tc * 1e-6);
    double kp = l * bw;
    double ki = r * bw;

    ui->kpBox->setValue(kp);
    ui->kiBox->setValue(ki);

    mLastOkValuesApplied = false;
    mLastCalcOk = true;
    updateColors();
}

void DetectFoc::on_calcGainButton_clicked()
{
    double lambda = ui->lambdaBox->value() / 1e3;
    mLastCalcOk = false;

    if (lambda < 1e-10) {
        QMessageBox::critical(this,
                              tr("Calculate Error"),
                              tr(u8"\u03BB is 0. Please measure it first."));
        return;
    }

    ui->obsGainBox->setValue(1.0e-3 / (lambda * lambda));

    mLastOkValuesApplied = false;
    mLastCalcOk = true;
    updateColors();
}

void DetectFoc::on_calcApplyLocalButton_clicked()
{
    QMessageBox::StandardButton reply;
    reply = QMessageBox::information(this,
                                     tr("Calculate"),
                                     tr("This is going to calculate KP, KI and the observer "
                                        "gain from the old settings and the time constant, and "
                                        "apply them. This is useful for manually entering parameters, "
                                        "of for changing time constant without running detection. Do "
                                        "you want to proceed?"),
                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    if (reply == QMessageBox::Yes) {
        double tc = ui->tcBox->value();
        double l = mVesc->mcConfig()->getParamDouble("foc_motor_l");
        double r = mVesc->mcConfig()->getParamDouble("foc_motor_r");
        double lambda = mVesc->mcConfig()->getParamDouble("foc_motor_flux_linkage");

        double bw = 1.0 / (tc * 1e-6);
        double kp = l * bw;
        double ki = r * bw;
        double gain = 1.0e-3 / (lambda * lambda);

        mVesc->mcConfig()->updateParamDouble("foc_current_kp", kp);
        mVesc->mcConfig()->updateParamDouble("foc_current_ki", ki);
        mVesc->mcConfig()->updateParamDouble("foc_observer_gain", gain * 1e6);
        mVesc->emitStatusMessage(tr("KP, KI and Observer Gain Applied"), true);
    }
}

void DetectFoc::on_encApplyButton_clicked()
{
    if (mEncoderValuesOk) {
        if (mVesc) {
            mVesc->mcConfig()->updateParamDouble("foc_encoder_offset", ui->encOffsetBox->value());
            mVesc->mcConfig()->updateParamDouble("foc_encoder_ratio", ui->encRatioBox->value());
            mVesc->mcConfig()->updateParamBool("foc_encoder_inverted", ui->encInvertedBox->currentIndex() != 0);
            mVesc->emitStatusMessage(tr("Encoder Parameters Applied"), true);
        }
    } else {
        QMessageBox::critical(this,
                              tr("Apply Encoder Error"),
                              tr("Please run flux linkage (FW 6.06+) or encoder detection first."));
    }
}

