/*
    Copyright 2026 Jeffrey M. Friesen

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

#include "hfilabwidget.h"
#include "vescinterface.h"
#include "utility.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

HfiLabWidget::HfiLabWidget(QWidget *parent) : QGroupBox(parent)
{
    mVesc = nullptr;
    mRunner = nullptr;
    mOperation = HfiLab::OpCalibrate;
    setTitle(tr("HFI Saturation calibration"));

    mCalibrateButton = new QPushButton(Utility::getIcon("icons/Circled Play-96.png"), tr("Calibrate..."), this);
    mCalibrateButton->setToolTip(tr("Automatically select an HFI method and measure the motor profile."));
    mStopButton = new QPushButton(Utility::getIcon("icons/Stop Sign-96.png"), tr("Stop"), this);
    mStopButton->setToolTip(tr("Stop calibration."));

    mProgress = new QProgressBar(this);
    mProgress->setRange(0, 0);
    mProgress->setTextVisible(false);
    mProgress->setFixedWidth(80);

    mNoteLabel = new QLabel(this);
    mNoteLabel->setWordWrap(true);
    mStatusLabel = new QLabel(this);
    mResultLabel = new QLabel(this);
    for (QLabel *label: {mStatusLabel, mResultLabel}) {
        label->setVisible(false);
        label->setWordWrap(true);
    }
    mResultLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto buttons = new QHBoxLayout;
    buttons->addWidget(mCalibrateButton);
    buttons->addWidget(mStopButton);
    buttons->addWidget(mProgress);
    buttons->addSpacing(6);
    buttons->addWidget(mNoteLabel, 1);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 10, 12, 10);
    layout->setSpacing(10);
    layout->addLayout(buttons);
    layout->addWidget(mStatusLabel);
    layout->addWidget(mResultLabel);

    connect(mCalibrateButton, &QPushButton::clicked, this, &HfiLabWidget::calibrate);
    connect(mStopButton, &QPushButton::clicked, this, [this]() {
        if (mRunner) {
            mRunner->stop();
        }
    });

    mElapsedTimer.setTimerType(Qt::PreciseTimer);
    mElapsedTimer.setInterval(1000);
    connect(&mElapsedTimer, &QTimer::timeout, this, [this]() {
        if (mRunner && mRunner->phase() == HfiLabRunner::Running) {
            mNoteLabel->setText(tr("Calibrating… %1 s").arg(mElapsed.elapsed() / 1000));
        }
    });

    setVisible(false);
}

/**
 * @brief HfiLabWidget::setVesc
 * The HFI and the flux observer panel share one runner, as the controller runs one operation at a time.
 */
void HfiLabWidget::setVesc(VescInterface *vesc, HfiLabRunner *runner, HfiLab::Op operation)
{
    if (mVesc || !vesc || !runner) {
        return;
    }

    mVesc = vesc;
    mRunner = runner;
    mOperation = operation;
    if (mOperation == HfiLab::OpFlux) {
        setTitle(tr("Flux observer calibration"));
        mCalibrateButton->setToolTip(tr("Measure resistance, inverter dead time and q-axis saturation."));
    } else {
        // Once for both panels
        connect(mRunner, &HfiLabRunner::ignored, this, [this](QString reason) {
            mVesc->emitStatusMessage(reason, false);
        });
    }

    connect(mRunner, &HfiLabRunner::phaseChanged, this, &HfiLabWidget::updateUi);
    connect(mRunner, &HfiLabRunner::statusRead, this, &HfiLabWidget::checkStopped);
    connect(mRunner, &HfiLabRunner::finished, this, &HfiLabWidget::finished);
    connect(mRunner, &HfiLabRunner::failed, this, &HfiLabWidget::failed);

    connect(mVesc->commands(), &Commands::hfiLabChanged, this, &HfiLabWidget::updateUi);
    connect(mVesc->mcConfig(), &ConfigParams::paramChanged, this, [this](QObject *src, QString name) {
        (void)src;
        if (name.startsWith("foc_hfi_sat_") || name == "foc_sensor_mode" || name == "foc_observer_type" ||
                name.startsWith("l_current_") || name == "l_abs_current_max") {
            updateUi();
        }
    });
    connect(mVesc->mcConfig(), &ConfigParams::changedParamsChanged, this, &HfiLabWidget::updateUi);

    reloadParams();
}

/**
 * @brief HfiLabWidget::reloadParams
 * The motor configuration was loaded again, which is also when the additions of the HFI firmware
 * are made to it or taken away again.
 */
void HfiLabWidget::reloadParams()
{
    // Without calibration the HFI panel only explains how to enter the profile
    bool calibration = mVesc && mVesc->hasHfiCalibration();
    bool show = mVesc && HfiLab::hasOverlay(mVesc->mcConfig()) &&
            (mOperation != HfiLab::OpFlux || calibration);
    setVisible(show);

    if (mOperation == HfiLab::OpCalibrate) {
        setTitle(calibration ? tr("HFI Saturation calibration") : tr("HFI Saturation"));
    }

    // Nothing of the device that was connected before is left
    if (!show || !calibration) {
        mElapsedTimer.stop();
        setStatus(QString());
        mResultLabel->clear();
        mResultLabel->setVisible(false);
    }

    updateUi();
}

void HfiLabWidget::calibrate()
{
    if (!mRunner || !mCalibrateButton->isEnabled()) {
        return;
    }

    bool flux = mOperation == HfiLab::OpFlux;
    QMessageBox box(QMessageBox::Warning, flux ? tr("Calibrate Flux Observer") : tr("Calibrate HFI Saturation"),
                    tr("The motor will turn. Keep the shaft clear."), QMessageBox::Cancel, this);
    const QStringList changed = mVesc->mcConfig()->getChangedParams();
    for (const auto &name: {"foc_motor_r", "foc_motor_l", "foc_motor_ld_lq_diff", "foc_motor_flux_linkage",
                           "l_current_max", "l_current_min", "l_current_max_scale", "l_current_min_scale",
                           "l_abs_current_max"}) {
        if (changed.contains(name)) {
            box.setInformativeText(tr("Unsaved motor settings will be ignored."));
            break;
        }
    }

    auto start = box.addButton(tr("Calibrate"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    connect(mVesc->commands(), &Commands::hfiLabChanged, &box, &QDialog::reject);
    box.exec();
    if (box.clickedButton() != start || !mCalibrateButton->isEnabled()) {
        return;
    }

    setStatus(QString());
    mResultLabel->clear();
    mResultLabel->hide();
    if (!mRunner->start(mOperation)) {
        setStatus(tr("Could not start calibration."), "dangerText");
        return;
    }

    mElapsed.start();
    mElapsedTimer.start();
}

void HfiLabWidget::finished(HFI_SAT_STATUS status)
{
    if (status.op != mOperation) {
        return;
    }

    mElapsedTimer.stop();
    bool flux = mOperation == HfiLab::OpFlux;
    HfiLab::FluxResult result(status);
    QStringList fields;
    if (status.peak > 0) {
        fields << tr("Peak  %1 A").arg(status.peak, 0, 'f', 2);
    }
    if (flux && status.state == HfiLab::StateSuccess) {
        fields << tr("R  %1 mΩ").arg(result.resistance * 1000.0, 0, 'f', 2);
        fields << tr("Dead time  %1 µs").arg(result.deadUs, 0, 'f', 3);
        fields << (result.measured ? tr("Lq measured") : tr("Lq estimated at this current limit"));
    } else if (!flux && status.snr > 0) {
        fields << tr("SNR  %1").arg(status.snr, 0, 'f', 1);
        fields << tr("Saliency  %1%").arg(100.0 * status.saliency, 0, 'f', 1);
    }
    mResultLabel->setText(fields.join("    ·    "));
    mResultLabel->setVisible(!fields.isEmpty());

    if (status.state == HfiLab::StateSuccess) {
        auto p = mVesc->mcConfig();
        if (!(flux ? result.apply(p) : HfiLab::applyProfile(p, status))) {
            setStatus(tr("Could not apply the calibration."), "dangerText");
        }
        updateUi();
        return;
    }

    if (status.fault != FAULT_CODE_NONE) {
        setStatus(Commands::faultToStr(mc_fault_code(status.fault)), "dangerText");
        return;
    }

    switch (status.result) {
    case HfiLab::ResultAborted:
        setStatus(tr("Calibration stopped."));
        break;
    case HfiLab::ResultMotion:
        setStatus(tr("Too little movement. Check that the shaft turns freely."), "dangerText");
        break;
    case HfiLab::ResultAmbiguous:
        setStatus(tr("Ambiguous result. Try a different starting position."), "dangerText");
        break;
    case HfiLab::ResultUnsupported:
        // The request was forwarded over CAN to another controller
        setStatus(tr("Calibration runs only on the controller connected by USB."), "dangerText");
        break;
    case HfiLab::ResultConfig:
        setStatus(tr("Check motor settings. Calibration needs motor type FOC, sensor mode Sensorless or "
                     "HFI Saturation, sample mode V0, a zero vector frequency between 20 and 40 kHz, and "
                     "a completed motor detection (resistance, inductance, flux linkage and current "
                     "controller gains)."), "dangerText");
        break;
    case HfiLab::ResultLimit:
        setStatus(tr("A current, voltage or temperature limit stopped the test. Check that the motor current "
                     "limits allow the reference current, that the input voltage is within the configured "
                     "limits and that the FETs are not too hot."), "dangerText");
        break;
    default:
        setStatus(tr("Calibration failed (%1).").arg(HfiLab::resultName(status.result)), "dangerText");
        break;
    }
}

// The panel that started the last calibration shows its progress and failures. When none was
// started here, the HFI panel does.
bool HfiLabWidget::owner() const
{
    int started = mRunner->started();
    return started == mOperation || (started < 0 && mOperation == HfiLab::OpCalibrate);
}

// A lost or delayed reply can leave the controller busy after a stop.
// Only check status here. Never repeat the calibration request.
void HfiLabWidget::checkStopped()
{
    if (!owner() || !mRunner->controllerBusy()) {
        return;
    }

    QTimer::singleShot(HfiLab::statusReadDelay, this, [this]() {
        if (mRunner->controllerBusy()) {
            mRunner->readStatus();
        }
    });
}

void HfiLabWidget::failed(int op, QString reason)
{
    if (!owner() || (op != mOperation && op != HfiLab::OpStatus && op != HfiLab::OpStop)) {
        return;
    }
    mElapsedTimer.stop();
    setStatus(reason, "dangerText");
    if (op != HfiLab::OpStatus) {
        checkStopped();
    }
}

void HfiLabWidget::updateUi()
{
    bool flux = mOperation == HfiLab::OpFlux;
    bool calibration = mVesc && mVesc->hasHfiCalibration();
    if (!mVesc || !mRunner || !HfiLab::hasOverlay(mVesc->mcConfig()) || (flux && !calibration)) {
        return;
    }

    // Only over the USB port of the controller
    bool active = calibration && mVesc->commands()->hfiLab();
    bool own = owner();
    bool idle = mRunner->phase() == HfiLabRunner::Idle;
    bool running = mRunner->phase() == HfiLabRunner::Running;
    bool stopping = mRunner->phase() == HfiLabRunner::Stopping;
    bool controllerBusy = mRunner->controllerBusy();
    bool busy = running || stopping || controllerBusy;
    ConfigParams *p = mVesc->mcConfig();
    ConfigParams *saved = p->getReference();
    int sensorMode = p->getParamEnum("foc_sensor_mode");
    int storedMode = saved ? saved->getParamEnum("foc_sensor_mode") : sensorMode;
    bool sensorOk = storedMode == 0 || storedMode == HfiLab::sensorMode;
    bool canStart = active && idle && sensorOk && !controllerBusy;
    bool selected = flux ? p->getParamEnum("foc_observer_type") == HfiLab::fluxObserver :
                           p->getParamInt("foc_hfi_sat_mode") > HfiLab::ProfileNone;
    bool pending = false;
    for (const QString &name: p->getChangedParams()) {
        if (flux ? (name == "foc_observer_type" || name == "foc_flux_lq" || name.startsWith("foc_sat_comp") ||
                    name == "foc_motor_r" || name == "foc_current_ki" || name == "foc_dt_us" ||
                    name == "foc_cc_decoupling") :
                   (name.startsWith("foc_hfi_sat_") || name == "foc_sensor_mode")) {
            pending = true;
            break;
        }
    }

    mCalibrateButton->setEnabled(canStart);
    mCalibrateButton->setVisible(calibration && !busy);
    mStopButton->setVisible(calibration && busy && active);
    mStopButton->setEnabled(active && !stopping);
    mProgress->setVisible(calibration && own && !idle);

    QString note;
    QString color = "warningText";
    if (calibration && !active) {
        note = tr("Connect by USB to calibrate.");
    } else if (calibration && !own && (busy || !idle)) {
        int started = mRunner->started();
        note = started >= 0 ? tr("Busy with the %1.").arg(HfiLab::opName(started)) : tr("Controller busy.");
        color = "normalText";
    } else if (calibration && running) {
        note = tr("Calibrating…");
        color = "normalText";
    } else if (calibration && stopping) {
        mElapsedTimer.stop();
        note = tr("Stopping…");
    } else if (calibration && controllerBusy) {
        note = tr("Controller busy.");
    } else if (calibration && !sensorOk) {
        note = tr("Select Sensorless in General and press Write first.");
    } else if (flux) {
        if (pending) {
            note = tr("Press Write to save.");
        } else if (selected) {
            note = tr("Saturated flux observer active");
            color = "positiveText";
        } else {
            note = tr("Run motor detection first. Leave the shaft free to turn.");
            color = "normalText";
        }
    } else if (!selected) {
        note = calibration ? tr("Choose a method or calibrate with the shaft free to turn.") :
                             tr("This firmware has no on-board calibration. Enter Method, Invert Polarity and "
                                "Reference Current by hand, from a calibration of the same motor and controller "
                                "type with HFI firmware that can calibrate.");
        color = "normalText";
    } else if (sensorMode == HfiLab::sensorMode && !HfiLab::referenceFits(p)) {
        note = calibration ? tr("Set Reference Current within the motor limits or calibrate.") :
                             tr("Set Reference Current within the motor limits.");
    } else if (sensorMode == HfiLab::sensorMode && p->getParamDouble("foc_hfi_sat_scale") < HfiLab::lowCarrierScale) {
        note = pending ? tr("Low carrier. Tracking may fail. Press Write to save.") :
                         tr("HFI Saturation active. Low carrier. Tracking may fail.");
    } else if (pending) {
        note = tr("Press Write to save.");
    } else if (sensorMode == HfiLab::sensorMode) {
        note = tr("HFI Saturation active");
        color = "positiveText";
    } else {
        note = tr("Profile saved. Select HFI Saturation in General.");
        color = "normalText";
    }

    mNoteLabel->setText(note);
    mNoteLabel->setStyleSheet(QString("color: %1;").arg(Utility::getAppHexColor(color)));
}

void HfiLabWidget::setStatus(const QString &text, const QString &color)
{
    mStatusLabel->setStyleSheet(color.isEmpty() ? QString() :
                                                  QString("color: %1;").arg(Utility::getAppHexColor(color)));
    mStatusLabel->setText(text);
    mStatusLabel->setVisible(!text.isEmpty());
}
