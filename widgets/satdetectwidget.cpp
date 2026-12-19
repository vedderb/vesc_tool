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

#include "satdetectwidget.h"
#include "vescinterface.h"
#include "utility.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

SatDetectWidget::SatDetectWidget(QWidget *parent) : QGroupBox(parent)
{
    mVesc = nullptr;
    mRunner = nullptr;
    mOperation = SatDetect::OpCalibrate;
    setTitle(tr("Detect HFI Saturation Parameters"));

    mCalibrateButton = new QPushButton(Utility::getIcon("icons/Circled Play-96.png"), tr("Detect..."), this);
    mCalibrateButton->setToolTip(tr("Measure the HFI profile of the motor, at rest and under load."));
    mStopButton = new QPushButton(Utility::getIcon("icons/Stop Sign-96.png"), tr("Stop"), this);
    mStopButton->setToolTip(tr("Stop detection."));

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

    connect(mCalibrateButton, &QPushButton::clicked, this, &SatDetectWidget::calibrate);
    connect(mStopButton, &QPushButton::clicked, this, [this]() {
        if (mRunner) {
            mRunner->stop();
        }
    });

    mElapsedTimer.setTimerType(Qt::PreciseTimer);
    mElapsedTimer.setInterval(1000);
    connect(&mElapsedTimer, &QTimer::timeout, this, [this]() {
        if (mRunner && mRunner->phase() == SatDetectRunner::Running) {
            mNoteLabel->setText(tr("Detecting… %1 s").arg(mElapsed.elapsed() / 1000));
        }
    });
}

/**
 * @brief SatDetectWidget::setVesc
 * The HFI and the flux observer panel share one runner, as the controller runs one operation at a time.
 */
void SatDetectWidget::setVesc(VescInterface *vesc, SatDetectRunner *runner, SatDetect::Op operation)
{
    if (mVesc || !vesc || !runner) {
        return;
    }

    mVesc = vesc;
    mRunner = runner;
    mOperation = operation;
    if (mOperation == SatDetect::OpFlux) {
        setTitle(tr("Detect Flux Observer Parameters"));
        mCalibrateButton->setToolTip(tr("Measure resistance, inverter dead time and q-axis saturation."));
    } else {
        // Once for both panels
        connect(mRunner, &SatDetectRunner::ignored, this, [this](QString reason) {
            mVesc->emitStatusMessage(reason, false);
        });
    }

    connect(mRunner, &SatDetectRunner::phaseChanged, this, &SatDetectWidget::updateUi);
    connect(mRunner, &SatDetectRunner::statusRead, this, &SatDetectWidget::checkStopped);
    connect(mRunner, &SatDetectRunner::finished, this, &SatDetectWidget::finished);
    connect(mRunner, &SatDetectRunner::failed, this, &SatDetectWidget::failed);

    connect(mVesc->commands(), &Commands::satDetectChanged, this, &SatDetectWidget::updateUi);
    connect(mVesc, &VescInterface::portConnectedChanged, this, &SatDetectWidget::updateUi);
    connect(mVesc->mcConfig(), &ConfigParams::paramChanged, this, [this](QObject *src, QString name) {
        (void)src;
        if (name.startsWith("foc_hfi_sat_") || name == "foc_sensor_mode" || name == "foc_observer_type" ||
                name.startsWith("l_current_") || name == "l_abs_current_max") {
            updateUi();
        }
    });
    connect(mVesc->mcConfig(), &ConfigParams::changedParamsChanged, this, &SatDetectWidget::updateUi);

    reloadParams();
}

/**
 * @brief SatDetectWidget::reloadParams
 * The motor configuration was loaded again.
 */
void SatDetectWidget::reloadParams()
{
    // Nothing of the device that was connected before is left
    if (!mVesc || !mVesc->hasSatDetect()) {
        mElapsedTimer.stop();
        setStatus(QString());
        mResultLabel->clear();
        mResultLabel->setVisible(false);
    }

    updateUi();
}

void SatDetectWidget::calibrate()
{
    if (!mVesc || !mRunner || !mCalibrateButton->isEnabled()) {
        return;
    }

    bool flux = mOperation == SatDetect::OpFlux;
    QString title = flux ? tr("Detect Flux Observer Parameters") : tr("Detect HFI Saturation Parameters");
    if (!mVesc->isPortConnected()) {
        QMessageBox::critical(this, tr("Connection Error"), tr("The device is not connected. Please connect it."));
        return;
    }
    if (!mVesc->hasSatDetect()) {
        QMessageBox::critical(this, title, flux ? tr("The firmware of the device has no flux observer detection.") :
                                                  tr("The firmware of the device has no HFI Saturation detection."));
        return;
    }
    if (!mVesc->commands()->satDetect()) {
        QMessageBox::critical(this, title, tr("Detection runs only on the controller connected by USB."));
        return;
    }
    if (!sensorOk()) {
        QMessageBox::warning(this, title, tr("Select Sensorless in General and press Write first."));
        return;
    }

    QMessageBox box(QMessageBox::Warning, title, tr("The motor will turn. Keep the shaft clear."),
                    QMessageBox::Cancel, this);
    const QStringList changed = mVesc->mcConfig()->getChangedParams();
    for (const auto &name: {"foc_motor_r", "foc_motor_l", "foc_motor_ld_lq_diff", "foc_motor_flux_linkage",
                           "l_current_max", "l_current_min", "l_current_max_scale", "l_current_min_scale",
                           "l_abs_current_max"}) {
        if (changed.contains(name)) {
            box.setInformativeText(tr("Unsaved motor settings will be ignored."));
            break;
        }
    }

    auto start = box.addButton(tr("Detect"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    connect(mVesc->commands(), &Commands::satDetectChanged, &box, &QDialog::reject);
    box.exec();
    if (box.clickedButton() != start || !mCalibrateButton->isEnabled()) {
        return;
    }

    setStatus(QString());
    mResultLabel->clear();
    mResultLabel->hide();
    if (!mRunner->start(mOperation, this)) {
        setStatus(tr("Could not start detection."), "dangerText");
        return;
    }

    mElapsed.start();
    mElapsedTimer.start();
}

void SatDetectWidget::finished(HFI_SAT_STATUS status)
{
    if (!owner() || status.op != mOperation) {
        return;
    }

    mElapsedTimer.stop();
    bool flux = mOperation == SatDetect::OpFlux;
    SatDetect::FluxResult result(status);
    QStringList fields;
    if (status.peak > 0) {
        fields << tr("Peak  %1 A").arg(status.peak, 0, 'f', 2);
    }
    if (flux && status.state == SatDetect::StateSuccess) {
        fields << tr("R  %1 mΩ").arg(result.resistance * 1000.0, 0, 'f', 2);
        fields << tr("Dead time  %1 µs").arg(result.deadUs, 0, 'f', 3);
        fields << (result.measured ? tr("Lq measured") : tr("Lq estimated at this current limit"));
    } else if (!flux && status.snr > 0) {
        fields << tr("SNR  %1").arg(status.snr, 0, 'f', 1);
        fields << tr("Saliency  %1%").arg(100.0 * status.saliency, 0, 'f', 1);
    }
    mResultLabel->setText(fields.join("    ·    "));
    mResultLabel->setVisible(!fields.isEmpty());

    if (status.state == SatDetect::StateSuccess) {
        auto p = mVesc->mcConfig();
        if (!(flux ? result.apply(p) : SatDetect::applyProfile(p, status))) {
            setStatus(tr("Could not apply the detection result."), "dangerText");
        }
        updateUi();
        return;
    }

    if (status.fault != FAULT_CODE_NONE) {
        setStatus(Commands::faultToStr(mc_fault_code(status.fault)), "dangerText");
        return;
    }

    setStatus(SatDetect::failureText(status, mVesc->mcConfig()),
              status.result == SatDetect::ResultAborted ? "" : "dangerText");
}

// The panel that started the last calibration shows its progress and failures. When none was
// started, the HFI panel does. The motor setup wizard shows its own.
bool SatDetectWidget::owner() const
{
    return mRunner->started() < 0 ? mOperation == SatDetect::OpCalibrate : mRunner->owner() == this;
}

// Detection starts from sensorless or HFI Saturation, as written to the controller
bool SatDetectWidget::sensorOk() const
{
    if (mOperation == SatDetect::OpFlux || !SatDetect::hasSettings(mVesc->mcConfig())) {
        return true;
    }
    ConfigParams *p = mVesc->mcConfig();
    ConfigParams *saved = p->getReference();
    int mode = saved ? saved->getParamEnum("foc_sensor_mode") : p->getParamEnum("foc_sensor_mode");
    return mode == 0 || mode == SatDetect::sensorMode;
}

// A lost or delayed reply can leave the controller busy after a stop.
// Only check status here. Never repeat the calibration request.
void SatDetectWidget::checkStopped()
{
    if (!owner() || !mRunner->controllerBusy()) {
        return;
    }

    QTimer::singleShot(SatDetect::statusReadDelay, this, [this]() {
        if (mRunner->controllerBusy()) {
            mRunner->readStatus();
        }
    });
}

void SatDetectWidget::failed(int op, QString reason)
{
    if (!owner() || (op != mOperation && op != SatDetect::OpStatus && op != SatDetect::OpStop)) {
        return;
    }
    mElapsedTimer.stop();
    setStatus(reason, "dangerText");
    if (op != SatDetect::OpStatus) {
        checkStopped();
    }
}

void SatDetectWidget::updateUi()
{
    if (!mVesc || !mRunner) {
        return;
    }

    bool flux = mOperation == SatDetect::OpFlux;
    bool calibration = mVesc->hasSatDetect();
    // Without a connection, starting it says why it cannot run
    bool offer = calibration || !mVesc->isPortConnected();
    // Only over the USB port of the controller
    bool active = calibration && mVesc->commands()->satDetect();
    bool own = owner();
    bool idle = mRunner->phase() == SatDetectRunner::Idle;
    bool running = mRunner->phase() == SatDetectRunner::Running;
    bool stopping = mRunner->phase() == SatDetectRunner::Stopping;
    bool controllerBusy = mRunner->controllerBusy();
    bool busy = running || stopping || controllerBusy;

    mCalibrateButton->setEnabled(idle && !controllerBusy);
    mCalibrateButton->setVisible(!(calibration && busy));
    mStopButton->setVisible(calibration && busy && active);
    mStopButton->setEnabled(active && !stopping);
    mProgress->setVisible(calibration && own && !idle);

    ConfigParams *p = mVesc->mcConfig();
    QString note;
    QString color = "warningText";
    if (calibration && !active) {
        note = tr("Connect by USB to run detection.");
    } else if (calibration && !own && (busy || !idle)) {
        int started = mRunner->started();
        note = started >= 0 ? tr("Busy with the %1.").arg(SatDetect::opName(started)) : tr("Controller busy.");
        color = "normalText";
    } else if (calibration && running) {
        note = tr("Detecting…");
        color = "normalText";
    } else if (calibration && stopping) {
        mElapsedTimer.stop();
        note = tr("Stopping…");
    } else if (calibration && controllerBusy) {
        note = tr("Controller busy.");
    } else if (!SatDetect::hasSettings(p)) {
        note = flux ? tr("The motor configuration of this firmware has no saturated flux observer.") :
                      tr("The motor configuration of this firmware has no HFI Saturation.");
        color = "normalText";
    } else if (calibration && !sensorOk()) {
        note = tr("Select Sensorless in General and press Write first.");
    } else {
        int sensorMode = p->getParamEnum("foc_sensor_mode");
        bool selected = flux ? p->getParamEnum("foc_observer_type") == SatDetect::fluxObserver :
                               SatDetect::hasProfile(p);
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

        if (flux) {
            if (pending) {
                note = tr("Press Write to save.");
            } else if (selected) {
                note = tr("Saturated flux observer active");
                color = "positiveText";
            } else {
                note = offer ? tr("Run motor detection first. Leave the shaft free to turn.") :
                               tr("This firmware has no flux observer detection.");
                color = "normalText";
            }
        } else if (!selected) {
            note = offer ? tr("Run detection with the shaft free to turn.") :
                           tr("This firmware has no HFI Saturation detection. Enter the values by hand, "
                              "from a detection on the same motor and controller type with firmware that "
                              "has it.");
            color = "normalText";
        } else if (sensorMode == SatDetect::sensorMode && !SatDetect::referenceFits(p)) {
            note = offer ? tr("Check the measured reference and absolute current limit or run detection again.") :
                           tr("Check the measured reference and absolute current limit.");
        } else if (sensorMode == SatDetect::sensorMode && !SatDetect::loadCovered(p)) {
            QString load = QString::number(p->getParamDouble("foc_hfi_sat_load"), 'f', 1);
            note = offer ? tr("The current limit is above the %1 A of the detection. Run detection again.").arg(load) :
                           tr("The current limit is above the %1 A of the detection.").arg(load);
        } else if (pending) {
            note = tr("Press Write to save.");
        } else if (sensorMode == SatDetect::sensorMode) {
            note = tr("HFI Saturation active");
            color = "positiveText";
        } else {
            note = tr("Profile saved. Select HFI Saturation in General.");
            color = "normalText";
        }
    }

    mNoteLabel->setText(note);
    mNoteLabel->setStyleSheet(QString("color: %1;").arg(Utility::getAppHexColor(color)));
}

void SatDetectWidget::setStatus(const QString &text, const QString &color)
{
    mStatusLabel->setStyleSheet(color.isEmpty() ? QString() :
                                                  QString("color: %1;").arg(Utility::getAppHexColor(color)));
    mStatusLabel->setText(text);
    mStatusLabel->setVisible(!text.isEmpty());
}
