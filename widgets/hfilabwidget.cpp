// SPDX-License-Identifier: GPL-3.0-or-later
// HFI Saturation calibration on the FOC page.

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

void HfiLabWidget::setVesc(VescInterface *vesc)
{
    if (mVesc || !vesc) {
        return;
    }

    mVesc = vesc;
    mRunner = new HfiLabRunner(mVesc->commands(), this);

    connect(mRunner, &HfiLabRunner::phaseChanged, this, &HfiLabWidget::updateUi);
    connect(mRunner, &HfiLabRunner::statusRead, this, &HfiLabWidget::checkStopped);
    connect(mRunner, &HfiLabRunner::finished, this, &HfiLabWidget::finished);
    connect(mRunner, &HfiLabRunner::failed, this, &HfiLabWidget::failed);
    connect(mRunner, &HfiLabRunner::ignored, this, [this](QString reason) {
        mVesc->emitStatusMessage(reason, false);
    });

    connect(mVesc->commands(), &Commands::hfiLabChanged, this, &HfiLabWidget::updateUi);
    connect(mVesc->mcConfig(), &ConfigParams::paramChanged, this, [this](QObject *src, QString name) {
        (void)src;
        if (name.startsWith("foc_hfi_sat_") || name == "foc_sensor_mode" ||
                name.startsWith("l_current_") || name == "l_abs_current_max") {
            updateUi();
        }
    });
    connect(mVesc->mcConfig(), &ConfigParams::changedParamsChanged, this, &HfiLabWidget::updateUi);

    reloadParams();
}

/**
 * @brief HfiLabWidget::reloadParams
 * The motor configuration was loaded again, which is also when the additions of the HFI Lab firmware
 * are made to it or taken away again.
 */
void HfiLabWidget::reloadParams()
{
    bool show = mVesc && HfiLab::hasOverlay(mVesc->mcConfig());
    setVisible(show);

    // Nothing of the device that was connected before is left
    if (!show) {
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

    QMessageBox box(QMessageBox::Warning, tr("Calibrate HFI Saturation"),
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
    if (!mRunner->start(HfiLab::OpCalibrate)) {
        setStatus(tr("Could not start calibration."), "dangerText");
        return;
    }

    mElapsed.start();
    mElapsedTimer.start();
}

void HfiLabWidget::finished(HFI_SAT_STATUS status)
{
    mElapsedTimer.stop();
    QStringList fields;
    if (status.peak > 0) {
        fields << tr("Peak  %1 A").arg(status.peak, 0, 'f', 2);
    }
    if (status.snr > 0) {
        fields << tr("SNR  %1").arg(status.snr, 0, 'f', 1);
        fields << tr("Saliency  %1%").arg(100.0 * status.saliency, 0, 'f', 1);
    }
    mResultLabel->setText(fields.join("    ·    "));
    mResultLabel->setVisible(!fields.isEmpty());

    if (status.state == HfiLab::StateSuccess) {
        if (!HfiLab::applyProfile(mVesc->mcConfig(), status)) {
            setStatus(tr("Could not apply the calibration."), "dangerText");
        }
        return;
    }

    if (status.fault != FAULT_CODE_NONE) {
        setStatus(Commands::faultToStr(mc_fault_code(status.fault)), "dangerText");
        return;
    }

    switch (status.result) {
    case 1:
        setStatus(tr("Calibration stopped."));
        break;
    case 3:
        setStatus(tr("Too little movement. Check that the shaft turns freely."), "dangerText");
        break;
    case 4:
        setStatus(tr("Ambiguous result. Try a different starting position."), "dangerText");
        break;
    case 10:
        setStatus(tr("Current or voltage limit reached. Check motor settings and connections."), "dangerText");
        break;
    default:
        setStatus(tr("Calibration failed (%1).").arg(HfiLab::resultName(status.result)), "dangerText");
        break;
    }
}

// A lost or delayed reply can leave the controller busy after a stop.
// Only check status here. Never repeat the calibration request.
void HfiLabWidget::checkStopped()
{
    if (mRunner->controllerBusy()) {
        QTimer::singleShot(500, this, [this]() {
            if (mRunner->controllerBusy()) {
                mRunner->readStatus();
            }
        });
    }
}

void HfiLabWidget::failed(int op, QString reason)
{
    mElapsedTimer.stop();
    setStatus(reason, "dangerText");
    if (op != HfiLab::OpStatus) {
        checkStopped();
    }
}

void HfiLabWidget::updateUi()
{
    if (!mVesc || !mRunner || !HfiLab::hasOverlay(mVesc->mcConfig())) {
        return;
    }

    // Only over USB to the HFI Lab firmware itself
    bool active = mVesc->commands()->hfiLab();
    bool idle = mRunner->phase() == HfiLabRunner::Idle;
    ConfigParams *p = mVesc->mcConfig();
    ConfigParams *saved = p->getReference();
    int sensorMode = p->getParamEnum("foc_sensor_mode");
    int storedMode = saved ? saved->getParamEnum("foc_sensor_mode") : sensorMode;
    bool sensorOk = storedMode == 0 || storedMode == HfiLab::sensorMode;
    bool canStart = active && idle && sensorOk && !mRunner->controllerBusy();
    bool selected = p->getParamInt("foc_hfi_sat_mode") > 0;
    bool pending = false;
    for (const QString &name: p->getChangedParams()) {
        if (name.startsWith("foc_hfi_sat_") || name == "foc_sensor_mode") {
            pending = true;
            break;
        }
    }

    bool running = mRunner->phase() == HfiLabRunner::Running;
    bool stopping = mRunner->phase() == HfiLabRunner::Stopping;
    bool busy = running || stopping || mRunner->controllerBusy();
    mCalibrateButton->setEnabled(canStart);
    mCalibrateButton->setVisible(!busy);
    mStopButton->setVisible(busy && active);
    mStopButton->setEnabled(active && !stopping);
    mProgress->setVisible(!idle);

    QString note;
    QString color = "warningText";
    if (!active) {
        note = tr("Connect by USB to calibrate.");
    } else if (running) {
        note = tr("Calibrating…");
        color = "normalText";
    } else if (stopping) {
        mElapsedTimer.stop();
        note = tr("Stopping…");
    } else if (mRunner->controllerBusy()) {
        note = tr("Controller busy.");
    } else if (!sensorOk) {
        note = tr("Select Sensorless in General and press Write first.");
    } else if (!selected) {
        note = tr("Choose a method or calibrate with the shaft free to turn.");
        color = "normalText";
    } else if (sensorMode == HfiLab::sensorMode && !HfiLab::referenceFits(p)) {
        note = tr("Set Reference Current within the motor limits or calibrate.");
    } else if (sensorMode == HfiLab::sensorMode && p->getParamDouble("foc_hfi_sat_scale") < 0.30) {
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
