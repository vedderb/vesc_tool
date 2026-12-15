// SPDX-License-Identifier: GPL-3.0-or-later
// HFI Lab firmware: calibration and bench tests on the FOC HFI page.

#include "hfilabwidget.h"
#include "vescinterface.h"
#include "utility.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

// What the firmware does with the motor, for the texts that ask before it is powered
const double moveCurrent = 5.0;

QString capitalized(QString text)
{
    if (!text.isEmpty()) {
        text[0] = text.at(0).toUpper();
    }
    return text;
}

QString profileText(int mode, bool invert, double a, double b, double current)
{
    if (mode == 0) {
        return QString("<b>%1</b>").arg(HfiLab::profileModeName(0));
    }

    return QObject::tr("<b>%1</b>, %2, a = %3, b = %4, normalized with %5 A").
            arg(HfiLab::profileModeName(mode), invert ? QObject::tr("inverted") : QObject::tr("not inverted")).
            arg(a, 0, 'g', 6).arg(b, 0, 'g', 6).arg(current, 0, 'f', 1);
}

}

HfiLabWidget::HfiLabWidget(QWidget *parent) : QGroupBox(parent)
{
    mVesc = nullptr;
    mRunner = nullptr;

    setTitle(tr("HFI Saturation Calibration and Bench Tests"));

    mProfileLabel = new QLabel(this);
    mProfileLabel->setWordWrap(true);
    mProfileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    QLabel *intro = new QLabel(this);
    intro->setWordWrap(true);
    intro->setText(tr("Secure the motor and leave the shaft free. Recalibrate after changing motors. "
                      "Only the two test moves use a %1 A q-axis limit.").arg(moveCurrent, 0, 'f', 0));

    mCalibrateButton = new QPushButton(Utility::getIcon("icons/Circled Play-96.png"), tr("Calibrate..."), this);
    mCalibrateButton->setToolTip(tr("Find the profile of the motor with the shaft free to turn. "
                                    "The motor can turn several revolutions."));
    mScanButton = new QPushButton(tr("Scan..."), this);
    mScanButton->setToolTip(tr("Find the rotor angle with injected pulses while the motor stands still."));
    mForwardButton = new QPushButton(tr("Move Forward..."), this);
    mForwardButton->setToolTip(tr("Request one electrical revolution forward with at most %1 A of q-axis current.").
                               arg(moveCurrent, 0, 'f', 0));
    mBackwardButton = new QPushButton(tr("Move Backward..."), this);
    mBackwardButton->setToolTip(tr("Request one electrical revolution backward with at most %1 A of q-axis current.").
                                arg(moveCurrent, 0, 'f', 0));
    mStatusButton = new QPushButton(Utility::getIcon("icons/Refresh-96.png"), tr("Read Status"), this);
    mStatusButton->setToolTip(tr("Read the state, the profile and the last result of the controller. "
                                 "This does not power the motor."));
    mStopButton = new QPushButton(Utility::getIcon("icons/Stop Sign-96.png"), tr("Stop Test"), this);
    mStopButton->setToolTip(tr("Stop the calibration, scan or test move. Use the motor controls to stop a normal motor command."));

    mProgress = new QProgressBar(this);
    mProgress->setRange(0, 0);
    mProgress->setTextVisible(false);
    mProgress->setFixedWidth(120);
    mProgress->setVisible(false);

    mStatusLabel = new QLabel(this);
    mStatusLabel->setWordWrap(true);
    mStatusLabel->setTextFormat(Qt::RichText);

    mResultLabel = new QLabel(this);
    mResultLabel->setWordWrap(true);
    mResultLabel->setTextFormat(Qt::RichText);
    mResultLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    mResultLabel->setVisible(false);

    mNoteLabel = new QLabel(this);
    mNoteLabel->setWordWrap(true);
    mNoteLabel->setVisible(false);

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addWidget(mCalibrateButton);
    buttons->addWidget(mScanButton);
    buttons->addWidget(mForwardButton);
    buttons->addWidget(mBackwardButton);
    buttons->addWidget(mStatusButton);
    buttons->addStretch();
    buttons->addWidget(mStopButton);

    QHBoxLayout *status = new QHBoxLayout;
    status->setSpacing(8);
    status->addWidget(mProgress);
    status->addWidget(mStatusLabel, 1);

    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(10, 10, 10, 10);
    l->setSpacing(8);
    l->addWidget(mProfileLabel);
    l->addWidget(intro);
    l->addLayout(buttons);
    l->addWidget(mNoteLabel);
    l->addLayout(status);
    l->addWidget(mResultLabel);

    connect(mCalibrateButton, &QPushButton::clicked, this, [this]() { startClicked(HfiLab::OpCalibrate); });
    connect(mScanButton, &QPushButton::clicked, this, [this]() { startClicked(HfiLab::OpScan); });
    connect(mForwardButton, &QPushButton::clicked, this, [this]() { startClicked(HfiLab::OpForward); });
    connect(mBackwardButton, &QPushButton::clicked, this, [this]() { startClicked(HfiLab::OpBackward); });

    connect(mStatusButton, &QPushButton::clicked, this, [this]() {
        if (mRunner && mRunner->readStatus()) {
            setStatus(tr("Reading the status..."));
        }
    });

    connect(mStopButton, &QPushButton::clicked, this, [this]() {
        if (mRunner) {
            mRunner->stop();
        }
    });

    mElapsedTimer.setInterval(250);
    connect(&mElapsedTimer, &QTimer::timeout, this, [this]() {
        if (mRunner && mRunner->phase() == HfiLabRunner::Running) {
            setStatus(tr("%1 running, %2 s. Stop ends it.").
                      arg(capitalized(HfiLab::opName(mRunner->op()))).arg(mElapsed.elapsed() / 1000));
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
    connect(mRunner, &HfiLabRunner::statusRead, this, &HfiLabWidget::statusRead);
    connect(mRunner, &HfiLabRunner::finished, this, &HfiLabWidget::finished);
    connect(mRunner, &HfiLabRunner::failed, this, &HfiLabWidget::failed);
    connect(mRunner, &HfiLabRunner::ignored, this, [this](QString reason) {
        mVesc->emitStatusMessage(reason, false);
    });

    connect(mVesc->commands(), &Commands::hfiLabChanged, this, &HfiLabWidget::updateUi);
    connect(mVesc->mcConfig(), &ConfigParams::paramChanged, this, [this](QObject *src, QString name) {
        (void)src;
        if (name.startsWith("foc_hfi_sat_")) {
            updateProfile();
        } else if (name == "foc_sensor_mode") {
            updateUi();
        }
    });
    connect(mVesc->mcConfig(), &ConfigParams::changedParamsChanged, this, &HfiLabWidget::updateProfile);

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
        mStatusLabel->clear();
        mResultLabel->clear();
        mResultLabel->setVisible(false);
    }

    updateProfile();
    updateUi();
}

void HfiLabWidget::startClicked(int op)
{
    if (!mVesc || !mRunner || !mVesc->commands()->hfiLab()) {
        return;
    }

    if (!confirm(op)) {
        return;
    }

    mResultLabel->clear();
    mResultLabel->setVisible(false);

    // The connection can be gone since the question was asked
    if (!mRunner->start(op)) {
        setStatus(tr("The %1 was not started.").arg(HfiLab::opName(op)), "dangerText");
        return;
    }

    mElapsed.start();
    mElapsedTimer.start();
}

/**
 * @brief HfiLabWidget::confirm
 * Say what the operation does with the motor and ask if it is to be started. Every operation asks
 * every time.
 */
bool HfiLabWidget::confirm(int op)
{
    QString safety = tr("<p><b>Secure the unloaded motor and keep the shaft clear.</b> "
                        "Keep the battery disconnect within reach.</p>");
    QString pulses = tr("At the maximum 31 A calibration reference, the scan targets about 19 A. "
                        "The actual pulse current depends on the motor. The firmware stops the scan "
                        "above 28 A measured at the sample points.");
    QString stop = tr("<p>Use Stop to cancel. The controller also stops if the USB heartbeat is lost.</p>");

    QString title, text, info, button;

    switch (op) {
    case HfiLab::OpCalibrate: {
        title = tr("Calibrate HFI Saturation");
        text = tr("The calibration powers the motor and can turn it several revolutions.");
        button = tr("Power Motor and Calibrate");
        info = safety +
                tr("<p>The controller chooses from six methods. It can apply a slow field, short q-axis "
                   "pulses up to 21 A or a rotating field. %1</p>"
                   "<p>Calibration uses the controller’s stored resistance, inductance, Lq − Ld and "
                   "flux linkage. Check them before starting.</p>").arg(pulses);

        const QStringList motorParams = {"foc_motor_r", "foc_motor_l", "foc_motor_ld_lq_diff",
                                         "foc_motor_flux_linkage"};
        const QStringList changed = mVesc->mcConfig()->getChangedParams();
        for (const QString &name: motorParams) {
            if (changed.contains(name)) {
                info += tr("<p><b>The motor parameters were changed here and are not written.</b> The "
                           "calibration uses the ones that are stored on the controller.</p>");
                break;
            }
        }

        info += tr("<p>A successful calibration selects HFI Saturation here. Write the motor configuration "
                   "to save it on the controller.</p>") + stop;
    } break;

    case HfiLab::OpScan:
        title = tr("Scan");
        text = tr("The scan powers the motor while it stands still.");
        button = tr("Power Motor and Scan");
        info = safety +
                tr("<p>The motor is not turned on purpose, but it can twitch or turn. %1</p>").arg(pulses) +
                stop;
        break;

    case HfiLab::OpForward:
    case HfiLab::OpBackward:
        title = op == HfiLab::OpForward ? tr("Move Forward") : tr("Move Backward");
        text = op == HfiLab::OpForward ?
                    tr("The motor will try to turn one electrical revolution forward.") :
                    tr("The motor will try to turn one electrical revolution backward.");
        button = tr("Power Motor and Move");
        info = safety +
                tr("<p>One electrical revolution is one revolution of the shaft divided by the number of pole "
                   "pairs. The motor is driven with at most %1 A of q-axis current while the pulses are "
                   "injected, and it can turn further than that. %2</p>"
                   "<p>The move needs a calibrated profile on the controller.</p>").
                arg(moveCurrent, 0, 'f', 0).arg(pulses) +
                stop;
        break;

    default:
        return false;
    }

    QMessageBox box(QMessageBox::Warning, title, text, QMessageBox::Cancel, this);
    box.setTextFormat(Qt::RichText);
    box.setInformativeText(info);
    QPushButton *go = box.addButton(button, QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    box.exec();

    return box.clickedButton() == go;
}

void HfiLabWidget::statusRead(HFI_SAT_STATUS status)
{
    showResult(status);

    QString text = tr("The controller is %1.").arg(HfiLab::stateName(status.state));
    if (status.op == HfiLab::OpStop) {
        text.prepend(tr("Stop sent. "));
    }

    if (status.result != HfiLab::resultOk) {
        text += tr(" Last result: %1.").arg(HfiLab::resultName(status.result));
    }

    setStatus(text, status.state == HfiLab::StateFailed ? "dangerText" : "");
}

void HfiLabWidget::finished(HFI_SAT_STATUS status)
{
    mElapsedTimer.stop();
    showResult(status);

    QString name = capitalized(HfiLab::opName(status.op));

    if (status.state != HfiLab::StateSuccess) {
        QString text = tr("%1 failed: %2.").arg(name, HfiLab::resultName(status.result));
        if (status.fault != FAULT_CODE_NONE) {
            text += " " + Commands::faultToStr(mc_fault_code(status.fault)) + ".";
        }

        if (status.op == HfiLab::OpCalibrate) {
            text += tr(" The motor configuration was not changed.");
        }

        setStatus(text, "dangerText");
    } else if (status.op != HfiLab::OpCalibrate) {
        setStatus(tr("%1 done.").arg(name), "positiveText");
    } else if (HfiLab::applyProfile(mVesc->mcConfig(), status)) {
        setStatus(tr("Calibration complete."), "positiveText");
    } else {
        setStatus(tr("Calibration done, but the profile could not be put into the motor configuration."),
                  "dangerText");
    }
}

void HfiLabWidget::failed(int op, QString reason)
{
    mElapsedTimer.stop();
    setStatus(tr("%1: %2").arg(capitalized(HfiLab::opName(op)), reason), "dangerText");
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
    bool calibrated = p->getParamInt("foc_hfi_sat_mode") > 0;
    bool pending = false;
    for (const QString &name: p->getChangedParams()) {
        if (name.startsWith("foc_hfi_sat_") || name == "foc_sensor_mode") {
            pending = true;
            break;
        }
    }
    bool ready = canStart && calibrated && !pending;

    mCalibrateButton->setEnabled(canStart);
    mScanButton->setEnabled(canStart);
    mForwardButton->setEnabled(ready);
    mBackwardButton->setEnabled(ready);
    mStatusButton->setEnabled(active && idle);
    mStopButton->setEnabled(active);
    mProgress->setVisible(!idle);

    if (mRunner->phase() == HfiLabRunner::Running) {
        setStatus(tr("%1 running. Stop ends it.").arg(capitalized(HfiLab::opName(mRunner->op()))));
    } else if (mRunner->phase() == HfiLabRunner::Stopping) {
        mElapsedTimer.stop();
        setStatus(tr("Stopping..."));
    }

    QString note;
    if (!active) {
        note = tr("The calibration and the tests need a direct USB connection to the controller. They are "
                  "not available over CAN, TCP, UDP or Bluetooth.");
    } else if (mRunner->controllerBusy() && idle) {
        note = tr("The controller has not reported that the last operation ended. Read the status until it "
                  "is not busy any longer.");
    } else if (!sensorOk) {
        note = tr("Under General, select Sensorless and write the motor configuration. "
                  "Then return here and calibrate. Calibration selects HFI Saturation for you.");
    } else if (!calibrated) {
        note = tr("Run Calibrate using the stored motor measurements. It selects HFI Saturation "
                  "and fills in the profile. Then press Write.");
    } else if (pending && sensorMode == HfiLab::sensorMode) {
        note = tr("Press Write to save HFI Saturation and the profile on the controller.");
    } else if (ready && sensorMode == HfiLab::sensorMode) {
        note = tr("HFI Saturation is selected on the controller. Normal motor controls use this profile.");
    }

    mNoteLabel->setText(note);
    mNoteLabel->setStyleSheet(QString("color: %1;").arg(
                                  Utility::getAppHexColor(ready ? "positiveText" : "warningText")));
    mNoteLabel->setVisible(!note.isEmpty());
}

// What is in the motor configuration that is being edited, which the calibration fills in
void HfiLabWidget::updateProfile()
{
    if (!mVesc || !HfiLab::hasOverlay(mVesc->mcConfig())) {
        return;
    }

    ConfigParams *p = mVesc->mcConfig();
    QString text = tr("Profile in the motor configuration: %1").
            arg(profileText(p->getParamInt("foc_hfi_sat_mode"), p->getParamBool("foc_hfi_sat_invert"),
                            p->getParamDouble("foc_hfi_sat_a"), p->getParamDouble("foc_hfi_sat_b"),
                            p->getParamDouble("foc_hfi_sat_current")));

    const QStringList changed = p->getChangedParams();
    const QStringList profile = HfiLab::paramNames().mid(0, 5);
    for (const QString &name: profile) {
        if (changed.contains(name)) {
            text += QString(" <span style=\"color: %1;\">%2</span>").
                    arg(Utility::getAppHexColor("warningText"), tr("(not written to the controller)"));
            break;
        }
    }

    mProfileLabel->setText(text);
    updateUi();
}

void HfiLabWidget::setStatus(const QString &text, const QString &color)
{
    mStatusLabel->setStyleSheet(color.isEmpty() ? QString() :
                                                  QString("color: %1;").arg(Utility::getAppHexColor(color)));
    mStatusLabel->setText(text);
}

void HfiLabWidget::showResult(const HFI_SAT_STATUS &status)
{
    QString text;
    if (status.op != HfiLab::OpCalibrate) {
        text = tr("Controller profile %1<br>").
                arg(profileText(status.profileMode, status.invert, status.a, status.b, status.current));
    }
    text += tr("Angle %1°, peak current %2 A, SNR %3, saliency %4, travel %5°<br>").
            arg(status.angle, 0, 'f', 1).arg(status.peak, 0, 'f', 2).arg(status.snr, 0, 'f', 1).
            arg(status.saliency, 0, 'f', 3).arg(status.travel, 0, 'f', 1);
    text += tr("Hall %1, fault %2").arg(status.hall).arg(Commands::faultToStr(mc_fault_code(status.fault)));

    mResultLabel->setText(text);
    mResultLabel->setVisible(true);
}
