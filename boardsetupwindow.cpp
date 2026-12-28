#include "boardsetupwindow.h"
#include "ui_boardsetupwindow.h"
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QProcess>
#include <QStandardPaths>
#include <QTextDocumentFragment>
#include <cmath>
#include "fwarchive.h"
#include "utility.h"

namespace {
// The values a run sets, which are read back and compared at its end
const QStringList mcVerify = {"l_current_max", "l_current_min", "l_abs_current_max", "l_in_current_max",
                              "l_in_current_min", "foc_temp_comp", "foc_motor_r", "foc_motor_l",
                              "foc_motor_flux_linkage", "foc_current_kp", "foc_current_ki", "foc_observer_gain",
                              "foc_sensor_mode", "m_invert_direction"};
const QStringList appVerify = {"app_to_use", "controller_id", "can_baud_rate", "can_status_msgs_r1",
                               "app_ppm_conf.multi_esc", "app_adc_conf.multi_esc", "app_chuk_conf.multi_esc"};

QString fwText(int major, int minor)
{
    return QString("%1.%2").arg(major).arg(minor, 2, 10, QLatin1Char('0'));
}

QString fwText(const FW_RX_PARAMS &fw)
{
    return fwText(fw.major, fw.minor) + (fw.isTestFw > 0 ? QObject::tr(" beta %1").arg(fw.isTestFw) : QString());
}

QVector<double> paramValues(ConfigParams *conf, const QStringList &names)
{
    QVector<double> res;
    for (const QString &name: names) {
        ConfigParam *p = conf->getParam(name);
        res.append(p->type == CFG_T_DOUBLE ? p->valDouble : p->valInt);
    }
    return res;
}

QString counted(int n, const QString &one, const QString &many)
{
    return QString("%1 %2").arg(n).arg(n == 1 ? one : many);
}

// The second motor of a dual controller answers on the next id, with the last byte of the UUID one higher
bool sameMcu(const FW_RX_PARAMS &a, const FW_RX_PARAMS &b)
{
    QByteArray second = a.uuid;
    if (!second.isEmpty()) {
        second[second.size() - 1] = second.at(second.size() - 1) + 1;
    }
    return a.hw == b.hw && (a.uuid == b.uuid || second == b.uuid);
}
}

BoardSetupWindow::BoardSetupWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::BoardSetupWindow)
{
    ui->setupUi(this);

    mStep = 0;
    mRunning = false;
    mStop = false;
    mStatusInfoTime = 0;

    // The run decides which device it talks to, and does not use the configurations of packages
    mVesc = new VescInterface(this);
    mVesc->setBlockFwSwap(true);
    mVesc->setIgnoreCustomConfigs(true);
    mVesc->fwConfig()->loadParamsXml(Utility::configPath("fw.xml"));
    Utility::configLoadLatest(mVesc);

    // The files are read as configurations of the firmware of this VESC Tool
    QPair<int, int> latest = Utility::configLatestSupported();
    QString fw = fwText(latest.first, latest.second);
    mMcTarget = new ConfigParams(this);
    mAppTarget = new ConfigParams(this);
    mMcTarget->loadParamsXml(Utility::configPath(fw + "/parameters_mcconf.xml"));
    mAppTarget->loadParamsXml(Utility::configPath(fw + "/parameters_appconf.xml"));

    ui->refreshButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->scanButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->downloadButton->setIcon(Utility::getIcon("icons/Download-96.png"));
    ui->motorFileButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->appFileButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->reportButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->versionLabel->setText(tr("VESC Tool %1").arg(QString::number(VT_VERSION, 'f', 2)));
    Utility::setSpinUnit(ui->tcBox);

    mStatusLabel = new QLabel(this);
    ui->statusBar->addPermanentWidget(mStatusLabel);

    const QStringList names = {tr("Connect"), tr("Scan CAN bus"), tr("Firmware"), tr("Motor configuration"),
                               tr("Motor detection"), tr("Motor direction"), tr("Input"), tr("Store and verify")};
    for (int i = 0;i < names.size();i++) {
        Step s;
        s.frame = new QFrame;
        s.frame->setObjectName(QString("step%1").arg(i + 1));
        s.frame->setProperty("step", true);
        s.frame->setProperty("slim", true);
        s.frame->setFixedHeight(26);
        s.mark = new QLabel(QString::number(i + 1));
        s.mark->setAlignment(Qt::AlignCenter);
        s.mark->setProperty("mark", true);
        s.status = new QLabel;
        s.status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        s.status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        s.status->setProperty("muted", true);
        s.bar = new QProgressBar;
        s.bar->setRange(0, 1000);
        s.bar->setFixedSize(130, 14);
        s.bar->hide();

        QHBoxLayout *l = new QHBoxLayout(s.frame);
        l->setContentsMargins(6, 0, 10, 0);
        l->setSpacing(8);
        l->addWidget(s.mark);
        l->addWidget(new QLabel(names.at(i)));
        l->addWidget(s.status, 1);
        l->addWidget(s.bar);
        ui->stepsLayout->addWidget(s.frame);
        mSteps.append(s);
    }

    connect(mVesc, SIGNAL(statusMessage(QString,bool)),
            this, SLOT(showStatusInfo(QString,bool)));
    connect(mVesc, SIGNAL(messageDialog(QString,QString,bool,bool)),
            this, SLOT(showMessageDialog(QString,QString,bool,bool)));
    connect(mVesc, SIGNAL(fwUploadStatus(QString,double,bool)),
            this, SLOT(fwUploadStatus(QString,double,bool)));
    connect(mVesc, SIGNAL(fwArchiveDlProgress(QString,double)),
            this, SLOT(fwArchiveDlProgress(QString,double)));

    mTimer = new QTimer(this);
    connect(mTimer, SIGNAL(timeout()),
            this, SLOT(timerSlot()));
    mTimer->start(20);

    for (QGroupBox *box: {ui->firmwareBox, ui->motorsBox, ui->inputBox}) {
        connect(box, &QGroupBox::toggled, this, &BoardSetupWindow::updateSteps);
    }

    loadSettings();
    updateSteps();
    updatePack();
    clearDevices();
    setResult(tr("Ready"), false, false);

    QTimer::singleShot(0, this, [this]() { Utility::checkVersion(mVesc); });
}

BoardSetupWindow::~BoardSetupWindow()
{
    delete ui;
}

// The window is not deleted when the application ends, so the settings are stored here
void BoardSetupWindow::closeEvent(QCloseEvent *event)
{
    if (mRunning) {
        on_stopButton_clicked();
        event->ignore();
        return;
    }

    saveSettings();
    event->accept();
}

void BoardSetupWindow::loadSettings()
{
    restoreGeometry(mSettings.value("boardsetup/geometry").toByteArray());

    on_refreshButton_clicked();
    ui->portBox->setCurrentIndex(qMax(0, ui->portBox->findData(mSettings.value("boardsetup/port"))));

    // Files in the working directory come first, so that a folder with the tool and its files is a complete setup
    QStringList motorFiles = QDir::current().entryList({"motor_settings*.xml"}, QDir::Files);
    QStringList appFiles = QDir::current().entryList({"app_settings*.xml"}, QDir::Files);
    loadMotorFile(motorFiles.isEmpty() ? mSettings.value("boardsetup/motorFile").toString() :
                                         QDir::current().absoluteFilePath(motorFiles.first()));
    loadAppFile(appFiles.isEmpty() ? mSettings.value("boardsetup/appFile").toString() :
                                     QDir::current().absoluteFilePath(appFiles.first()));

    ui->firmwareBox->setChecked(mSettings.value("boardsetup/firmware", true).toBool());
    ui->skipBox->setChecked(mSettings.value("boardsetup/skipCurrent", true).toBool());
    ui->bootloaderBox->setChecked(mSettings.value("boardsetup/bootloader", true).toBool());
    ui->motorsBox->setChecked(mSettings.value("boardsetup/motors", true).toBool());
    ui->tolSlider->setValue(mSettings.value("boardsetup/tolerance", 10).toInt());
    ui->tcBox->setValue(mSettings.value("boardsetup/currentTc", 1000).toInt());
    ui->gainBox->setCurrentIndex(mSettings.value("boardsetup/observerGain", 0).toInt());
    ui->dirBox->setCurrentIndex(mSettings.value("boardsetup/direction", 0).toInt());
    ui->inputBox->setChecked(mSettings.value("boardsetup/input", true).toBool());
    ui->reportBox->setChecked(mSettings.value("boardsetup/report", false).toBool());
    ui->reportEdit->setText(mSettings.value("boardsetup/reportDir", QStandardPaths::writableLocation(
                                                QStandardPaths::DocumentsLocation)).toString());

    int inverted = mSettings.value("boardsetup/inverted", 0).toInt();
    QList<QPushButton*> inv = ui->invFrame->findChildren<QPushButton*>();
    for (int i = 0;i < inv.size();i++) {
        inv.at(i)->setChecked(inverted & (1 << i));
    }

    on_tolSlider_valueChanged(ui->tolSlider->value());
    on_dirBox_currentIndexChanged(ui->dirBox->currentIndex());
}

void BoardSetupWindow::saveSettings()
{
    int inverted = 0;
    QList<QPushButton*> inv = ui->invFrame->findChildren<QPushButton*>();
    for (int i = 0;i < inv.size();i++) {
        inverted |= inv.at(i)->isChecked() << i;
    }

    mSettings.setValue("boardsetup/geometry", saveGeometry());
    mSettings.setValue("boardsetup/port", ui->portBox->currentData());
    mSettings.setValue("boardsetup/motorFile", ui->motorFileEdit->toolTip());
    mSettings.setValue("boardsetup/appFile", ui->appFileEdit->toolTip());
    mSettings.setValue("boardsetup/firmware", ui->firmwareBox->isChecked());
    mSettings.setValue("boardsetup/skipCurrent", ui->skipBox->isChecked());
    mSettings.setValue("boardsetup/bootloader", ui->bootloaderBox->isChecked());
    mSettings.setValue("boardsetup/tolerance", ui->tolSlider->value());
    mSettings.setValue("boardsetup/currentTc", ui->tcBox->value());
    mSettings.setValue("boardsetup/observerGain", ui->gainBox->currentIndex());
    mSettings.setValue("boardsetup/direction", ui->dirBox->currentIndex());
    mSettings.setValue("boardsetup/inverted", inverted);
    mSettings.setValue("boardsetup/report", ui->reportBox->isChecked());
    mSettings.setValue("boardsetup/reportDir", ui->reportEdit->text());

    // A step that is off for want of a file comes back on with the file
    if (!mMotorPath.isEmpty()) {
        mSettings.setValue("boardsetup/motors", ui->motorsBox->isChecked());
    }
    if (!mAppPath.isEmpty()) {
        mSettings.setValue("boardsetup/input", ui->inputBox->isChecked());
    }
}

void BoardSetupWindow::timerSlot()
{
    if (mStatusInfoTime) {
        mStatusInfoTime--;
        if (!mStatusInfoTime) {
            Utility::setStyleProperty(mStatusLabel, "state", "");
        }
    } else {
        QString str = mVesc->getConnectedPortName();
        if (str != mStatusLabel->text()) {
            mStatusLabel->setText(str);
        }
    }

    if (mRunning) {
        int s = mRunTime.elapsed() / 1000;
        QString text = tr("Running · %1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
        if (text != ui->resultLabel->text()) {
            ui->resultLabel->setText(text);
        }
    }
}

void BoardSetupWindow::showStatusInfo(QString info, bool isGood)
{
    Utility::setStyleProperty(mStatusLabel, "state", isGood ? "ok" : "bad");
    mStatusInfoTime = 80;
    mStatusLabel->setText(info);
}

// What the interface would say in a dialog is a line of the log here, so that nothing has to be clicked away
void BoardSetupWindow::showMessageDialog(const QString &title, const QString &msg, bool isGood, bool richText)
{
    (void)richText;

    // Said once when every motor brings the same message
    QString text = title + ": " + QTextDocumentFragment::fromHtml(msg).toPlainText().simplified();
    if (mLog.isEmpty() || !mLog.last().endsWith(text)) {
        log(text, !isGood);
    }
}

void BoardSetupWindow::fwUploadStatus(const QString &status, double progress, bool isOngoing)
{
    Step &s = mSteps[mStep];
    if (isOngoing && s.bar->isVisible()) {
        s.bar->setValue(progress * 1000.0);
        s.status->setText(status);
    }
}

void BoardSetupWindow::fwArchiveDlProgress(QString msg, double prog)
{
    int value = std::isfinite(prog) ? qBound(0.0, prog, 1.0) * 1000.0 : 0;
    ui->packLabel->setText(msg);
    ui->packBar->setValue(value);
    if (mRunning) {
        mSteps[mStep].bar->setValue(value);
    }
}

void BoardSetupWindow::on_refreshButton_clicked()
{
    QVariant last = ui->portBox->currentData();
    ui->portBox->clear();
    ui->portBox->addItem(tr("Auto"), "");
    foreach (auto &info, mVesc->listSerialPorts()) {
        auto port = info.value<VSerialInfo_t>();
        ui->portBox->addItem(port.name, port.systemPath);
    }
    ui->portBox->addItem(tr("Virtual VESC"), "virtual");
    ui->portBox->setCurrentIndex(qMax(0, ui->portBox->findData(last)));
}

void BoardSetupWindow::on_motorFileButton_clicked()
{
    QString path = QFileDialog::getOpenFileName(this, tr("Choose the motor configuration file"),
                                                QFileInfo(ui->motorFileEdit->toolTip()).path(),
                                                tr("Xml files (*.xml)"));
    if (!path.isNull()) {
        loadMotorFile(path);
    }
}

void BoardSetupWindow::on_appFileButton_clicked()
{
    QString path = QFileDialog::getOpenFileName(this, tr("Choose the app configuration file"),
                                                QFileInfo(ui->appFileEdit->toolTip()).path(),
                                                tr("Xml files (*.xml)"));
    if (!path.isNull()) {
        loadAppFile(path);
    }
}

void BoardSetupWindow::on_reportButton_clicked()
{
    QString path = QFileDialog::getExistingDirectory(this, tr("Choose the folder for the reports"),
                                                     ui->reportEdit->text());
    if (!path.isNull()) {
        ui->reportEdit->setText(path);
    }
}

void BoardSetupWindow::on_downloadButton_clicked()
{
    setLocked(true);
    if (!downloadPack()) {
        showStatusInfo(tr("The firmware could not be downloaded"), false);
    }
    setLocked(false);
}

// The motor steps need a motor file and the input step an app file
void BoardSetupWindow::on_motorsBox_toggled(bool checked)
{
    if (checked && mMotorPath.isEmpty()) {
        ui->motorsBox->setChecked(false);
    }
    ui->spinNote->setVisible(ui->motorsBox->isChecked());
}

void BoardSetupWindow::on_inputBox_toggled(bool checked)
{
    if (checked && mAppPath.isEmpty()) {
        ui->inputBox->setChecked(false);
    }
}

void BoardSetupWindow::on_tolSlider_valueChanged(int value)
{
    ui->tolLabel->setText(value < 100 ? QString("%1 %").arg(value) : tr("Off"));
}

void BoardSetupWindow::on_dirBox_currentIndexChanged(int index)
{
    ui->invTitle->setVisible(index == 1);
    ui->invFrame->setVisible(index == 1);
}

void BoardSetupWindow::on_scanButton_clicked()
{
    run(true);
}

void BoardSetupWindow::on_startButton_clicked()
{
    if (!mRunning && ui->startButton->isEnabled()) {
        run(false);
    }
}

// Every wait of a run ends at once without a port, except an upload, which ends at its next packet
void BoardSetupWindow::on_stopButton_clicked()
{
    fail(tr("Stopped"));
    mStop = true;
    ui->stopButton->setEnabled(false);
    mVesc->fwUploadCancel();
    if (mVesc->getFwUploadProgress() < 0.0) {
        mVesc->disconnectPort();
    }
}

void BoardSetupWindow::on_toolButton_clicked()
{
    saveSettings();
#ifndef Q_OS_IOS
    QString program = qApp->arguments()[0];
    qApp->quit();
    QProcess::startDetached(program, QStringList());
#endif
}

void BoardSetupWindow::loadMotorFile(QString path)
{
    QString note;
    mMotorPath.clear();

    // What the file leaves out is the default, not what an earlier file had
    QPair<int, int> latest = Utility::configLatestSupported();
    mMcTarget->loadParamsXml(Utility::configPath(fwText(latest.first, latest.second) + "/parameters_mcconf.xml"));

    if (path.isEmpty()) {
        note = tr("No motor file");
    } else if (!mMcTarget->loadXml(path, "MCConfiguration")) {
        note = tr("%1 is not a motor configuration").arg(QFileInfo(path).fileName());
    } else if (mMcTarget->getParamEnumName("motor_type") != "FOC") {
        note = tr("%1 is not for a FOC motor, which is the only type that is detected").arg(QFileInfo(path).fileName());
    } else {
        mMotorPath = path;
    }

    ui->motorFileEdit->setText(QFileInfo(path).fileName());
    ui->motorFileEdit->setToolTip(path);
    ui->motorsNote->setText(note);
    ui->motorsNote->setVisible(!note.isEmpty());
    ui->motorsBox->setChecked(!mMotorPath.isEmpty());
    updateSummary();
}

void BoardSetupWindow::loadAppFile(QString path)
{
    QString note = tr("Writes the app file to the board");
    int app = 0;
    mAppPath.clear();

    QPair<int, int> latest = Utility::configLatestSupported();
    mAppTarget->loadParamsXml(Utility::configPath(fwText(latest.first, latest.second) + "/parameters_appconf.xml"));

    if (path.isEmpty()) {
        note = tr("No app file");
    } else if (!mAppTarget->loadXml(path, "APPConfiguration")) {
        note = tr("%1 is not an app configuration").arg(QFileInfo(path).fileName());
    } else if ((app = mAppTarget->getParamEnum("app_to_use")) < 1 || app > 4) {
        note = tr("%1 uses the app %2. PPM, ADC and UART are supported.").
                arg(QFileInfo(path).fileName(), mAppTarget->getParamValueString("app_to_use"));
    } else {
        mAppPath = path;
    }

    ui->appFileEdit->setText(QFileInfo(path).fileName());
    ui->appFileEdit->setToolTip(path);
    ui->inputNote->setText(note);
    ui->inputBox->setChecked(!mAppPath.isEmpty());
    updateSummary();
}

// The values of the files that matter for a board, as rows of name and value. Values that belong together share
// a row.
void BoardSetupWindow::updateSummary()
{
    QLayoutItem *item;
    while ((item = ui->summaryLayout->takeAt(0))) {
        delete item->widget();
        delete item;
    }

    int row = 0;
    auto addRow = [this, &row](ConfigParams *conf, QString title, QStringList names) {
        QStringList values;
        for (const QString &name: names) {
            values.append(conf->getParamValueString(name));
        }

        QLabel *key = new QLabel(title.isEmpty() ? conf->getLongName(names.first()) : title);
        QLabel *value = new QLabel(values.join(" · "));
        key->setProperty("muted", true);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        for (auto l: {key, value}) {
            l->setProperty("kv", row == 0 ? "first" : "row");
        }
        ui->summaryLayout->addWidget(key, row, 0);
        ui->summaryLayout->addWidget(value, row, 1);
        row++;
    };

    if (!mMotorPath.isEmpty()) {
        addRow(mMcTarget, tr("Motor R, L, λ"), {"foc_motor_r", "foc_motor_l", "foc_motor_flux_linkage"});
        addRow(mMcTarget, "", {"foc_sensor_mode"});
        addRow(mMcTarget, tr("Motor Current"), {"l_current_max", "l_current_min"});
        addRow(mMcTarget, tr("Battery Current"), {"l_in_current_max", "l_in_current_min"});
        addRow(mMcTarget, tr("Battery Cutoff"), {"l_battery_cut_start", "l_battery_cut_end"});
    }

    if (!mAppPath.isEmpty()) {
        int app = mAppTarget->getParamEnum("app_to_use");
        addRow(mAppTarget, "", {"app_to_use"});

        if (app == 3 || app == 4) {
            addRow(mAppTarget, "", {"app_uart_baudrate"});
        }

        if (app == 1 || app == 4) {
            addRow(mAppTarget, "", {"app_ppm_conf.ctrl_type"});
            addRow(mAppTarget, tr("Pulselength Start, Center"), {"app_ppm_conf.pulse_start", "app_ppm_conf.pulse_center"});
            addRow(mAppTarget, "", {"app_ppm_conf.hyst"});
            addRow(mAppTarget, tr("Ramping Time"), {"app_ppm_conf.ramp_time_pos", "app_ppm_conf.ramp_time_neg"});
            if (mAppTarget->getParamBool("app_ppm_conf.tc")) {
                addRow(mAppTarget, "", {"app_ppm_conf.tc_max_diff"});
            }
            if (mAppTarget->getParamEnum("app_ppm_conf.ctrl_type") == 9) {
                addRow(mAppTarget, tr("Smart Reverse"), {"app_ppm_conf.smart_rev_max_duty", "app_ppm_conf.smart_rev_ramp_time"});
            }
        } else if (app == 3) {
            addRow(mAppTarget, "", {"app_chuk_conf.ctrl_type"});
            addRow(mAppTarget, "", {"app_chuk_conf.hyst"});
            addRow(mAppTarget, tr("Ramping Time"), {"app_chuk_conf.ramp_time_pos", "app_chuk_conf.ramp_time_neg"});
            if (mAppTarget->getParamBool("app_chuk_conf.tc")) {
                addRow(mAppTarget, "", {"app_chuk_conf.tc_max_diff"});
            }
            if (mAppTarget->getParamBool("app_chuk_conf.use_smart_rev")) {
                addRow(mAppTarget, tr("Smart Reverse"), {"app_chuk_conf.smart_rev_max_duty", "app_chuk_conf.smart_rev_ramp_time"});
            }
        }
    }
}

// Whether the firmware of this VESC Tool is there, for motor controllers and for the Express
bool BoardSetupWindow::updatePack()
{
    QPair<int, int> latest = Utility::configLatestSupported();
    FwArchive::instance();
    bool ok = !QDir("://res/firmwares").entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty() &&
            !QDir("://res/firmwares_esp").entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
    setLed(ui->packLed, ok ? "ok" : "off");
    ui->packLabel->setText(ok ? tr("Firmware %1 downloaded").arg(fwText(latest.first, latest.second)) :
                                tr("Not downloaded"));
    ui->packBar->hide();
    return ok;
}

bool BoardSetupWindow::downloadPack()
{
    ui->packBar->setValue(0);
    ui->packBar->show();
    mVesc->downloadFirmware();
    return updatePack();
}

// The steps that a run leaves out are dimmed
void BoardSetupWindow::updateSteps()
{
    bool motors = ui->motorsBox->isChecked();
    const bool on[] = {true, true, ui->firmwareBox->isChecked(), motors, motors, motors, ui->inputBox->isChecked(), true};
    for (int i = 0;i < mSteps.size();i++) {
        mSteps[i].frame->setEnabled(on[i]);
    }
}

void BoardSetupWindow::setLocked(bool locked)
{
    ui->recipeWidget->setEnabled(!locked);
    ui->scanButton->setEnabled(!locked);
    ui->startButton->setEnabled(!locked);
    ui->toolButton->setEnabled(!locked);
    ui->stopButton->setEnabled(locked && mRunning);
}

void BoardSetupWindow::setLed(QLabel *led, const QString &state)
{
    led->setPixmap(QIcon(Utility::getIcon(QString("icons/led_%1.png").arg(state))).pixmap(14, 14));
}

void BoardSetupWindow::setResult(const QString &text, bool ok, bool failed)
{
    ui->resultLabel->setText(text);
    ui->resultLabel->setToolTip(failed ? text : QString());
    Utility::setStyleProperty(ui->resultFrame, "ok", ok);
    Utility::setStyleProperty(ui->resultFrame, "failed", failed);
}

void BoardSetupWindow::log(const QString &text, bool bad)
{
    QString time = QTime::currentTime().toString("hh:mm:ss");
    mLog.append(time + "  " + text);
    ui->logBrowser->queueConsoleText(QString("%1<font color=\"%2\">%3</font>&nbsp;&nbsp;<font color=\"%4\">%5</font>").
                                     arg(mLog.size() > 1 ? "<br>" : "", Utility::getAppHexColor("mutedText"), time,
                                         Utility::getAppHexColor(bad ? "dangerText" : "lightText"),
                                         text.toHtmlEscaped().replace("  ", "&nbsp;&nbsp;")), true);
}

void BoardSetupWindow::stepStatus(const QString &text)
{
    mSteps[mStep].status->setText(text);
}

// The first reason is the one that ends the run
bool BoardSetupWindow::fail(const QString &reason)
{
    if (mFailure.isEmpty()) {
        mFailure = reason;
        log(reason, true);
    }
    return false;
}

void BoardSetupWindow::run(bool scanOnly)
{
    saveSettings();

    for (int i = 0;i < mSteps.size();i++) {
        Step &s = mSteps[i];
        s.mark->setText(QString::number(i + 1));
        s.status->clear();
        Utility::setStyleProperty(s.frame, "ok", false);
        Utility::setStyleProperty(s.frame, "failed", false);
    }

    mStop = false;
    mFailure.clear();
    mLog.clear();
    ui->logBrowser->clear();
    clearDevices();
    mRunning = true;
    mRunTime.start();
    setLocked(true);
    setResult(tr("Running · 0:00"), false, false);

    bool ok = true;
    for (mStep = 0;mStep < mSteps.size() && ok;mStep++) {
        Step &s = mSteps[mStep];
        if (!s.frame->isEnabled() || (scanOnly && mStep > 1)) {
            continue;
        }

        Utility::setStyleProperty(s.frame, "next", true);
        switch (mStep) {
        case 0: ok = stepConnect(); break;
        case 1: ok = stepScan(); break;
        case 2: ok = stepFirmware(); break;
        case 3: ok = stepMotorConf(); break;
        case 4: ok = stepDetect(); break;
        case 5: ok = stepDirection(); break;
        case 6: ok = stepInput(); break;
        default: ok = stepVerify(); break;
        }
        ok = ok && !mStop;

        s.bar->hide();
        if (!ok) {
            s.mark->clear();
            s.status->clear();
        }
        Utility::setStyleProperty(s.frame, "next", false);
        Utility::setStyleProperty(s.frame, ok ? "ok" : "failed", true);
    }
    mStep = 0;

    // The port is free and the interface is as before, whatever happened
    mVesc->commands()->setSendCan(false);
    mVesc->ignoreCanChange(false);
    mVesc->disconnectPort();
    mRunning = false;
    setLocked(false);

    int s = mRunTime.elapsed() / 1000;
    QString time = QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
    if (!ok) {
        fail(tr("The run did not finish"));
        setResult(tr("Failed · %1").arg(mFailure), false, true);
    } else if (scanOnly) {
        setResult(tr("Ready"), false, false);
    } else {
        log(tr("Passed in %1").arg(time));
        setResult(tr("Passed · %1").arg(time), true, false);
    }

    if (!scanOnly && ui->reportBox->isChecked()) {
        writeReport(ok);
    }
}

void BoardSetupWindow::writeReport(bool ok)
{
    QString uuid = "unknown";
    QStringList lines;
    lines << tr("VESC Board Setup, VESC Tool %1").arg(QString::number(VT_VERSION, 'f', 2)) <<
             QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss") <<
             (ok ? tr("PASS") : tr("FAIL: %1").arg(mFailure)) << "" << tr("Devices");

    for (int i = mDevs.size() - 1;i >= 0;i--) {
        const Device &d = mDevs.at(i);
        if (d.motor > 0) {
            uuid = Utility::uuid2Str(d.fw.uuid, false);
        }
        QString info = QTextDocumentFragment::fromHtml(d.info->text()).toPlainText();
        lines.insert(5, QString("%1  %2  FW %3  UUID %4%5").
                     arg(d.canId < 0 ? tr("local") : tr("CAN %1").arg(d.canId), d.name->text(),
                         fwText(d.fw), Utility::uuid2Str(d.fw.uuid, false),
                         info.startsWith(tr("FW")) ? QString() : "  " + info));
    }

    lines << "" << tr("Log") << mLog;

    QDir().mkpath(ui->reportEdit->text());
    QFile file(QString("%1/%2_%3_%4.txt").arg(ui->reportEdit->text(),
                                               QDateTime::currentDateTime().toString("yyyy-MM-dd_HHmmss"),
                                               uuid, ok ? "PASS" : "FAIL"));
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(lines.join("\n").toUtf8() + "\n");
        log(tr("Report: %1").arg(QFileInfo(file).fileName()));
    } else {
        log(tr("The report could not be written to %1").arg(file.fileName()), true);
        ui->resultLabel->setText(ui->resultLabel->text() + " · " + tr("no report"));
    }
}

// Auto is the first port of a VESC, or else the first one of an ESP32
bool BoardSetupWindow::connectPort()
{
    QString port = ui->portBox->currentData().toString();
    mVesc->commands()->setSendCan(false);

    if (port == "virtual") {
        mVesc->connectVirtual();
        return true;
    }

    for (int esp = 0;esp < 2 && port.isEmpty();esp++) {
        foreach (auto &info, mVesc->listSerialPorts()) {
            auto p = info.value<VSerialInfo_t>();
            if (port.isEmpty() && (esp ? p.isEsp : p.isVesc)) {
                port = p.systemPath;
            }
        }
    }

    return !port.isEmpty() && mVesc->connectSerial(port, 115200);
}

// The interface has read the firmware of the device it talks to
bool BoardSetupWindow::waitFw(int timeoutMs)
{
    QElapsedTimer time;
    time.start();
    while (!mVesc->fwRx() && mVesc->isPortConnected() && !mStop && time.elapsed() < timeoutMs) {
        Utility::sleepWithEventLoop(20);
    }
    return mVesc->fwRx();
}

// Makes the connected device (canId < 0) or one on the CAN-bus the device of the interface, as selecting it in the
// main tool does. The interface then knows its hardware, which an upload and the detection rely on.
bool BoardSetupWindow::selectDevice(int canId)
{
    mVesc->ignoreCanChange(false);
    mVesc->commands()->setSendCan(canId >= 0, canId);
    mVesc->reloadFirmware();
    return waitFw(6000);
}

bool BoardSetupWindow::stepConnect()
{
    Utility::configLoadLatest(mVesc);
    mVesc->ignoreCanChange(false);

    if (!connectPort()) {
        return fail(ui->portBox->currentData().toString().isEmpty() ? tr("No VESC is plugged in") :
                                                                      tr("%1 could not be opened").arg(ui->portBox->currentText()));
    }

    if (!waitFw(5000)) {
        return fail(tr("No VESC answers on %1").arg(ui->portBox->currentText()));
    }

    FW_RX_PARAMS fw = mVesc->getLastFwRxParams();
    stepStatus(tr("%1 · FW %2").arg(fw.hw, fwText(fw)));
    log(tr("Connected to %1").arg(fw.hw));
    return true;
}

bool BoardSetupWindow::stepScan()
{
    if (!scanBoard()) {
        return false;
    }

    stepStatus(ui->boardHint->text());
    return true;
}

void BoardSetupWindow::clearDevices()
{
    mDevs.clear();
    ui->boardArea->setWidget(new QWidget);
    ui->boardArea->hide();
    ui->boardHint->setText(tr("The devices on the board are listed here"));
}

// Lists the connected device and then the ones on the CAN-bus in the order of their ids. Motors are numbered in
// that order.
bool BoardSetupWindow::scanBoard()
{
    clearDevices();

    // No answer to the scan is not an empty CAN-bus
    bool timeout = false;
    auto conn = connect(mVesc->commands(), &Commands::pingCanRx, [&timeout](QVector<int> devs, bool isTimeout) {
        (void)devs;
        timeout = isTimeout;
    });
    QVector<int> ids = mVesc->scanCan();
    disconnect(conn);
    if (timeout) {
        return fail(tr("The CAN-bus scan got no answer"));
    }

    std::sort(ids.begin(), ids.end());
    ids.prepend(-1);
    int motors = 0;
    bool ok = true;

    // The scroll area asks the list for its height once, when it gets it, so the list is complete by then
    QWidget *list = new QWidget;
    QVBoxLayout *rows = new QVBoxLayout(list);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);

    for (int id: ids) {
        Device d;
        d.canId = id;
        if (mStop || !Utility::getFwVersionBlockingCan(mVesc, &d.fw, id)) {
            ok = fail(id < 0 ? tr("The board does not answer") : tr("The device on CAN id %1 does not answer").arg(id));
            break;
        }

        d.motor = d.fw.hwType == HW_TYPE_VESC ? ++motors : 0;
        d.mcu = true;
        for (const Device &other: mDevs) {
            if (d.motor && other.motor && (sameMcu(other.fw, d.fw) || sameMcu(d.fw, other.fw))) {
                d.mcu = false;
            }
        }

        QString name = d.fw.hw.isEmpty() ? d.fw.hwTypeStr() : d.fw.hw;
        QWidget *row = new QWidget;
        d.led = new QLabel;
        d.name = new QLabel(d.motor ? QString("%1 · M%2").arg(name).arg(d.motor) : name);
        d.info = new QLabel(tr("FW %1").arg(fwText(d.fw)));
        d.info->setProperty("muted", true);
        d.info->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        QLabel *idLabel = new QLabel(id < 0 ? tr("local") : QString::number(id));
        idLabel->setObjectName("canId");
        idLabel->setAlignment(Qt::AlignCenter);
        setLed(d.led, upToDate(d.fw) ? "ok" : "off");

        QHBoxLayout *l = new QHBoxLayout(row);
        l->setContentsMargins(2, 2, 2, 2);
        l->setSpacing(8);
        l->addWidget(d.led);
        l->addWidget(d.name);
        l->addWidget(idLabel);
        l->addWidget(d.info, 1);

        if (!mDevs.isEmpty()) {
            QFrame *line = new QFrame;
            line->setFixedHeight(1);
            line->setProperty("divider", true);
            rows->addWidget(line);
        }
        rows->addWidget(row);
        mDevs.append(d);

        log(QString("%1  %2  FW %3  UUID %4").arg(id < 0 ? tr("local") : tr("CAN %1").arg(id), d.name->text(),
                                                   fwText(d.fw), Utility::uuid2Str(d.fw.uuid, false)));
    }

    ui->boardArea->setWidget(list);
    ui->boardArea->updateGeometry();
    ui->boardArea->setVisible(!mDevs.isEmpty());

    if (ok && motors == 0) {
        ok = fail(tr("No motor controller found on the board"));
    }

    if (ok) {
        int others = mDevs.size() - motors;
        ui->boardHint->setText(counted(motors, tr("motor"), tr("motors")) +
                               (others ? " · " + counted(others, tr("other device"), tr("other devices")) : QString()));
    }
    return ok;
}

// The files are for the firmware of this VESC Tool, as are the configurations that are read and written
bool BoardSetupWindow::checkFw()
{
    QPair<int, int> latest = Utility::configLatestSupported();
    for (const Device &d: mDevs) {
        if (d.motor && qMakePair(d.fw.major, d.fw.minor) != latest) {
            return fail(tr("%1 runs firmware %2 and the files are for %3, the Firmware step updates it").
                        arg(d.name->text(), fwText(d.fw), fwText(latest.first, latest.second)));
        }
    }
    return true;
}

// A device with the release of the firmware of this VESC Tool is up to date. A beta is not, as its configurations
// can be other ones. A device that is not a motor controller has versions of its own, and is also up to date with
// the version it reported when its firmware file was written.
bool BoardSetupWindow::upToDate(const FW_RX_PARAMS &fw)
{
    if (qMakePair(fw.major, fw.minor) == Utility::configLatestSupported() && fw.isTestFw == 0) {
        return true;
    }
    return fw.hwType != HW_TYPE_VESC && mSettings.value("boardsetup/packFw/" + fw.hw).toString() == packFw(fw);
}

// The version of a device with the size of its firmware file, as a new download can bring another file
QString BoardSetupWindow::packFw(const FW_RX_PARAMS &fw)
{
    return QString("%1 %2").arg(fwText(fw)).arg(QFileInfo(firmwareFile(fw)).size());
}

// The file for a hardware in the downloaded firmware, found like on the firmware page
QString BoardSetupWindow::firmwareFile(const FW_RX_PARAMS &fw)
{
    QVariantMap hws = mFwHelper.getHardwares(fw, fw.hw);
    if (fw.hw.isEmpty() || hws.isEmpty()) {
        return QString();
    }

    QVariantMap fws = mFwHelper.getFirmwares(hws.first().toString());
    return fws.isEmpty() ? QString() : fws.first().toString();
}

bool BoardSetupWindow::upload(const QString &path, bool bootloader, bool lzo, bool disconnect)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QByteArray data = file.readAll();
    mSteps[mStep].bar->setValue(0);
    mSteps[mStep].bar->show();
    bool ok = mVesc->fwUpload(data, bootloader, false, lzo, disconnect);
    mSteps[mStep].bar->hide();
    return ok;
}

// Writes the bootloader and the firmware file to one MCU, waits for it to restart and checks what it runs then
bool BoardSetupWindow::updateDevice(Device &d, const QString &file)
{
    QPair<int, int> latest = Utility::configLatestSupported();
    QString name = d.fw.hw;
    QString to = d.motor ? fwText(latest.first, latest.second) : tr("newest");
    d.info->setText(tr("FW %1 → %2").arg(fwText(d.fw), to));
    log(tr("%1: firmware %2 → %3").arg(name, fwText(d.fw), to));
    setLed(d.led, "off");

    if (!selectDevice(d.canId)) {
        return fail(tr("%1 does not answer").arg(name));
    }

    // An ESP32 has its bootloader from the factory, and takes the firmware as it is
    bool stm = d.fw.hwType == HW_TYPE_VESC;
    if (stm && ui->bootloaderBox->isChecked() && mVesc->commands()->getLimitedSupportsEraseBootloader()) {
        QVariantMap bls = mFwHelper.getBootloaders(d.fw, d.fw.hw);
        if (!bls.isEmpty() && !upload(bls.first().toString(), true, true, false)) {
            return fail(tr("%1: the bootloader was not written (%2)").arg(name, mVesc->getFwUploadStatus()));
        }
    }

    if (!upload(file, false, stm, d.canId < 0)) {
        return fail(tr("%1: the firmware was not written (%2)").arg(name, mVesc->getFwUploadStatus()));
    }

    if (d.canId >= 0) {
        selectDevice(-1);
    }

    // The bootloader copies the firmware for some seconds. A device on the CAN-bus can come back on another id,
    // as new firmware starts with default settings.
    stepStatus(tr("%1 restarts").arg(name));
    FW_RX_PARAMS fw;
    bool back = false;
    QElapsedTimer time;
    time.start();
    while (!back && !mStop && time.elapsed() < 60000) {
        Utility::sleepWithEventLoop(1000);
        if (time.elapsed() < 5000) {
            continue;
        }

        if (d.canId < 0) {
            back = connectPort() && waitFw(4000);
            fw = mVesc->getLastFwRxParams();
            // On Auto another plugged-in VESC can answer while this one restarts
            if (back && fw.uuid != d.fw.uuid) {
                back = false;
                mVesc->disconnectPort();
            }
        } else {
            QVector<int> ids = {d.canId};
            if (time.elapsed() > 15000) {
                ids = mVesc->scanCan();
            }
            for (int id: ids) {
                back = back || (Utility::getFwVersionBlockingCan(mVesc, &fw, id, 1500) && fw.uuid == d.fw.uuid);
            }
        }
    }

    if (!back) {
        return fail(tr("%1 did not come back after the update").arg(name));
    }

    // Only a motor controller has to report the version of this VESC Tool. Another device runs its file when it
    // is back, and what it reports then is what tells that it is up to date.
    if (d.motor && qMakePair(fw.major, fw.minor) != latest) {
        return fail(tr("%1 still runs firmware %2 after the update").arg(name, fwText(fw)));
    }

    if (d.motor == 0) {
        mSettings.setValue("boardsetup/packFw/" + name, packFw(fw));
    }

    d.info->setText(tr("FW %1").arg(fwText(fw)));
    setLed(d.led, "ok");
    log(tr("%1: runs firmware %2").arg(name, fwText(fw)));
    return true;
}

bool BoardSetupWindow::stepFirmware()
{
    int updated = 0;

    // The connected device forwards to the others and is done last. A BMS is left as it is.
    for (int n = 1;n <= mDevs.size();n++) {
        Device &d = mDevs[n % mDevs.size()];
        if (!d.mcu || d.fw.hwType == HW_TYPE_VESC_BMS) {
            continue;
        }

        if (ui->skipBox->isChecked() && upToDate(d.fw)) {
            continue;
        }

        // The firmware is downloaded when the first device needs it
        if (!updatePack()) {
            stepStatus(tr("Downloading the firmware"));
            mSteps[mStep].bar->show();
            bool ok = downloadPack();
            mSteps[mStep].bar->hide();
            if (!ok) {
                return fail(tr("The firmware could not be downloaded"));
            }
        }

        // Only a motor controller has to run the firmware that the files are for
        QString file = firmwareFile(d.fw);
        if (file.isEmpty() && d.motor == 0) {
            log(tr("%1: no firmware for this hardware, left as it is").arg(d.name->text()));
            continue;
        }

        if (file.isEmpty()) {
            return fail(tr("There is no firmware for the hardware %1").arg(d.fw.hw));
        }

        if (!updateDevice(d, file)) {
            setLed(d.led, "bad");
            return false;
        }
        updated++;
    }

    // Selecting a motor controller with old firmware loads the configurations of that firmware, and behind an
    // Express nothing loads the ones of this VESC Tool again
    Utility::configLoadLatest(mVesc);

    if (updated > 0 && !scanBoard()) {
        return false;
    }

    stepStatus(updated ? tr("%1 updated").arg(counted(updated, tr("device"), tr("devices"))) : tr("Up to date"));
    log(mSteps.at(mStep).status->text());
    return true;
}

bool BoardSetupWindow::readConf(const Device &d, bool motor)
{
    if (mStop || !mVesc->isPortConnected()) {
        return false;
    }

    mVesc->canTmpOverride(d.canId >= 0, d.canId);
    if (motor) {
        mVesc->commands()->getMcconf();
    } else {
        mVesc->commands()->getAppConf();
    }
    bool ok = Utility::waitSignal(motor ? mVesc->mcConfig() : mVesc->appConfig(), SIGNAL(updated()), 4000);
    mVesc->canTmpOverrideEnd();
    return ok;
}

bool BoardSetupWindow::writeConf(const Device &d, bool motor)
{
    if (mStop || !mVesc->isPortConnected()) {
        return false;
    }

    mVesc->canTmpOverride(d.canId >= 0, d.canId);
    bool ok = Utility::writeConfigBlocking(mVesc, motor);
    mVesc->canTmpOverrideEnd();
    return ok;
}

bool BoardSetupWindow::stepMotorConf()
{
    if (!checkFw()) {
        return false;
    }

    int motors = 0;
    for (const Device &d: mDevs) {
        if (d.motor == 0) {
            continue;
        }

        // What the file does not have stays as it is on the motor controller
        stepStatus(tr("Writing M%1").arg(d.motor));
        if (!readConf(d, true) || !mVesc->mcConfig()->loadXml(mMotorPath, "MCConfiguration") || !writeConf(d, true)) {
            return fail(tr("The motor file could not be written to %1").arg(d.name->text()));
        }
        motors++;
    }

    stepStatus(tr("Motor file written to %1").arg(counted(motors, tr("motor"), tr("motors"))));
    log(mSteps.at(mStep).status->text());
    return true;
}

bool BoardSetupWindow::stepDetect()
{
    // A motor controller runs the detection, for the others on the CAN-bus too. Behind an Express it is the
    // first one, which is selected for that.
    int first = -1;
    for (const Device &d: mDevs) {
        if (d.motor) {
            first = d.canId;
            break;
        }
    }

    if (first >= 0 && !selectDevice(first)) {
        return fail(tr("The motor controller on CAN id %1 does not answer").arg(first));
    }

    stepStatus(tr("The motors spin"));
    double current = mMcTarget->getParamDouble("l_current_max");
    QString res = Utility::detectAllFoc(mVesc, true,
                                        current * current * mMcTarget->getParamDouble("foc_motor_r"),
                                        mMcTarget->getParamDouble("l_in_current_min"),
                                        mMcTarget->getParamDouble("l_in_current_max"),
                                        mMcTarget->getParamDouble("foc_openloop_rpm"),
                                        mMcTarget->getParamDouble("foc_sl_erpm"));

    if (first >= 0) {
        selectDevice(-1);
    }

    if (!res.startsWith("Success!")) {
        return fail(res.simplified());
    }

    // Every motor is shown and logged before a motor out of tolerance ends the run
    double tol = ui->tolSlider->value() / 100.0;
    QString reason;
    int motors = 0;

    for (Device &d: mDevs) {
        if (d.motor == 0) {
            continue;
        }

        if (!readConf(d, true)) {
            return fail(tr("The motor configuration of %1 could not be read").arg(d.name->text()));
        }

        ConfigParams *mc = mVesc->mcConfig();
        QStringList texts;
        QString problem;
        for (QString name: {"foc_motor_r", "foc_motor_l", "foc_motor_flux_linkage", "foc_sensor_mode"}) {
            bool sensor = name == "foc_sensor_mode";
            double value = sensor ? mc->getParamEnum(name) : mc->getParamDouble(name);
            double target = sensor ? mMcTarget->getParamEnum(name) : mMcTarget->getParamDouble(name);
            bool bad = sensor ? value != target : (tol < 1.0 && fabs(value - target) > tol * fabs(target));
            QString text = mc->getParamValueString(name).toHtmlEscaped();

            if (bad && problem.isEmpty()) {
                problem = tr("%1 of M%2 is %3, the motor file has %4").
                        arg(mc->getLongName(name)).arg(d.motor).arg(mc->getParamValueString(name), mMcTarget->getParamValueString(name));
            }
            texts.append(bad ? QString("<font color=\"%1\">%2</font>").arg(Utility::getAppHexColor("dangerText"), text) : text);
        }

        d.info->setText(texts.join(" · "));
        setLed(d.led, problem.isEmpty() ? "ok" : "bad");
        log(QString("M%1  %2").arg(d.motor).arg(QTextDocumentFragment::fromHtml(d.info->text()).toPlainText()), !problem.isEmpty());
        if (reason.isEmpty()) {
            reason = problem;
        }
        motors++;
    }

    if (!reason.isEmpty()) {
        return fail(reason);
    }

    stepStatus(counted(motors, tr("motor"), tr("motors")) + " " +
               (tol < 1.0 ? tr("within %1 %").arg(ui->tolSlider->value()) : tr("detected")));
    return true;
}

bool BoardSetupWindow::readTacho(const Device &d, int &tacho)
{
    if (mStop || !mVesc->isPortConnected()) {
        return false;
    }

    auto conn = connect(mVesc->commands(), &Commands::valuesReceived, [&tacho](MC_VALUES values, unsigned int mask) {
        (void)mask;
        tacho = values.tachometer;
    });
    mVesc->canTmpOverride(d.canId >= 0, d.canId);
    mVesc->commands()->getValues();
    bool ok = Utility::waitSignal(mVesc->commands(), SIGNAL(valuesReceived(MC_VALUES, unsigned int)), 1000);
    mVesc->canTmpOverrideEnd();
    disconnect(conn);
    return ok;
}

// Every wheel is turned forward by hand. The tachometer counts with the direction setting of the motor, so a
// motor that counts down has the wrong setting, whatever it is.
bool BoardSetupWindow::spinByHand(QVector<bool> &invert)
{
    QVector<int> start(mDevs.size(), 0);
    QVector<int> last;
    QVector<int> turned(mDevs.size(), 0);

    for (int i = 0;i < mDevs.size();i++) {
        if (mDevs.at(i).motor && !readConf(mDevs.at(i), true)) {
            return fail(tr("%1 does not answer").arg(mDevs.at(i).name->text()));
        }
        invert[i] = mDevs.at(i).motor && mVesc->mcConfig()->getParamBool("m_invert_direction");
    }

    // A wheel that still turns after the detection is not turned by hand. Without sensors the count is not
    // quite steady when it stands.
    stepStatus(tr("Waiting for the wheels to stand still"));
    QElapsedTimer time;
    time.start();
    bool still = false;
    for (int n = 0;!still;n++) {
        if (n > 0) {
            Utility::sleepWithEventLoop(300);
        }

        last = start;
        still = n > 0;
        for (int i = 0;i < mDevs.size();i++) {
            if (mDevs.at(i).motor == 0) {
                continue;
            }

            if (!readTacho(mDevs.at(i), start[i])) {
                return fail(tr("%1 does not answer").arg(mDevs.at(i).name->text()));
            }
            still = still && abs(start.at(i) - last.at(i)) < 3;
        }

        if (!still && time.elapsed() > 20000) {
            return fail(tr("The wheels do not stand still"));
        }
    }

    time.start();
    bool done = false;
    while (!done) {
        if (mStop || !mVesc->isPortConnected()) {
            return fail(tr("The board disconnected"));
        }

        if (time.elapsed() > 120000) {
            return fail(tr("The wheels were not turned within two minutes"));
        }

        QStringList texts;
        done = true;
        for (int i = 0;i < mDevs.size();i++) {
            if (mDevs.at(i).motor == 0) {
                continue;
            }

            int tacho = 0;
            if (readTacho(mDevs.at(i), tacho)) {
                turned[i] = tacho - start.at(i);
            }
            done = done && abs(turned.at(i)) >= 50;
            texts.append(QString("M%1 %2 %").arg(mDevs.at(i).motor).arg(qMin(100, abs(turned.at(i)) * 2)));
        }

        stepStatus(tr("Turn each wheel forward") + " · " + texts.join(" · "));
        Utility::sleepWithEventLoop(50);
    }

    for (int i = 0;i < mDevs.size();i++) {
        if (turned.at(i) < 0) {
            invert[i] = !invert.at(i);
        }
    }
    return true;
}

bool BoardSetupWindow::stepDirection()
{
    QVector<bool> invert(mDevs.size(), mMcTarget->getParamBool("m_invert_direction"));
    QList<QPushButton*> inv = ui->invFrame->findChildren<QPushButton*>();

    if (ui->dirBox->currentIndex() == 1) {
        for (int i = 0;i < mDevs.size();i++) {
            if (mDevs.at(i).motor > 0 && mDevs.at(i).motor <= inv.size()) {
                invert[i] = inv.at(mDevs.at(i).motor - 1)->isChecked();
            }
        }
    } else if (ui->dirBox->currentIndex() == 2 && !spinByHand(invert)) {
        return false;
    }

    double tc = ui->tcBox->value() * 1e-6;
    QStringList inverted;

    for (int i = 0;i < mDevs.size();i++) {
        Device &d = mDevs[i];
        if (d.motor == 0) {
            continue;
        }

        stepStatus(tr("Writing M%1").arg(d.motor));
        if (!readConf(d, true)) {
            return fail(tr("The motor configuration of %1 could not be read").arg(d.name->text()));
        }

        // The detection sets current limits of its own and the temperature compensation, and calculates the
        // current controller for 1000 µs
        ConfigParams *mc = mVesc->mcConfig();
        for (auto name: {"l_current_max", "l_current_min", "l_abs_current_max", "l_in_current_max", "l_in_current_min"}) {
            mc->updateParamDouble(name, mMcTarget->getParamDouble(name));
        }
        mc->updateParamBool("foc_temp_comp", mMcTarget->getParamBool("foc_temp_comp"));
        mc->updateParamDouble("foc_current_kp", mc->getParamDouble("foc_motor_l") / tc);
        mc->updateParamDouble("foc_current_ki", mc->getParamDouble("foc_motor_r") / tc);
        if (ui->gainBox->currentIndex() == 1) {
            mc->updateParamDouble("foc_observer_gain", mMcTarget->getParamDouble("foc_observer_gain"));
        }
        mc->updateParamBool("m_invert_direction", invert.at(i));

        if (!writeConf(d, true)) {
            return fail(tr("The motor configuration of %1 could not be written").arg(d.name->text()));
        }

        d.mcSet = paramValues(mc, mcVerify);
        if (invert.at(i)) {
            inverted.append(QString("M%1").arg(d.motor));
            d.info->setText(d.info->text() + " · " + tr("inverted"));
        }
    }

    stepStatus(inverted.isEmpty() ? tr("No motor inverted") : tr("%1 inverted").arg(inverted.join(", ")));
    log(mSteps.at(mStep).status->text());
    return true;
}

bool BoardSetupWindow::stepInput()
{
    if (!checkFw()) {
        return false;
    }

    // One app configuration per MCU. The first motor controller reads the input: the connected one, or the
    // one with the lowest id behind an Express. The others follow it over CAN.
    int motors = 0;
    int master = -1;
    for (int i = mDevs.size() - 1;i >= 0;i--) {
        motors += mDevs.at(i).motor > 0;
        if (mDevs.at(i).motor && mDevs.at(i).mcu) {
            master = i;
        }
    }

    int app = mAppTarget->getParamEnum("app_to_use");
    QString multi = app == 2 ? "app_adc_conf.multi_esc" : (app == 3 ? "app_chuk_conf.multi_esc" : "app_ppm_conf.multi_esc");

    for (int i = mDevs.size() - 1;i >= 0;i--) {
        Device &d = mDevs[i];
        if (d.motor == 0 || !d.mcu) {
            continue;
        }

        stepStatus(tr("Writing %1").arg(d.name->text()));
        if (!readConf(d, false)) {
            return fail(tr("The app configuration of %1 could not be read").arg(d.name->text()));
        }

        // The file comes from another board. The place of this one on the CAN-bus stays as it is.
        ConfigParams *ac = mVesc->appConfig();
        int id = ac->getParamInt("controller_id");
        int baud = ac->getParamEnum("can_baud_rate");
        if (!ac->loadXml(mAppPath, "APPConfiguration")) {
            return fail(tr("The app file could not be read"));
        }
        ac->updateParamInt("controller_id", id);
        ac->updateParamEnum("can_baud_rate", baud);

        if (i == master) {
            ac->updateParamBool(multi, motors > 1);
        } else {
            // No input of its own, status messages for the master at 50 Hz, and on as long as the master is
            ac->updateParamEnum("app_to_use", 3);
            ac->updateParamEnum("can_mode", 0);
            ac->updateParamInt("can_status_msgs_r1", 0x1F);
            ac->updateParamInt("can_status_rate_1", 50);
            ac->updateParamEnum("shutdown_mode", 1);
        }

        if (!writeConf(d, false)) {
            return fail(tr("The app configuration of %1 could not be written").arg(d.name->text()));
        }
        d.appSet = paramValues(ac, appVerify);
    }

    stepStatus(tr("%1 on %2").arg(mAppTarget->getParamValueString("app_to_use"), mDevs.at(master).name->text()));
    log(mSteps.at(mStep).status->text());
    return true;
}

// A configuration is stored when it is written. What the run wrote last is read back and compared here.
bool BoardSetupWindow::stepVerify()
{
    int verified = 0;

    for (Device &d: mDevs) {
        for (int motor = 1;motor >= 0;motor--) {
            const QVector<double> &set = motor ? d.mcSet : d.appSet;
            const QStringList &names = motor ? mcVerify : appVerify;
            ConfigParams *conf = motor ? mVesc->mcConfig() : mVesc->appConfig();
            if (set.isEmpty()) {
                continue;
            }

            stepStatus(tr("Reading %1").arg(d.name->text()));
            if (!readConf(d, motor)) {
                return fail(tr("%1 could not be read back").arg(d.name->text()));
            }

            // A number comes back with the precision it is sent with
            QVector<double> now = paramValues(conf, names);
            for (int i = 0;i < names.size();i++) {
                if (fabs(now.at(i) - set.at(i)) > fabs(set.at(i)) * 1e-4) {
                    setLed(d.led, "bad");
                    return fail(tr("%1 of %2 reads %3 after writing it").
                                arg(conf->getLongName(names.at(i)), d.name->text(), conf->getParamValueString(names.at(i))));
                }
            }

            log(tr("%1: %2 configuration verified").arg(d.name->text(), motor ? tr("motor") : tr("app")));
            verified++;
        }
    }

    stepStatus(verified ? tr("%1 verified").arg(counted(verified, tr("configuration"), tr("configurations"))) :
                          tr("Nothing was written"));
    return true;
}
