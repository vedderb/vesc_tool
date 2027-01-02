/*
    Copyright 2016 - 2026 Benjamin Vedder	benjamin@vedder.se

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

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QMessageBox>
#include <QCheckBox>
#include <QScrollBar>
#include <QQmlContext>
#include <QQuickWidget>
#include <QDebug>
#include <QInputDialog>
#include <QFileDialog>
#include <QProcess>
#include <QListWidgetItem>
#include <cmath>
#include <QEventLoop>
#include <QDesktopServices>
#include <QProgressDialog>
#include "parametereditor.h"
#include "startupwizard.h"
#include "widgets/experimentplot.h"
#include "widgets/helpdialog.h"
#include "widgets/motorcalculator.h"
#include "llm/llm.h"
#include "widgets/helppanel.h"
#include "widgets/scripteditor.h"
#include "utility.h"
#include "docarchive.h"
#include <QLocale>
#include "widgets/paramdialog.h"
#include "widgets/paramtable.h"
#include "widgets/searchbox.h"

namespace {
void stepTowards(double &value, double goal, double step) {
    if (value < goal) {
        if ((value + step) < goal) {
            value += step;
        } else {
            value = goal;
        }
    } else if (value > goal) {
        if ((value - step) > goal) {
            value -= step;
        } else {
            value = goal;
        }
    }
}

struct DebugMsg {
public:
    DebugMsg() {
        type = QtDebugMsg;
        line = -1;
        isBad = false;
    }

    QtMsgType type;
    QString msg;
    QString msgLong;
    bool isBad;
    QString file;
    int line;
    QString function;
};

QMutex myDebugMsgMutex;
QVector<DebugMsg> myDebugMsgs;
quint64 myDebugMsgsDropped = 0;

void myMessageOutput(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    const QString msg = message.left(16384);
    QByteArray localMsg = msg.toLocal8Bit();
    QString str;
    QString typeStr;
    bool isBad = false;

    switch (type) {
    case QtDebugMsg: typeStr = "DEBUG"; break;
        //    case QtInfoMsg: typeStr = "INFO"; break;
    case QtWarningMsg: typeStr = "WARNING"; isBad = true; break;
    case QtCriticalMsg: typeStr = "CRITICAL"; isBad = true; break;
    case QtFatalMsg: typeStr = "FATAL"; isBad = true; break;

    default:
        break;
    }

    if (context.file) {
        str = QString("%1 (%2:%3 %4): %5").arg(typeStr).arg(QString::fromLocal8Bit(context.file)).
                arg(context.line).arg(QString::fromLocal8Bit(context.function)).arg(QString::fromLocal8Bit(localMsg));
    } else {
        str = QString("%1: %2").arg(typeStr, QString::fromLocal8Bit(localMsg));
    }

    DebugMsg dmsg;
    dmsg.msg = msg;
    dmsg.msgLong = str;
    dmsg.isBad = isBad;
    dmsg.type = type;
    dmsg.file = context.file;
    dmsg.line = context.line;
    dmsg.function = context.function;

    {
        QMutexLocker locker(&myDebugMsgMutex);
        // Bound the producer queue too: QML can log faster than the GUI timer.
        if (myDebugMsgs.size() < 256) {
            myDebugMsgs.append(dmsg);
        } else {
            ++myDebugMsgsDropped;
        }
    }

    printf("%s\n", str.toLocal8Bit().data());
    fflush(stdout);
}
}

MainWindow::MainWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    this->setWindowIcon(QIcon(":/res/icon.svg"));

    ui->actionParameterEditorMcconf->setIcon(Utility::getIcon("icons/Horizontal Settings Mixer-96.png"));
    ui->actionParameterEditorAppconf->setIcon(Utility::getIcon("icons/Horizontal Settings Mixer-96.png"));
    ui->actionParameterEditorFW->setIcon(Utility::getIcon("icons/Horizontal Settings Mixer-96.png"));
    ui->actionParameterEditorCustomConf0->setIcon(Utility::getIcon("icons/Horizontal Settings Mixer-96.png"));
    ui->actionSaveAppconfXml->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionPreferences->setIcon(Utility::getIcon("icons/Settings-96.png"));
    ui->actionLoadAppconfXml->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->actionSaveMotorConfXml->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionLoadMotorConfXml->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->actionSaveAppConfigurationHeader->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionSaveAppConfigurationHeaderWrap->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionSaveMotorConfigurationHeader->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionSaveMotorConfigurationHeaderWrap->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionExportConfigurationParser->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionTerminalPrintFaults->setIcon(Utility::getIcon("icons/Console-96.png"));
    ui->actionTerminalShowHelp->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->actionTerminalClear->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->actionTerminalPrintThreads->setIcon(Utility::getIcon("icons/Electronics-96.png"));
    ui->actionTerminalDRVResetLatchedFaults->setIcon(Utility::getIcon("icons/Bug-96.png"));
    ui->actionLibrariesUsed->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionMotorSetupWizard->setIcon(Utility::getIcon("icons/Wizard-96.png"));
    ui->actionAppSetupWizard->setIcon(Utility::getIcon("icons/Wizard-96.png"));
    ui->actionAutoSetupFOC->setIcon(Utility::getIcon("icons/Wizard-96.png"));
    ui->actionSetupMotorsFOCQuick->setIcon(Utility::getIcon("icons/Wizard-96.png"));
    ui->actionAboutQt->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionParameterEditorInfo->setIcon(Utility::getIcon("icons/Horizontal Settings Mixer-96.png"));
    ui->actionSafetyInformation->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionVESCToolChangelog->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionFirmwareChangelog->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionExpressChangelog->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionWarrantyStatement->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionAbout->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionLicense->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->actionVESCProjectForums->setIcon(Utility::getIcon("icons/User Group Man Man-96.png"));
    ui->actionVESC_Discord->setIcon(Utility::getIcon("icons/User Group Man Man-96.png"));
    ui->actionLoadFirmwareConfigs->setIcon(Utility::getIcon("icons/Electronics-96.png"));
    ui->actionBackupConfiguration->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->actionBackupConfigurationsCAN->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->actionRestoreConfiguration->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->actionRestoreConfigurationsCAN->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->actionClearConfigurationBackups->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->actionBackupConfiguration->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->actionReboot->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->actionShutdown->setIcon(Utility::getIcon("icons/Shutdown-96.png"));
    ui->actionExit->setIcon(Utility::getIcon("icons/Shutdown-96.png"));
    ui->pageLabel->setPixmap(Utility::getIcon("logo.png"));
    ui->actionReconnect->setIcon(Utility::getIcon("icons/Connected-96.png"));
    ui->actionDisconnect->setIcon(Utility::getIcon("icons/Disconnected-96.png"));
    ui->actionReadMcconf->setIcon(Utility::getIcon("icons/motor_up.png"));
    ui->actionReadMcconfDefault->setIcon(Utility::getIcon("icons/motor_default.png"));
    ui->actionWriteMcconf->setIcon(Utility::getIcon("icons/motor_down.png"));
    ui->actionWriteMcconf->setIconText(tr("Write"));
    ui->actionWriteAppconf->setIconText(tr("Write"));
    ui->actionReadAppconf->setIcon(Utility::getIcon("icons/app_up.png"));
    ui->actionReadAppconfDefault->setIcon(Utility::getIcon("icons/app_default.png"));
    ui->actionWriteAppconf->setIcon(Utility::getIcon("icons/app_down.png"));
    ui->actionLaunchMobileTool->setIcon(Utility::getIcon("icons/v_icon-96.png"));
    ui->actionLaunchBoardConfigurator->setIcon(Utility::getIcon("icons/v_icon-96.png"));
    ui->actionRestartLispBM->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->actionCachedFiles->setIcon(Utility::getIcon("icons/Download-96.png"));
    ui->actionUpdateDocumentation->setIcon(Utility::getIcon("icons/Download-96.png"));

    QIcon mycon = QIcon(Utility::getIcon("icons/keys_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/keys_on.png"), QIcon::Normal, QIcon::On);
    ui->actionKeyboardControl->setIcon(mycon);
    mycon = QIcon(Utility::getIcon("icons/rt_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/rt_on.png"), QIcon::Normal, QIcon::On);
    ui->actionRtData->setIcon(mycon);
    mycon = QIcon(Utility::getIcon("icons/rt_app_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/rt_app_on.png"), QIcon::Normal, QIcon::On);
    ui->actionRtDataApp->setIcon(mycon);
    mycon = QIcon(Utility::getIcon("icons/imu_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/imu_on.png"), QIcon::Normal, QIcon::On);
    ui->actionIMU->setIcon(mycon);
    mycon = QIcon(Utility::getIcon("icons/bms_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/bms_on.png"), QIcon::Normal, QIcon::On);
    ui->actionrtDataBms->setIcon(mycon);
    mycon = QIcon(Utility::getIcon("icons/alive_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/alive_on.png"), QIcon::Normal, QIcon::On);
    ui->actionSendAlive->setIcon(mycon);
    mycon = QIcon(Utility::getIcon("icons/can_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/can_on.png"), QIcon::Normal, QIcon::On);
    ui->actionCanFwd->setIcon(mycon);
    ui->scanCanButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));

    ui->dutyButton->setIcon(Utility::getIcon( "icons/Circled Play-96.png"));
    ui->currentButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->speedButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->posButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->brakeCurrentButton->setIcon(Utility::getIcon("icons/Brake Warning-96.png"));
    ui->stopButton->setIcon(Utility::getIcon("icons/Stop Sign-96.png"));
    ui->handbrakeButton->setIcon(Utility::getIcon("icons/Brake Warning-96.png"));
    ui->fullBrakeButton->setIcon(Utility::getIcon("icons/Anchor-96.png"));

    qRegisterMetaType<QtMsgType>("QtMsgType");

    mVersion = QString::number(VT_VERSION, 'f', 2);
    mVesc = new VescInterface(this);
    QmlUi::registerSingletons(mVesc);
    mPreferences = new Preferences(this);
    mPreferences->setVesc(mVesc);
    connect(mVesc, &VescInterface::cachedFileRemoved, this, &MainWindow::cachedFileRemoved);
    mPollManager.setVesc(mVesc);

    mStatusInfoTime = 0;
    mStatusLabel = new QLabel(this);
    ui->statusBar->addPermanentWidget(mStatusLabel);
    mDebugTimer = new QTimer(this);
    mTimer = new QTimer(this);
    mCompactMin = QSize(0, 0);
    mResizeTime.start();
    mPolishTimer = new QTimer(this);
    mPolishTimer->setSingleShot(true);
    connect(mPolishTimer, &QTimer::timeout, this, &MainWindow::polishPages);
    mKeyLeft = false;
    mKeyRight = false;
    mKeyCurrent = false;

    connect(mDebugTimer, SIGNAL(timeout()),
            this, SLOT(timerSlotDebugMsg()));
    connect(mTimer, SIGNAL(timeout()),
            this, SLOT(timerSlot()));
    connect(mVesc, SIGNAL(statusMessage(QString,bool)),
            this, SLOT(showStatusInfo(QString,bool)));
    connect(mVesc, SIGNAL(messageDialog(QString,QString,bool,bool)),
            this, SLOT(showMessageDialog(QString,QString,bool,bool)));
    connect(mVesc, SIGNAL(fwUpdateAvailable(QString,QString)),
            this, SLOT(showFwUpdateAvailable(QString,QString)));
    connect(mVesc, SIGNAL(serialPortNotWritable(QString)),
            this, SLOT(serialPortNotWritable(QString)));
    connect(mVesc->commands(), SIGNAL(valuesReceived(MC_VALUES,unsigned int)),
            this, SLOT(valuesReceived(MC_VALUES,unsigned int)));
    connect(mVesc->commands(), SIGNAL(mcConfigCheckResult(QStringList)),
            this, SLOT(mcConfigCheckResult(QStringList)));
    connect(mVesc->mcConfig(), SIGNAL(paramChangedDouble(QObject*,QString,double)),
            this, SLOT(paramChangedDouble(QObject*,QString,double)));
    connect(ui->actionAboutQt, SIGNAL(triggered(bool)),
            qApp, SLOT(aboutQt()));
    connect(mVesc->commands(), SIGNAL(pingCanRx(QVector<int>,bool)),
            this, SLOT(pingCanRx(QVector<int>,bool)));

    ui->dispDuty->setName("Duty");
    ui->dispDuty->setRange(100.0);
    ui->dispDuty->setUnit(" %");
    ui->dispDuty->setDecimals(1);

    for (QAbstractSpinBox *box: ui->deck->findChildren<QAbstractSpinBox*>()) {
        Utility::setSpinUnit(box);
        box->setSizePolicy(QSizePolicy::Expanding, box->sizePolicy().verticalPolicy());
    }

    const auto alignNumbers = [](QDoubleSpinBox *box, QDoubleSpinBox *reference) {
        auto *edit = box->findChild<QLineEdit*>();
        const auto *referenceEdit = reference->findChild<QLineEdit*>();

        // The degree sign already takes up part of the gap.
        const int rightMargin = referenceEdit->textMargins().right();
        const int suffixWidth = edit->fontMetrics().horizontalAdvance(box->suffix());

        edit->setTextMargins(0, 0, qMax(0, rightMargin - suffixWidth), 0);
    };

    alignNumbers(ui->dutyBox, ui->currentBox);
    alignNumbers(ui->posBox, ui->speedBox);

    ui->actionLanguageModel->setVisible(Llm::isBuilt());
    ui->menuMotorTools->addSeparator();
    for (const QString &name: VirtualVesc::dashNames()) {
        ui->menuMotorTools->addAction(tr("Simulated %1").arg(name), this, [this, name]() {
            mPageLisp->openDash(int(VirtualVesc::dashNames().indexOf(name)));
        });
    }
    ui->menuMotorTools->addAction(tr("Open Simulated Devices Folder"), this, []() {
        QDir().mkpath(VirtualVesc::dataDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(VirtualVesc::dataDir()));
    });

    auto helpPanel = Llm::newHelpPanel(this);
    helpPanel->setVesc(mVesc);
    connect(helpPanel, &HelpPanel::updateRequested, ui->actionUpdateDocumentation, &QAction::trigger);
    addDockWidget(Qt::RightDockWidgetArea, helpPanel);
    helpPanel->hide();
    helpPanel->toggleViewAction()->setObjectName("actionHelpPanel");
    // The key of the toolbar has a lamp, which is not for the menu
    QIcon help(Utility::getIcon("icons/help_wide_off.png"));
    help.addPixmap(Utility::getIcon("icons/help_wide_on.png"), QIcon::Normal, QIcon::On);
    helpPanel->toggleViewAction()->setIcon(help);
    helpPanel->toggleViewAction()->setIconVisibleInMenu(false);
    helpPanel->toggleViewAction()->setText(tr("Help Panel"));
    helpPanel->toggleViewAction()->setToolTip(tr("Show or hide the help panel"));
    ui->menuHelp->insertAction(ui->menuHelp->actions().first(), helpPanel->toggleViewAction());
    // Floating or closing the panel does not resize the window, which can then be normal again
    for (auto signal: {&QDockWidget::topLevelChanged, &QDockWidget::visibilityChanged}) {
        connect(helpPanel, signal, this, [this]() {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
            updateCompact();
        }, Qt::QueuedConnection);
    }

    // Every key of the toolbar is named after its action
    for (QToolButton *key: ui->rail->findChildren<QToolButton*>()) {
        key->setDefaultAction(findChild<QAction*>(key->objectName().chopped(6)));
    }
    ui->stopKeyLabel->setAttribute(Qt::WA_TransparentForMouseEvents);

    auto *viewMenu = new QMenu(tr("&View"), this);
    menuBar()->insertMenu(ui->menuWizards->menuAction(), viewMenu);
    auto *sidebar = viewMenu->addAction(tr("Show Navigation"));
    sidebar->setObjectName("actionSidebar");
    sidebar->setCheckable(true);
    sidebar->setChecked(true);
    connect(sidebar, &QAction::toggled, this, [this](bool show) {
        ui->pageLabel->setVisible(show);
        ui->searchEdit->setVisible(show);
        ui->leftSplitter->setVisible(show);
        ui->verticalLayout_2->setContentsMargins(show ? 12 : 0, 12, 8, 4);
    });

    mNarrowToolbar = viewMenu->addAction(tr("Keep Right Toolbar Narrow"));
    mNarrowToolbar->setObjectName("actionNarrowToolbar");
    mNarrowToolbar->setCheckable(true);
    connect(mNarrowToolbar, &QAction::toggled, this, [this]() {
        updateToolbar();
        QTimer::singleShot(0, this, &MainWindow::updateConfigChanges);
    });

    auto *search = new SearchBox(ui->searchEdit, ui->pageList, ui->pageWidget, ui->canList, mVesc, this);
    auto *find = viewMenu->addAction(tr("Find a Page or Parameter"));
    find->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
    connect(find, &QAction::triggered, this, [sidebar, search]() {
        sidebar->setChecked(true);
        // Showing the sidebar can resize the window, which closes the results.
        QTimer::singleShot(0, search, &SearchBox::focusSearch);
    });
    viewMenu->addSeparator();
    viewMenu->addAction(helpPanel->toggleViewAction());

    // Fade the ends of the page list only where there are more pages to scroll to.
    constexpr int fadeHeight = 18;
    auto *bar = ui->pageList->verticalScrollBar();
    auto *edges = new QVBoxLayout(ui->pageList);
    edges->setSizeConstraint(QLayout::SetNoConstraint);
    edges->setContentsMargins(0, 0, bar->sizeHint().width(), 0);
    edges->setSpacing(0);

    auto addFade = [edges](bool top) {
        QLinearGradient gradient(0, top ? 0 : fadeHeight, 0, top ? fadeHeight : 0);
        QColor color = Utility::getAppQColor("frameBackground");
        gradient.setColorAt(0, color);
        color.setAlpha(0);
        gradient.setColorAt(1, color);

        auto *fade = new QWidget;
        QPalette palette;
        palette.setBrush(QPalette::Window, gradient);
        fade->setPalette(palette);
        fade->setAutoFillBackground(true);
        fade->setAttribute(Qt::WA_TransparentForMouseEvents);
        fade->setFixedHeight(fadeHeight);
        edges->addWidget(fade);
        return fade;
    };
    auto *topFade = addFade(true);
    edges->addStretch();
    auto *bottomFade = addFade(false);
    auto updateFades = [bar, topFade, bottomFade]() {
        topFade->setVisible(bar->value() > bar->minimum());
        bottomFade->setVisible(bar->value() < bar->maximum());
    };
    connect(bar, &QScrollBar::valueChanged, this, updateFades);
    connect(bar, &QScrollBar::rangeChanged, this, updateFades);
    updateFades();

    auto showCurrent = [this]() {
        auto *item = ui->pageList->currentItem();
        const QRect rect = ui->pageList->visualItemRect(item);
        const int bottom = ui->pageList->viewport()->height() - fadeHeight;
        if (rect.isValid() && (rect.top() < fadeHeight || rect.bottom() >= bottom)) {
            ui->pageList->scrollToItem(item, QAbstractItemView::PositionAtCenter);
        }
    };
    connect(ui->pageList, &QListWidget::currentRowChanged, this, showCurrent);
    connect(bar, &QScrollBar::rangeChanged, this, showCurrent, Qt::QueuedConnection);
    connect(sidebar, &QAction::toggled, this, [this, showCurrent](bool show) {
        if (show) {
            ui->pageList->doItemsLayout();
            showCurrent();
        }
    }, Qt::QueuedConnection);

    connect(ui->pageWidget, &QStackedWidget::currentChanged, this, [this](int index) {
        polishPage(ui->pageWidget->widget(index));
    });
    connect(ui->actionSendAlive, &QAction::toggled, this, [this](bool on) {
        if (!on) {
            setRunning(nullptr);
        }
    });

    mVesc->fwConfig()->loadParamsXml(Utility::configPath("fw.xml"));
    Utility::configLoadLatest(mVesc);

    QMenu *fwMenu = new QMenu(this);
    fwMenu->setTitle("Load Firmware Configs");
    fwMenu->setIcon(Utility::getIcon("icons/Electronics-96.png"));
    for (auto fw: Utility::configSupportedFws()) {
        QAction *action = new QAction(fwMenu);
        action->setText(QString("%1.%2").arg(fw.first).arg(fw.second, 2, 10, QChar('0')));
        connect(action, &QAction::triggered, [this,fw]() {
            Utility::configLoad(mVesc, fw.first, fw.second);
        });
        fwMenu->addAction(action);
    }
    ui->menuTools->addMenu(fwMenu);

    QMenu *backupMenu = new QMenu(this);

    auto reloadBackupMenu = [this, backupMenu]() {
        backupMenu->clear();
        backupMenu->setTitle("Load Configuration Backups for UUID");
        backupMenu->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
        for (auto uuid: mVesc->confListBackups()) {
            QAction *action = new QAction(backupMenu);
            action->setIcon(Utility::getIcon("icons/Electronics-96.png"));
            QString txt = uuid;
            QString name = mVesc->confBackupName(uuid);
            if (!name.isEmpty()) {
                txt += " (" + name + ")";
            }
            action->setText(txt);
            connect(action, &QAction::triggered, [this,uuid]() {
                mVesc->confLoadBackup(uuid);
            });
            backupMenu->addAction(action);
        }
        ui->menuTools_2->addMenu(backupMenu);
    };

    reloadBackupMenu();
    connect(mVesc, &VescInterface::configurationBackupsChanged, reloadBackupMenu);

    reloadPages();

    connect(mVesc->mcConfig(), &ConfigParams::changedParamsChanged, this, &MainWindow::updateConfigChanges);
    connect(mVesc->appConfig(), &ConfigParams::changedParamsChanged, this, &MainWindow::updateConfigChanges);
    connect(mVesc, &VescInterface::portConnectedChanged, this, &MainWindow::updateConfigChanges);
    connect(mVesc, &VescInterface::fwRxChanged, this, &MainWindow::updateConfigChanges);

    mMcConfRead = false;
    mAppConfRead = false;
    mConfReadCanId = -1;
    mConfReadRequested = false;
    mConfReadFailed = false;

    // Only once requested from the device, so that a late reply from the device selected before does not count
    connect(mVesc->mcConfig(), &ConfigParams::updated, [this]() {
        mMcConfRead = mMcConfRead || mConfReadRequested;
    });
    connect(mVesc->appConfig(), &ConfigParams::updated, [this]() {
        mAppConfRead = mAppConfRead || mConfReadRequested;
    });

    // The configurations of the device do not match this VESC Tool. They are not tried again until
    // the device is connected or selected again, the other devices on the CAN-bus are still read.
    connect(mVesc->commands(), &Commands::deserializeConfigFailed, [this]() {
        mConfReadFailed = mConfReadFailed || (mConfReadRequested && !mVesc->isIgnoringCanChanges());
    });

    auto updateMotortype = [this]() {
        if (mVesc->getLastFwRxParams().hwType == HW_TYPE_VESC) {
            QString type = mVesc->mcConfig()->getParamEnumName("motor_type");
            ui->pageList->item(mPageNameIdList.value("motor_bldc"))->setHidden(type != "BLDC");
            ui->pageList->item(mPageNameIdList.value("motor_dc"))->setHidden(type != "DC");
            ui->pageList->item(mPageNameIdList.value("motor_foc"))->setHidden(type != "FOC");
            ui->pageList->item(mPageNameIdList.value("motor_gpdrive"))->setHidden(type != "GPD");
        }
    };

    auto updateAppToUse = [this]() {
        if (mVesc->getLastFwRxParams().hwType == HW_TYPE_VESC) {
            int type = mVesc->appConfig()->getParamEnum("app_to_use");
            ui->pageList->item(mPageNameIdList.value("app_ppm"))->setHidden
                    (!(type == 1 || type == 4 || type == 8));
            ui->pageList->item(mPageNameIdList.value("app_adc"))->setHidden
                    (!(type == 2 || type == 5 || type == 8 || type == 10));
            ui->pageList->item(mPageNameIdList.value("app_uart"))->setHidden
                    (!(type == 3 || type == 4 || type == 5 || type == 8));
            ui->pageList->item(mPageNameIdList.value("app_vescremote"))->setHidden
                    (!(type == 0 || type == 3 || type == 6 || type == 7 || type == 8));
            ui->pageList->item(mPageNameIdList.value("app_pas"))->setHidden
                    (!(type == 9 || type == 10));
        }
    };

    connect(mVesc, &VescInterface::fwRxChanged,
            [this, updateMotortype, updateAppToUse](bool rx, bool limited) {
        (void)limited;

        if (!rx) {
            return;
        }

        // Read the configurations of the device on every connect and CAN switch. The cached ones are
        // loaded before this, they are shown until the timer has read the ones on the device.
        mMcConfRead = false;
        mAppConfRead = false;
        mConfReadRequested = false;
        mConfReadFailed = false;
        // Not known while another CAN device is selected for a moment, it is taken when that ends
        mConfReadCanId = mVesc->isIgnoringCanChanges() ? -2 :
                         mVesc->commands()->getSendCan() ? mVesc->commands()->getCanSendId() : -1;

        FW_RX_PARAMS params = mVesc->getLastFwRxParams();

        if (params.hwType == HW_TYPE_VESC) {
            ui->pageList->item(mPageNameIdList.value("motor"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_general"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_bldc"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_dc"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_foc"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_gpdrive"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_pid"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_additional_info"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("motor_experiments"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_general"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_ppm"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_adc"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_uart"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_vescremote"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_nrf"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_pas"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("app_imu"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("data_rt"))->setHidden(false);
            ui->pageList->item(mPageNameIdList.value("data_sampled"))->setHidden(false);

            QTimer::singleShot(100, [updateMotortype,updateAppToUse]() {
                updateMotortype();
                updateAppToUse();
            });
        } else if (!mVesc->isDashConnected()) { // The user did not connect to it, so the pages stay as they were
            ui->pageList->item(mPageNameIdList.value("motor"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_general"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_bldc"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_dc"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_foc"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_gpdrive"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_pid"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_additional_info"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("motor_experiments"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_general"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_ppm"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_adc"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_uart"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_vescremote"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_nrf"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_pas"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("app_imu"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("data_rt"))->setHidden(true);
            ui->pageList->item(mPageNameIdList.value("data_sampled"))->setHidden(true);
        }
    });

    connect(mVesc, &VescInterface::dashDisconnected, this, &MainWindow::clearCanList);

    connect(mVesc, &VescInterface::configurationChanged, [updateMotortype, updateAppToUse, this]() {
        qDebug() << "Reloading user interface due to configuration change.";

        mMcConfRead = false;
        mAppConfRead = false;
        mConfReadFailed = false;

        mPageMotor->reloadParams();
        mPageBldc->reloadParams();
        mPageDc->reloadParams();
        mPageFoc->reloadParams();
        mPageGpd->reloadParams();
        mPageControllers->reloadParams();
        mPageMotorInfo->reloadParams();
        mPageAppGeneral->reloadParams();
        mPageAppPpm->reloadParams();
        mPageAppAdc->reloadParams();
        mPageAppUart->reloadParams();
        mPageAppNunchuk->reloadParams();
        mPageAppNrf->reloadParams();
        mPageAppPas->reloadParams();
        mPageAppImu->reloadParams();
        mPageFirmware->reloadParams();
        mPagePackage->reloadParams();
        mPageCanAnalyzer->reloadParams();
        mPageScripting->reloadParams();
        mPageLisp->reloadParams();

        updateMotortype();
        updateAppToUse();
    });

    connect(mVesc->mcConfig(), &ConfigParams::paramChangedEnum,
            [updateMotortype](QObject *src, QString name, int newParam) {
        (void)src;
        (void)newParam;
        if (name == "motor_type") {
            updateMotortype();
        }
    });

    connect(mVesc->appConfig(), &ConfigParams::paramChangedEnum,
            [updateAppToUse](QObject *src, QString name, int newParam) {
        (void)src;
        (void)newParam;
        if (name == "app_to_use") {
            updateAppToUse();
        }
    });

    connect(mVesc, &VescInterface::customConfigLoadDone, [this]() {
        ui->pageList->item(mPageNameIdList.value("app_custom_config_0"))->setHidden(mVesc->customConfigNum() < 1);
        ui->pageList->item(mPageNameIdList.value("app_custom_config_1"))->setHidden(mVesc->customConfigNum() < 2);
        ui->pageList->item(mPageNameIdList.value("app_custom_config_2"))->setHidden(mVesc->customConfigNum() < 3);

        if (mVesc->customConfig(0)) {
            auto item = ui->pageList->item(mPageNameIdList.value("app_custom_config_0"));
            PageListItem *widget = dynamic_cast<PageListItem*>(ui->pageList->itemWidget(item));
            widget->setName(mVesc->customConfig(0)->getParam("hw_name")->longName);
        }

        if (mVesc->customConfig(1)) {
            auto item = ui->pageList->item(mPageNameIdList.value("app_custom_config_1"));
            PageListItem *widget = dynamic_cast<PageListItem*>(ui->pageList->itemWidget(item));
            widget->setName(mVesc->customConfig(1)->getParam("hw_name")->longName);
        }

        if (mVesc->customConfig(2)) {
            auto item = ui->pageList->item(mPageNameIdList.value("app_custom_config_2"));
            PageListItem *widget = dynamic_cast<PageListItem*>(ui->pageList->itemWidget(item));
            widget->setName(mVesc->customConfig(2)->getParam("hw_name")->longName);
        }

        for (int i = 0;i < mVesc->customConfigNum();i++) {
            connect(mVesc->customConfig(i), &ConfigParams::changedParamsChanged,
                    this, &MainWindow::updateConfigChanges, Qt::UniqueConnection);

            // The page is named after its configuration as well
            QString page = QString("app_custom_config_%1").arg(i);
            QLabel *title = mPageNameIdList.contains(page) ? ui->pageWidget->widget(mPageNameIdList.value(page))->findChild<QLabel*>("pageTitle") : nullptr;
            if (title) {
                title->setText(mVesc->customConfig(i)->getParam("hw_name")->longName);
            }
        }
        updateConfigChanges();
    });

    qApp->installEventFilter(this);
    qInstallMessageHandler(myMessageOutput);

    mDebugTimer->start(10);
    mTimer->start(20);

    mPollRtTimer.start(int(1000.0 / mSettings.value("poll_rate_rt_data", 50).toDouble()));
    mPollAppTimer.start(int(1000.0 / mSettings.value("poll_rate_app_data", 50).toDouble()));
    mPollImuTimer.start(int(1000.0 / mSettings.value("poll_rate_imu_data", 50).toDouble()));
    mPollBmsTimer.start(int(1000.0 / mSettings.value("poll_rate_bms_data", 10).toDouble()));

    connect(&mPollRtTimer, &QTimer::timeout, [this]() {
        if (ui->actionRtData->isChecked()) {
            mPollManager.pollField(COMM_GET_STATS);
            mPollManager.pollField(COMM_GET_VALUES);
            mPollManager.pollField(COMM_GET_VALUES_SETUP);
            mPollRtTimer.setInterval(int(1000.0 / mSettings.value("poll_rate_rt_data", 50).toDouble()));
        }
    });

    connect(&mPollAppTimer, &QTimer::timeout, [this]() {
        if (ui->actionRtDataApp->isChecked()) {
            mPollManager.pollField(COMM_GET_DECODED_ADC);
            mPollManager.pollField(COMM_GET_DECODED_CHUK);
            mPollManager.pollField(COMM_GET_DECODED_PPM);
            mPollAppTimer.setInterval(int(1000.0 / mSettings.value("poll_rate_app_data", 50).toDouble()));
        }
    });

    connect(&mPollImuTimer, &QTimer::timeout, [this]() {
        if (ui->actionIMU->isChecked()) {
            mPollManager.pollField(COMM_GET_IMU_DATA);
            mPollImuTimer.setInterval(int(1000.0 / mSettings.value("poll_rate_imu_data", 50).toDouble()));
        }
    });

    connect(&mPollBmsTimer, &QTimer::timeout, [this]() {
        if (ui->actionrtDataBms->isChecked()) {
            mPollManager.pollField(COMM_BMS_GET_VALUES);
            mPollBmsTimer.setInterval(int(1000.0 / mSettings.value("poll_rate_bms_data", 10).toDouble()));
        }
    });

    mPortTimer.start(1000);
    connect(&mPortTimer, &QTimer::timeout, [this]() {
        if (!mVesc->isPortConnected() && mVesc->lastPortAvailable()) {
            ui->actionReconnect->setIcon(Utility::getIcon("icons/Connected-hl-96.png"));
        } else {
            ui->actionReconnect->setIcon(Utility::getIcon("icons/Connected-96.png"));
        }

        ui->actionReconnect->setEnabled(!mVesc->isPortConnected());
        ui->actionDisconnect->setEnabled(mVesc->isPortConnected());
    });

    mSettingSyncTimer.start(10000);
    connect(&mSettingSyncTimer, &QTimer::timeout, [this]() {
        mPageEspProg->saveStateToSettings();
        mPageFirmware->saveStateToSettings();
        mPageLisp->saveStateToSettings();
        mPageMotorComparison->saveStateToSettings();
        mPageScripting->saveStateToSettings();
        mPagePackage->saveStateToSettings();
    });

    // Restore size and position
    if (mSettings.contains("mainwindow/size")) {
        resize(mSettings.value("mainwindow/size").toSize());
    }

    // Restoring the position is not reliable on windows when the last position
    // was on an external monitor.
#ifndef Q_OS_WIN
    if (mSettings.contains("mainwindow/position")) {
        move(mSettings.value("mainwindow/position").toPoint());
    }
#endif

    if (mSettings.contains("mainwindow/maximized")) {
        bool maximized = mSettings.value("mainwindow/maximized").toBool();
        if (maximized) {
            showMaximized();
        }
    }

    // A window that starts small is compact before it is shown, with all of its pages, as the pages in the normal state
    // would make it larger
    if (!isVisible() && mSettings.contains("mainwindow/size") && updateCompact()) {
        for (int i = 0;i < ui->pageWidget->count();i++) {
            polishPage(ui->pageWidget->widget(i));
        }
    }

    mLastParamParserCPath = (mSettings.value("mainwindow/mLastParamParserCPath", "./confgenerator").toString());
    mLastMCConfigXMLPath  = (mSettings.value("mainwindow/mLastMCConfigXMLPath", "./vesc_mcconf").toString());
    mLastAppConfigXMLPath = (mSettings.value("mainwindow/mLastAppConfigXMLPath", "./vesc_appconf").toString());

    updateMotortype();
    updateAppToUse();

    ui->leftSplitter->setSizes(QList<int>({1000, 80}));
    mPageDebugPrint->printConsole("VESC® Tool " + mVersion + " started<br>");

    setAcceptDrops(true);
}

MainWindow::~MainWindow()
{
    delete mDeviceFiles; // Before mVesc, which it uses
    // Save settings
    mSettings.setValue("version", mVersion);
    mSettings.setValue("introVersion", VT_INTRO_VERSION);
    mSettings.setValue("mainwindow/position", pos());
    mSettings.setValue("mainwindow/maximized", isMaximized());
    mSettings.setValue("mainwindow/mLastParamParserCPath", mLastParamParserCPath);
    mSettings.setValue("mainwindow/mLastMCConfigXMLPath", mLastMCConfigXMLPath);
    mSettings.setValue("mainwindow/mLastAppConfigXMLPath", mLastAppConfigXMLPath);

    if (!isMaximized()) {
        mSettings.setValue("mainwindow/size", size());
    }

    delete ui;
}

bool MainWindow::eventFilter(QObject *object, QEvent *e)
{
    // The scrim leaves out the QML panel that shows the wizard and the bottom deck
    if ((object == mScrim || object == ui->deck) && (e->type() == QEvent::Resize || e->type() == QEvent::Show)) {
        QWidget *panel = mPageWelcome->findChild<QQuickWidget*>();
        mScrim->setMask(QRegion(mScrim->rect()) - QRect(panel->mapTo(ui->centralWidget, QPoint()), panel->size()) -
                        ui->deck->geometry());
    }

    if (!mVesc->isPortConnected()) {
        mKeyLeft = false;
        mKeyRight = false;
        mKeyCurrent = false;
        return false;
    }

    QKeyEvent *keyEvent = static_cast<QKeyEvent *>(e);

    if (e->type() == QEvent::KeyPress) {
        if (keyEvent->key() == Qt::Key_Escape) {
            ui->stopButton->animateClick();
            return false; // Return false to pass the escape-event on
        }
    }

    if (e->type() == QEvent::ApplicationDeactivate) {
        releaseKeys();
    }

    if (!ui->actionKeyboardControl->isChecked()) {
        releaseKeys();
        return false;
    }

    if (qApp->focusWidget() && QString(qApp->focusWidget()->metaObject()->className()).contains("edit",Qt::CaseInsensitive)) {
        ui->actionKeyboardControl->setEnabled(false);
        releaseKeys();
        return false;
    }
    ui->actionKeyboardControl->setEnabled(true);

    if (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) {
        bool isPress = e->type() == QEvent::KeyPress;

        switch(keyEvent->key()) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_PageDown:
            break;

        default:
            return false;
        }

        if(keyEvent->isAutoRepeat()) {
            return true;
        }

        switch(keyEvent->key()) {
        case Qt::Key_Up:
            mKeyCurrent = isPress;
            if (isPress) {
                mVesc->commands()->setCurrent(ui->currentBox->value());
                ui->actionSendAlive->setChecked(true);
                setRunning(ui->currentCell);
            } else {
                mVesc->commands()->setCurrent(0.0);
                ui->actionSendAlive->setChecked(false);
            }
            break;

        case Qt::Key_Down:
            mKeyCurrent = isPress;
            if (isPress) {
                mVesc->commands()->setCurrent(-ui->currentBox->value());
                ui->actionSendAlive->setChecked(true);
                setRunning(ui->currentCell);
            } else {
                mVesc->commands()->setCurrent(0.0);
                ui->actionSendAlive->setChecked(false);
            }
            break;

        case Qt::Key_Left:
            if (isPress) {
                mKeyLeft = true;
            } else {
                mKeyLeft = false;
            }
            break;

        case Qt::Key_Right:
            if (isPress) {
                mKeyRight = true;
            } else {
                mKeyRight = false;
            }
            break;

        case Qt::Key_PageDown:
            mKeyCurrent = isPress;
            if (isPress) {
                mVesc->commands()->setCurrentBrake(-ui->currentBox->value());
                ui->actionSendAlive->setChecked(true);
                setRunning(ui->currentCell);
            } else {
                mVesc->commands()->setCurrent(0.0);
                ui->actionSendAlive->setChecked(false);
            }
            break;

        default:
            break;
        }

        return true;
    }

    return false;
}

// A key release is lost when keyboard control is turned off, an edit takes the focus or the application is deactivated
void MainWindow::releaseKeys()
{
    mKeyLeft = false;
    mKeyRight = false;
    if (mKeyCurrent) {
        mKeyCurrent = false;
        mVesc->commands()->setCurrent(0.0);
        ui->actionSendAlive->setChecked(false);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (mPageLisp->hasUnsavedTabs()) {
        QMessageBox::StandardButton answer = QMessageBox::question(
                    this,
                    tr("Unsaved LispBM Tabs"),
                    tr("There are unsaved LispBM tabs open. Do you want to close "
                       "VESC Tool without saving them?"),
                    QMessageBox::Yes | QMessageBox::Cancel
                    );

        if (answer != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    } else if (mPageScripting->hasUnsavedTabs()) {
        QMessageBox::StandardButton answer = QMessageBox::question(
                    this,
                    tr("Unsaved Qml-Tabs"),
                    tr("There are unsaved Qml-tabs open. Do you want to close "
                       "VESC Tool without saving them?"),
                    QMessageBox::Yes | QMessageBox::Cancel
                    );

        if (answer != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    }

    event->setAccepted(confirmLeave(Leave::Close));
}

// Shows or hides the bonus widgets and restyles the widgets for a compact or a normal window. The bonus widgets come
// first: showing one lays out the window at once, and that takes long after the styles around it have changed.
static void restyle(const QList<QWidget*> &widgets, bool compact)
{
    for (QWidget *w: widgets) {
        if (w->property("bonus").toBool()) {
            w->setVisible(!compact);
        }
    }
    for (QWidget *w: widgets) {
        w->style()->polish(w);
    }
    // The children hear of it before their parents, which can then rely on the sizes of what is in them
    for (int i = widgets.size() - 1;i >= 0;i--) {
        QEvent change(QEvent::StyleChange);
        QCoreApplication::sendEvent(widgets.at(i), &change);
        widgets.at(i)->updateGeometry();
    }
}

// A small window is compact: the style sheet has tighter rules for it (MainWindow[compact="true"]) and the widgets
// with the property "bonus" are hidden.
void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);

    // A window that gets too small is compact at once, as the normal state needs the room. One that is dragged
    // larger stays compact until it stops, so that it does not switch back and forth at the limit, which takes a
    // moment each time. A single change of size sets the state at once, and so does every one before the window is
    // shown.
    if (!property("compact").toBool() || mResizeTime.hasExpired(150) || !testAttribute(Qt::WA_Mapped)) {
        updateCompact();
    }
    mResizeTime.start();
    mPolishTimer->start(150);
}

void MainWindow::updateToolbar()
{
    const bool compact = property("compact").toBool() || mNarrowToolbar->isChecked();
    if (ui->rail->property("compact").toBool() == compact) {
        return;
    }

    ui->rail->setProperty("compact", compact);
    restyle(ui->rail->findChildren<QWidget*>(), compact);
    ui->railLayout->setContentsMargins(3, compact ? 4 : 10, 4, compact ? 2 : 6);
    for (QBoxLayout *keys: {ui->linkKeysLayout, ui->configKeysLayout, ui->liveKeysColumns}) {
        keys->setDirection(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    }
    for (QLayout *keys: ui->rail->findChildren<QLayout*>()) {
        keys->setSpacing(keys == ui->railLayout ? 5 : compact ? 2 : 3);
    }

    QIcon can(compact ? QPixmap(Utility::getThemePath() + "icons/can_off.png") : Utility::getIcon("icons/can_off.png"));
    can.addPixmap(compact ? QPixmap(Utility::getThemePath() + "icons/can_on.png") : Utility::getIcon("icons/can_on.png"), QIcon::Normal, QIcon::On);
    ui->actionCanFwd->setIcon(can);
    QIcon help(Utility::getIcon(compact ? "icons/help_off.png" : "icons/help_wide_off.png"));
    help.addPixmap(Utility::getIcon(compact ? "icons/help_on.png" : "icons/help_wide_on.png"), QIcon::Normal, QIcon::On);
    ui->actionHelpPanelButton->defaultAction()->setIcon(help);
}

// Sets the state for the size of the window. True if that changed it.
bool MainWindow::updateCompact()
{
    // Below 1200 x 640 and at the smallest size of the normal state, which larger fonts make larger, the window is
    // compact, so that shrinking it always gets there. The limit has some play, so that a window near it does not
    // switch back and forth and is not made larger by the normal state.
    // The help panel docked in the window adds its width, which is not kept for when it floats or is closed.
    auto help = findChild<HelpPanel*>();
    int helpWidth = help && !help->isHidden() && !help->isFloating() ? 320 : 0;
    if (!property("compact").toBool()) {
        mNormalMin = mNormalMin.expandedTo(minimumSize() - QSize(helpWidth, 0));
    }
    QSize limit = QSize(1200, 640).expandedTo(mNormalMin + QSize(helpWidth + 4, 4)) + (property("compact").toBool() ? QSize(30, 20) : QSize(0, 0));
    bool compact = width() < limit.width() || height() < limit.height();
    if (compact != property("compact").toBool()) {
        // Restyling every widget at once takes long: the frame and the open page are restyled now, the other pages
        // later, one in each turn of the event loop. Cached sizes are dropped, as a hidden page does not redo its
        // layout by itself.
        setProperty("compact", compact);
        // Showing a widget lays out the window at once: it is laid out once, when all of it has changed
        ui->gridLayout->setEnabled(false);
        QList<QWidget*> frame({this});
        for (QWidget *w: findChildren<QWidget*>()) {
            if (w->window() == this && !ui->pageWidget->isAncestorOf(w) && !ui->rail->isAncestorOf(w)) {
                frame.append(w);
            }
        }
        restyle(frame, compact);
        polishPage(ui->pageWidget->currentWidget());
        // The other pages keep the sizes of the normal state until they are restyled, which would stop the window
        // on its way to the smallest size. The pages get the smallest size they had the last time meanwhile.
        ui->pageWidget->setMinimumSize(compact ? mCompactMin : QSize(0, 0));

        updateToolbar();
        QFontMetrics fm(font());
        int listWidth = fm.horizontalAdvance("Welcome & Wizards++++++++++++") * (compact ? 0.9 : 1.0);
        ui->pageList->setFixedWidth(listWidth);
        ui->canList->setFixedWidth(listWidth);
        ui->searchEdit->setFixedWidth(listWidth);
        ui->leftSplitter->setFixedWidth(listWidth);
        ui->pageList->setGridSize(QSize(0.85 * listWidth, fm.height() * (compact ? 1.4 : 1.6)));
        ui->deckLayout->setContentsMargins(compact ? QMargins(6, 2, 0, 2) : QMargins(12, 6, 0, 6));
        ui->deckLayout->setSpacing(compact ? 5 : 10);
        ui->gaugeLayout->setContentsMargins(compact ? QMargins(5, 2, 6, 2) : QMargins(12, 5, 6, 5));

        for (auto i = mPagePadding.begin();i != mPagePadding.end();i++) {
            i.key()->setContentsMargins(compact ? i.value() * 0.6 : i.value());
        }
        mDevToolsText->document()->setDocumentMargin(compact ? 8 : 24);
        for (QLayout *l: findChildren<QLayout*>()) {
            if (!ui->pageWidget->isAncestorOf(l->parentWidget())) {
                l->invalidate();
            }
        }
        ui->gridLayout->setEnabled(true);
        // The window gets its new layout now and not in a later turn of the event loop, so that it is not painted
        // in between. Not before it is shown, when the request would do nothing and be lost. The counts on the
        // write keys move with them.
        if (isVisible()) {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        }
        updateConfigChanges();
        return true;
    }
    return false;
}

// Restyles a page for the state of the window, if it is not styled for it yet, and drops its cached sizes
void MainWindow::polishPage(QWidget *page)
{
    bool compact = property("compact").toBool();
    if (page && page->property("compactStyle").toBool() != compact) {
        page->setProperty("compactStyle", compact);
        restyle(QList<QWidget*>({page}) + page->findChildren<QWidget*>(), compact);
        for (QLayout *l: page->findChildren<QLayout*>()) {
            l->invalidate();
        }
        ui->pageWidget->updateGeometry();
    }
}

// Restyles the next page that is not styled for the state of the window, and comes back for the one after it
void MainWindow::polishPages()
{
    // The window has stopped changing size. A new state is painted before the other pages follow.
    if (updateCompact()) {
        mPolishTimer->start(150);
        return;
    }
    for (int i = 0;i < ui->pageWidget->count();i++) {
        QWidget *page = ui->pageWidget->widget(i);
        if (page->property("compactStyle").toBool() != property("compact").toBool()) {
            polishPage(page);
            mPolishTimer->start(0);
            return;
        }
    }
    // Every page is restyled and they have their own smallest size again
    ui->pageWidget->setMinimumSize(0, 0);
    if (property("compact").toBool()) {
        mCompactMin = ui->pageWidget->minimumSizeHint();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    foreach (auto url, event->mimeData()->urls()) {
        auto path = url.path();
        if (path.endsWith(".xml", Qt::CaseInsensitive)) {
            if (ConfigParams::testXml(path, "MCConfiguration")) {
                mVesc->mcConfig()->loadXml(path, "MCConfiguration");
                event->acceptProposedAction();
            } else if (ConfigParams::testXml(path, "APPConfiguration")) {
                mVesc->appConfig()->loadXml(path, "APPConfiguration");
                event->acceptProposedAction();
            } else if (mVesc->customConfig(0) && ConfigParams::testXml(path, "CustomConfiguration")) {
                mVesc->customConfig(0)->loadXml(path, "CustomConfiguration");
                showPage(mVesc->customConfig(0)->getParam("hw_name")->longName);
                event->acceptProposedAction();
            }
        } else if (path.endsWith(".lisp", Qt::CaseInsensitive) ||
                   path.endsWith(".lbm", Qt::CaseInsensitive)) {
            if (mPageLisp->openFileTab(path)) {
                showPage("LispBM Scripting");
                event->acceptProposedAction();
            }
        } else if (path.endsWith(".qml", Qt::CaseInsensitive)) {
            if (mPageScripting->openFileTab(path)) {
                showPage("QML Scripting");
                event->acceptProposedAction();
            }
        } else if (path.endsWith(".dbc", Qt::CaseInsensitive)) {
            mPageCanAnalyzer->openDbc(path);
            showPage("CAN Tools");
            event->acceptProposedAction();
        }
    }
}

void MainWindow::timerSlotDebugMsg()
{
    QVector<DebugMsg> messages;
    quint64 dropped;
    {
        QMutexLocker locker(&myDebugMsgMutex);
        messages.swap(myDebugMsgs);
        dropped = myDebugMsgsDropped;
        myDebugMsgsDropped = 0;
    }

    if (dropped) {
        const auto notice = QString("Qt console overloaded: %1 messages omitted").arg(dropped);
        mPageDebugPrint->printConsole(notice + "<br>");
        mPageScripting->debugMsgRx(QtWarningMsg, notice);
    }

    // Never hold the producer mutex while touching Qt widgets.
    for (const auto &msg : messages) {
        // The engine names a .js file that is a module <file>.js#module
        const auto file = msg.file.section('#', 0, 0).toLower();

        if (msg.file.contains("qrc:/res/qml/myCode") ||
                msg.file.contains("qrc:/res/qml/DynamicLoader") ||
                msg.file.contains("qrc:/res/qml/MainLoader") ||
                file.endsWith(".qml") || file.endsWith(".js") || file.endsWith(".mjs")) {
            mPageScripting->debugMsgRx(msg.type, msg.msg);
        } else {
            QString strTmp;
            if (msg.isBad) {
                strTmp = "<font color=\"#00A1E4\">" + msg.msgLong + "</font><br>";
            } else {
                strTmp = msg.msgLong + "<br>";
            }
            mPageDebugPrint->printConsole(strTmp);
        }
    }
}

void MainWindow::timerSlot()
{
    // Update status label
    if (mStatusInfoTime) {
        mStatusInfoTime--;
        if (!mStatusInfoTime) {
            Utility::setStyleProperty(mStatusLabel, "state", "");
        }
    } else {
        QString str = mVesc->getConnectedPortName();
        if (str != mStatusLabel->text()) {
            mStatusLabel->setText(mVesc->getConnectedPortName());
            static QString statusLast = "";
            if (str != statusLast) {
                mPageDebugPrint->printConsole("Status: " + str + "<br>");
                statusLast = str;
            }
        }
    }

    // Rounded up so that 0.0 is never shown while the motor is still blocked
    qint64 estopLeft = (mEstopDeadline.remainingTime() + 99) / 100;
    QString stopText = estopLeft > 0 ? QString(" %1 s").arg(estopLeft / 10.0, 0, 'f', 1) : tr(" STOP");
    if (ui->stopButton->text() != stopText) {
        ui->stopButton->setText(stopText);
    }

    // Scan can bus on connect
    if (mVesc->isPortConnected() && ui->canList->count() == 0 &&
            ui->scanCanButton->isEnabled() && mVesc->fwRx() && mVesc->customConfigRxDone()) {
        on_scanCanButton_clicked();
    }

    if (ui->scanCanButton->isEnabled()) {
        ui->canList->setEnabled(mVesc->fwRx() && mVesc->customConfigRxDone());
        ui->actionCanFwd->setEnabled(ui->canList->isEnabled());
    } else {
        ui->canList->setEnabled(false);
        ui->actionCanFwd->setEnabled(ui->canList->isEnabled());
    }

    if (!mVesc->isIgnoringCanChanges()) {
        // CAN fwd
        if (ui->actionCanFwd->isChecked() != mVesc->commands()->getSendCan()) {
            ui->actionCanFwd->setChecked(mVesc->commands()->getSendCan());
        }

        if (ui->canList->isEnabled()) {
            if (mVesc->commands()->getSendCan()) {
                int id_set = mVesc->commands()->getCanSendId();
                for (int i = 1; i <  ui->canList->count(); i++) {
                    int id = 0;
                    auto current = ui->canList->itemWidget(ui->canList->item(i));
                    bool ok = QMetaObject::invokeMethod(current, "getID", Q_RETURN_ARG(int, id));

                    if (ok && id == id_set) {
                        ui->canList->setCurrentRow(i);
                        break;
                    }
                }
            } else {
                ui->canList->setCurrentRow(0);
            }
        }
    }

    // Send alive command once every 10 iterations
    if (ui->actionSendAlive->isChecked()) {
        static int alive_cnt = 0;
        alive_cnt++;
        if (alive_cnt >= 10) {
            alive_cnt = 0;
            mVesc->commands()->sendAlive();
        }
    }

    // If disconnected for a short time clear the can list so it scans on reconnect.
    // Also disable CAN fwd for newer users who try to reconnect to non-existent CAN device from different setup.
    static int disconected_cnt = 0;
    disconected_cnt++;

    // Read the configurations if they haven't been read since connecting to or selecting the device. Not while
    // another CAN device is selected for a moment, e.g. for a scan or before its firmware version is received.
    if (mVesc->isPortConnected()) {
        static int conf_cnt = 0;
        disconected_cnt = 0;
        conf_cnt++;
        if (conf_cnt >= 20) {
            conf_cnt = 0;

            int canId = mVesc->commands()->getSendCan() ? mVesc->commands()->getCanSendId() : -1;
            if (mConfReadCanId == -2 && !mVesc->isIgnoringCanChanges()) {
                mConfReadCanId = canId;
            }

            if (!mConfReadFailed && !mVesc->isIgnoringCanChanges() && canId == mConfReadCanId &&
                    mVesc->fwRx() && mVesc->getLastFwRxParams().hwType == HW_TYPE_VESC) {
                if (!mMcConfRead) {
                    mVesc->commands()->getMcconf();
                    mConfReadRequested = true;
                }

                if (!mAppConfRead) {
                    mVesc->commands()->getAppConf();
                    mConfReadRequested = true;
                }
            }
        }
    }

    if (disconected_cnt >= 40 && (ui->canList->count() > 0 || !ui->scanCanButton->isEnabled())) {
        clearCanList();
    }

    // Disable all data streaming when uploading firmware
    if (mVesc->getFwUploadProgress() > 0.1) {
        ui->actionSendAlive->setChecked(false);
        ui->actionRtData->setChecked(false);
        ui->actionRtDataApp->setChecked(false);
        ui->actionIMU->setChecked(false);
        ui->actionKeyboardControl->setChecked(false);
        ui->actionrtDataBms->setChecked(false);
        mPageLisp->disablePolling();
    }

    // Handle key events
    static double keyPower = 0.0;
    static double lastKeyPower = 0.0;
    const double lowPower = 0.18;
    const double lowPowerRev = 0.1;
    const double highPower = 0.9;
    const double highPowerRev = 0.3;
    const double lowStep = 0.02;
    const double highStep = 0.01;

    if (mKeyRight && mKeyLeft) {
        if (keyPower >= lowPower) {
            stepTowards(keyPower, highPower, highStep);
        } else if (keyPower <= -lowPower) {
            stepTowards(keyPower, -highPowerRev, highStep);
        } else if (keyPower >= 0) {
            stepTowards(keyPower, highPower, lowStep);
        } else {
            stepTowards(keyPower, -highPowerRev, lowStep);
        }
    } else if (mKeyRight) {
        if (fabs(keyPower) > lowPower) {
            stepTowards(keyPower, lowPower, highStep);
        } else {
            stepTowards(keyPower, lowPower, lowStep);
        }
    } else if (mKeyLeft) {
        if (fabs(keyPower) > lowPower) {
            stepTowards(keyPower, -lowPowerRev, highStep);
        } else {
            stepTowards(keyPower, -lowPowerRev, lowStep);
        }
    } else {
        stepTowards(keyPower, 0.0, lowStep * 3);
    }

    if (keyPower != lastKeyPower) {
        lastKeyPower = keyPower;
        mVesc->commands()->setDutyCycle(keyPower);
        ui->actionSendAlive->setChecked(true);
        setRunning(keyPower != 0.0 ? ui->dutyCell : nullptr);
    }

    // Run startup checks
    static bool has_run_start_checks = false;
    if (!has_run_start_checks) {
        if (mSettings.contains("introVersion")) {
            if (mSettings.value("introVersion").toInt() != VT_INTRO_VERSION) {
                mSettings.setValue("intro_done", false);
            }
        } else {
            mSettings.setValue("intro_done", false);
        }

        if (!mSettings.contains("intro_done")) {
            mSettings.setValue("intro_done", false);
        }

        if (!mSettings.value("intro_done").toBool()) {
            StartupWizard w(mVesc, this);
            w.exec();
        }

        if (!mSettings.value("intro_done").toBool()) {
            QMessageBox::critical(this,
                                  tr("Warning"),
                                  tr("You have not finished the VESC Tool introduction. You must do that "
                                     "in order to use VESC Tool."));
            QCoreApplication::quit();
        }

        has_run_start_checks = true;
        if (mPageLisp->openUnsavedCode()) {
            showPage("LispBM Scripting");
        }
        checkUdev();
        Utility::checkVersion(mVesc);
    }
}

void MainWindow::showStatusInfo(QString info, bool isGood)
{
    if (isGood) {
        Utility::setStyleProperty(mStatusLabel, "state", "ok");
        mPageDebugPrint->printConsole("Status: " + info + "<br>");
    } else {
        Utility::setStyleProperty(mStatusLabel, "state", "bad");
        mPageDebugPrint->printConsole("<font color=\"#00A1E4\">Status: " + info + "</font><br>");
    }

    mStatusInfoTime = (80 * 20) / mTimer->interval();
    mStatusLabel->setText(info);
}

void MainWindow::showMessageDialog(const QString &title, const QString &msg, bool isGood, bool richText)
{
    (void)richText;

    if (isGood) {
        QMessageBox::information(this, title, msg);
    } else {
        QMessageBox::warning(this, title, msg);
    }
}

void MainWindow::showFwUpdateAvailable(const QString &title, const QString &msg)
{
    QMessageBox box(QMessageBox::Warning, title, msg, QMessageBox::Ok, this);
    box.setCheckBox(new QCheckBox(tr("Don't show again")));
    box.exec();

    if (box.checkBox()->isChecked()) {
        mVesc->setShowFwUpdateAvailable(false);
    }
}

void MainWindow::serialPortNotWritable(const QString &port)
{
    (void)port;

#ifdef Q_OS_LINUX
    QMessageBox::StandardButton reply;
    reply = QMessageBox::warning(this,
                                 tr("Connect Serial Port"),
                                 tr("The serial port is not writable. This can usually be fixed by "
                                    "adding your user to the dialout, uucp and/or lock groups. Would "
                                    "you like to do that?"),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    if (reply == QMessageBox::Yes) {
        QString name = qgetenv("USER");
        if (name.isEmpty()) {
            name = qgetenv("USERNAME");
        }

        bool hasDialout = !runCmd("getent", QStringList() << "group" << "dialout").isEmpty();
        bool hasUucp = !runCmd("getent", QStringList() << "group" << "uucp").isEmpty();
        bool hasLock = !runCmd("getent", QStringList() << "group" << "lock").isEmpty();

        QString grps;
        if (hasDialout) {
            grps += "dialout";
        }

        if (hasUucp) {
            if (!grps.isEmpty()) {
                grps += ",";
            }
            grps += "uucp";
        }

        if (hasLock) {
            if (!grps.isEmpty()) {
                grps += ",";
            }
            grps += "lock";
        }

        QProcess process;
        process.setEnvironment(QProcess::systemEnvironment());
        process.start("pkexec", QStringList() << "usermod" << "-aG" << grps << name);
        waitProcess(process);
        if (process.exitCode() == 0) {
            showMessageDialog(tr("Command Result"),
                              tr("Result from command:\n\n"
                                 "%1\n"
                                 "You have to reboot for this "
                                 "change to take effect.").
                              arg(QString(process.readAllStandardOutput())),
                              true, false);
        } else {
            showMessageDialog(tr("Command Result"),
                              tr("Running command failed."),
                              false, false);
        }
        process.close();
    }
#endif
}

void MainWindow::valuesReceived(MC_VALUES values, unsigned int mask)
{
    (void)mask;
    // The firmware gives the motor current as negative while the motor brakes, in either direction
    ui->dispCurrent->setBraking(values.current_motor < 0.0);
    ui->dispCurrent->setVal(values.current_motor);
    ui->dispDuty->setVal(values.duty_now * 100.0);
}

void MainWindow::paramChangedDouble(QObject *src, QString name, double newParam)
{
    (void)src;
    if (name == "l_current_max") {
        ui->dispCurrent->setRange(fabs(newParam));
    } else if (name == "l_current_min") {
        ui->dispCurrent->setRangeNeg(fabs(newParam));
    }
}

void MainWindow::mcConfigCheckResult(QStringList paramsNotSet)
{
    if (!paramsNotSet.isEmpty()) {
        ParamDialog::showParams(tr("Parameters truncated"),
                                tr( "The following parameters were truncated or not updated. That can happen because "
                                    "they were set outside their allowed limits or because the write failed. In case the "
                                    "write failed you can try writing them again."),
                                mVesc->mcConfig(),
                                paramsNotSet,
                                this);
    }
}

void MainWindow::on_actionReconnect_triggered()
{
    mVesc->reconnectLastPort();
}

void MainWindow::on_actionDisconnect_triggered()
{
    if (confirmLeave(Leave::Disconnect)) {
        mVesc->disconnectPort();
    }
}

void MainWindow::on_actionReboot_triggered()
{
    mVesc->commands()->reboot();
}

void MainWindow::on_actionShutdown_triggered()
{
    mVesc->commands()->shutdown();
}

void MainWindow::on_stopButton_clicked()
{
    mVesc->commands()->setCurrent(0);
    int estopMs = mSettings.value("estop_ms", 5000).toInt();
    mVesc->commands()->motorEstop(estopMs);
    mEstopDeadline.setRemainingTime(estopMs);
    mPageExperiments->stop();
    ui->actionSendAlive->setChecked(false);
}

void MainWindow::on_fullBrakeButton_clicked()
{
    mVesc->commands()->setDutyCycle(0);
    ui->actionSendAlive->setChecked(true);
    setRunning(ui->fullBrakeButton);
}

void MainWindow::on_actionReadMcconf_triggered()
{
    mVesc->commands()->getMcconf();
}

void MainWindow::on_actionReadMcconfDefault_triggered()
{
    mVesc->commands()->getMcconfDefault();
}

void MainWindow::on_actionWriteMcconf_triggered()
{
    // The ack is awaited in an event loop, where another click would start a write inside this one
    ui->actionWriteMcconf->setEnabled(false);
    mVesc->commands()->setMcconfAck();
    ui->actionWriteMcconf->setEnabled(true);
}

void MainWindow::on_actionReadAppconf_triggered()
{
    mVesc->commands()->getAppConf();
}

void MainWindow::on_actionReadAppconfDefault_triggered()
{
    mVesc->commands()->getAppConfDefault();
}

void MainWindow::on_actionWriteAppconf_triggered()
{
    ui->actionWriteAppconf->setEnabled(false);
    mVesc->commands()->setAppConfAck();
    ui->actionWriteAppconf->setEnabled(true);
}

void MainWindow::on_actionSaveMotorConfXml_triggered()
{
    QString path;
    path = QFileDialog::getSaveFileName(this,
                                        tr("Choose where to save the motor configuration XML file"),
                                        mLastMCConfigXMLPath,
                                        tr("Xml files (*.xml)"));

    if (path.isNull()) {
        return;
    }

    if (!path.toLower().endsWith(".xml")) {
        path += ".xml";
    }

    bool res = mVesc->mcConfig()->saveXml(path, "MCConfiguration");

    if (res) {
        showStatusInfo("Saved motor configuration", true);
        mLastMCConfigXMLPath = path;
    } else {
        showMessageDialog(tr("Save motor configuration"),
                          tr("Could not save motor configuration:<BR>"
                             "%1").arg(mVesc->mcConfig()->xmlStatus()),
                          false, false);
    }
}

void MainWindow::on_actionLoadMotorConfXml_triggered()
{
    QString path;
    path = QFileDialog::getOpenFileName(this,
                                        tr("Choose motor configuration file to load"),
                                        mLastMCConfigXMLPath,
                                        tr("Xml files (*.xml)"));

    if (path.isNull()) {
        return;
    }

    bool res = mVesc->mcConfig()->loadXml(path, "MCConfiguration");

    if (res) {
        showStatusInfo("Loaded motor configuration", true);
        mLastMCConfigXMLPath = path;
    } else {
        showMessageDialog(tr("Load motor configuration"),
                          tr("Could not load motor configuration:<BR>"
                             "%1").arg(mVesc->mcConfig()->xmlStatus()),
                          false, false);
    }
}

void MainWindow::on_actionSaveAppconfXml_triggered()
{
    QString path;
    path = QFileDialog::getSaveFileName(this,
                                        tr("Choose where to save the app configuration XML file"),
                                        mLastAppConfigXMLPath,
                                        tr("Xml files (*.xml)"));

    if (path.isNull()) {
        return;
    }

    if (!path.toLower().endsWith(".xml")) {
        path += ".xml";
    }

    bool res = mVesc->appConfig()->saveXml(path, "APPConfiguration");

    if (res) {
        showStatusInfo("Saved app configuration", true);
        mLastAppConfigXMLPath = path;
    } else {
        showMessageDialog(tr("Save app configuration"),
                          tr("Could not save app configuration:<BR>"
                             "%1").arg(mVesc->appConfig()->xmlStatus()),
                          false, false);
    }
}

void MainWindow::on_actionLoadAppconfXml_triggered()
{
    QString path;
    path = QFileDialog::getOpenFileName(this,
                                        tr("Choose app configuration file to load"),
                                        mLastAppConfigXMLPath,
                                        tr("Xml files (*.xml)"));

    if (path.isNull()) {
        return;
    }

    bool res = mVesc->appConfig()->loadXml(path, "APPConfiguration");

    if (res) {
        showStatusInfo("Loaded app configuration", true);
        mLastAppConfigXMLPath = path;
    } else {
        showMessageDialog(tr("Load app configuration"),
                          tr("Could not load app configuration:<BR>"
                             "%1").arg(mVesc->appConfig()->xmlStatus()),
                          false, false);
    }
}

void MainWindow::on_actionExit_triggered()
{
    // Closes the windows first, which asks about code that is not saved
    qApp->quit();
}

#ifndef Q_OS_IOS
void MainWindow::on_actionLaunchBoardConfigurator_triggered()
{
    QString program = qApp->arguments()[0];
    QStringList params = QStringList() << "--useBoardSetupWindow" ;
    if (close()) {
        qApp->quit();
        QProcess::startDetached(program, params);
    }
}

void MainWindow::on_actionLaunchMobileTool_triggered()
{
    QString program = qApp->arguments()[0];
    QStringList params = QStringList() << "--useMobileUi" ;
    if (close()) {
        qApp->quit();
        QProcess::startDetached(program, params);
    }
}
#endif

void MainWindow::on_actionAbout_triggered()
{
    QMessageBox::about(this, "VESC Tool", Utility::aboutText());
}

void MainWindow::on_actionLibrariesUsed_triggered()
{
    HelpDialog::showHelp(this, tr("Libraries Used"), Utility::librariesText());
}

void MainWindow::on_dutyButton_clicked()
{
    mVesc->commands()->setDutyCycle(ui->dutyBox->value());
    ui->actionSendAlive->setChecked(true);
    setRunning(ui->dutyCell);
}

void MainWindow::on_currentButton_clicked()
{
    mVesc->commands()->setCurrent(ui->currentBox->value());
    ui->actionSendAlive->setChecked(true);
    setRunning(ui->currentCell);
}

void MainWindow::on_speedButton_clicked()
{
    mVesc->commands()->setRpm(int(ui->speedBox->value()));
    ui->actionSendAlive->setChecked(true);
    setRunning(ui->speedCell);
}

void MainWindow::on_posButton_clicked()
{
    mVesc->commands()->setPos(ui->posBox->value());
    ui->actionSendAlive->setChecked(true);
    setRunning(ui->posCell);
}

void MainWindow::on_brakeCurrentButton_clicked()
{
    mVesc->commands()->setCurrentBrake(ui->brakeCurrentBox->value());
    ui->actionSendAlive->setChecked(true);
    setRunning(ui->brakeCurrentCell);
}

void MainWindow::on_handbrakeButton_clicked()
{
    mVesc->commands()->setHandbrake(ui->handbrakeBox->value());
    ui->actionSendAlive->setChecked(true);
    setRunning(ui->handbrakeCell);
}

// Marks the cell or the brake key of the command that was sent last, until the commands are no longer kept alive
void MainWindow::setRunning(QWidget *cell)
{
    for (QFrame *c: ui->deck->findChildren<QFrame*>(QString(), Qt::FindDirectChildrenOnly)) {
        Utility::setStyleProperty(c, "running", c == cell);
    }
    Utility::setStyleProperty(ui->fullBrakeButton, "running", cell == ui->fullBrakeButton);
}

void MainWindow::addPageItem(QString name, QString icon, QString groupIcon, bool bold, bool indented)
{
    QFontMetrics fm(this->font());
    int width = fm.horizontalAdvance("Welcome & Wizards++++++++++");
    int height = fm.height();
    QListWidgetItem *item = new QListWidgetItem();
    item->setSizeHint(QSize(width,height));
    ui->pageList->addItem(item);
    PageListItem *li = new PageListItem(name, icon, this);
    li->setBold(bold);
    li->setIndented(indented);
    ui->pageList->setItemWidget(item, li);
    // The search places an indented page under the page before it that is not indented
    item->setData(Qt::UserRole, indented);

    // The name of the page goes to the left of its tabs, or in a row above the page when it has none. The pages
    // of the motor and app configuration are named after it and get a write button.
    QWidget *page = ui->pageWidget->widget(ui->pageList->count() - 1);
    QAction *write = groupIcon.contains("mcconf") ? ui->actionWriteMcconf :
                     groupIcon.contains("appconf") ? ui->actionWriteAppconf : nullptr;
    QLabel *title = page->findChild<QLabel*>("pageTitle");
    QTabWidget *tabs = page->findChild<QTabWidget*>(QString(), Qt::FindDirectChildrenOnly);
    QVBoxLayout *layout = qobject_cast<QVBoxLayout*>(page->layout());
    QLayout *titleRow = nullptr;
    if (!title && (tabs || layout)) {
        title = new QLabel;
        title->setObjectName("pageTitle");
        title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        QToolButton *button = nullptr;
        if (write) {
            button = new QToolButton;
            button->setDefaultAction(write);
            button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            button->setObjectName("pageWriteButton");
        }

        if (tabs && (!layout || layout->indexOf(tabs) == 0)) {
            // The name ends with a short line before the tabs
            QWidget *corner = new QWidget;
            QHBoxLayout *cornerLayout = new QHBoxLayout(corner);
            cornerLayout->setContentsMargins(0, 0, 11, 0);
            cornerLayout->setSpacing(0);
            QFrame *rule = new QFrame;
            rule->setObjectName("pageTitleRule");
            rule->setFixedSize(1, 18);
            cornerLayout->addWidget(title);
            cornerLayout->addWidget(rule);
            tabs->setCornerWidget(corner, Qt::TopLeftCorner);
            if (button) {
                tabs->setCornerWidget(button, Qt::TopRightCorner);
            }
        } else {
            QHBoxLayout *row = new QHBoxLayout;
            row->addWidget(title);
            row->addStretch();
            if (button) {
                row->addWidget(button);
            }
            titleRow = row;
        }
    } else if (title && layout && layout->itemAt(0)->layout()) {
        // The row keeps the spacing it has in the page, which it may only inherit.
        titleRow = layout->itemAt(0)->layout();
        titleRow->setSpacing(titleRow->spacing());
        layout->takeAt(0);
    }
    if (titleRow) {
        // The row is as high as a row of tabs and has the same line under it, with the same room below: the
        // spacing of the page is taken off it. A page that is all QML is not padded, so its row is.
        title->setProperty("row", true);
        QFrame *rule = new QFrame;
        rule->setObjectName("pageTitleRule");
        rule->setFixedHeight(1);
        int side = page->findChild<QQuickWidget*>(QString(), Qt::FindDirectChildrenOnly) ? 12 : 0;
        QVBoxLayout *head = new QVBoxLayout;
        head->setContentsMargins(side, 0, side, 10);
        head->setSpacing(0);
        head->addLayout(titleRow);
        head->addWidget(rule);
        layout->insertLayout(0, head);
        layout->insertSpacing(1, -layout->spacing());
        mPagePadding.insert(head, head->contentsMargins());
    }
    if (title) {
        title->setText(write ? QString("<font color=\"%1\">%2 &nbsp;/&nbsp;</font> %3").
                               arg(Utility::getAppHexColor("mutedText"), write == ui->actionWriteMcconf ? tr("Motor") : tr("App"), name) : name);
    }
    page->setProperty("writeAction", QVariant::fromValue<QObject*>(write));

    // The same room around the content of every page, or of each of its tabs. Not around a page that is all QML.
    // The name of the page is at the top, as high as on the pages where the room is inside the tabs.
    QList<QWidget*> padded = {page};
    if (tabs && layout && layout->count() == 1) {
        padded.clear();
        for (int i = 0;i < tabs->count();i++) {
            padded.append(tabs->widget(i));
        }
    }
    for (QWidget *w: padded) {
        if (w->layout() && !w->findChild<QQuickWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
            w->layout()->setContentsMargins(12, (w == page && title) ? 0 : 10, 12, 10);
            mPagePadding.insert(w->layout(), w->layout()->contentsMargins());
        }
    }
    // Where the tabs share the page, the room at the sides is around the page: the name lines up with the names of
    // the other pages and every tab starts its content at the same height
    if (tabs && padded.first() == page) {
        if (title && title->parentWidget() != page) {
            title->setProperty("inset", true);
        }
        for (int i = 0;i < tabs->count();i++) {
            if (tabs->widget(i)->layout()) {
                tabs->widget(i)->layout()->setContentsMargins(0, 10, 0, 0);
                mPagePadding.insert(tabs->widget(i)->layout(), tabs->widget(i)->layout()->contentsMargins());
            }
        }
    }
}

void MainWindow::saveParamFileDialog(QString conf, bool wrapIfdef)
{
    ConfigParams *params = nullptr;

    if (conf.toLower() == "mcconf") {
        params = mVesc->mcConfig();
    } else if (conf.toLower() == "appconf") {
        params = mVesc->appConfig();
    } else {
        qWarning() << "Invalid conf" << conf;
        return;
    }

    QString path;
    path = QFileDialog::getSaveFileName(this,
                                        tr("Choose where to save the configuration header file"),
                                        QString("./%1_default").arg(conf.toLower()),
                                        tr("h files (*.h)"));

    if (path.isNull()) {
        return;
    }

    if (path.contains(" ")) {
        showMessageDialog(tr("Save header"),
                          tr("Spaces are not allowed in the filename."),
                          false, false);
        return;
    }

    if (!path.toLower().endsWith(".h")) {
        path += ".h";
    }

    bool res = params->saveCDefines(path, wrapIfdef);

    if (res) {
        showStatusInfo("Saved C header", true);
    } else {
        showMessageDialog(tr("Save header"),
                          tr("Could not save header"),
                          false, false);
    }
}

static QString changeList(ConfigParams *conf, int max)
{
    QString list;
    const QStringList changed = conf->getChangedParams();
    for (int i = 0;i < qMin(changed.size(), max);i++) {
        list += QString("\n%1: %2 \u2192 %3").arg(conf->getLongName(changed.at(i)),
                                                  conf->getReference()->getParamValueString(changed.at(i)),
                                                  conf->getParamValueString(changed.at(i)));
    }
    return list;
}

// Only configurations that have been read from the device
QList<ConfigParams*> MainWindow::unwrittenConfigs()
{
    QList<ConfigParams*> configs;
    if (!mVesc->isPortConnected() || !mVesc->fwRx()) {
        return configs;
    }

    if (mVesc->getFwSupportsConfiguration()) {
        if (mMcConfRead) {
            configs.append(mVesc->mcConfig());
        }
        if (mAppConfRead) {
            configs.append(mVesc->appConfig());
        }
    }
    for (int i = 0;i < mVesc->customConfigNum();i++) {
        configs.append(mVesc->customConfig(i));
    }

    configs.removeIf([](ConfigParams *conf) { return conf->getChangedParams().isEmpty(); });
    return configs;
}

bool MainWindow::writeChanges()
{
    QProgressDialog dialog(tr("Writing changes..."), QString(), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();

    for (ConfigParams *conf: unwrittenConfigs()) {
        // A scan selects other devices for a moment
        int canId = mVesc->commands()->getSendCan() ? mVesc->commands()->getCanSendId() : -1;
        if (mVesc->isIgnoringCanChanges() || canId != mConfReadCanId) {
            return false;
        }

        bool confirmed = false;
        if (conf == mVesc->mcConfig() || conf == mVesc->appConfig()) {
            confirmed = Utility::writeConfigBlocking(mVesc, conf == mVesc->mcConfig());
        } else {
            for (int i = 0;i < mVesc->customConfigNum();i++) {
                if (conf == mVesc->customConfig(i)) {
                    mVesc->commands()->customConfigSet(i, conf);
                    confirmed = Utility::waitSignal(mVesc->commands(), SIGNAL(customConfigAckReceived(int)), 4000);
                    break;
                }
            }
        }

        if (!confirmed || !mVesc->isPortConnected() || unwrittenConfigs().contains(conf)) {
            return false;
        }
    }

    return true;
}

// Returns false to stay on the device
bool MainWindow::confirmLeave(Leave leave)
{
    if (mLeaving) {
        return false;
    }

    const QList<ConfigParams*> configs = unwrittenConfigs();
    if (configs.isEmpty()) {
        return true;
    }

    constexpr int maxLines = 12;
    int count = 0;
    QString list;
    for (ConfigParams *conf: configs) {
        list += changeList(conf, maxLines - qMin(count, maxLines));
        count += conf->getChangedParams().size();
    }
    if (count > maxLines) {
        list += "\n" + tr("and %n more", "", count - maxLines);
    }

    QString writeText = tr("Write and Disconnect");
    QString skipText = tr("Disconnect Without Writing");
    if (leave == Leave::SwitchDevice) {
        writeText = tr("Write and Switch");
        skipText = tr("Switch Without Writing");
    } else if (leave == Leave::Close) {
        writeText = tr("Write and Close");
        skipText = tr("Close Without Writing");
    }

    mLeaving = true;
    QMessageBox box(QMessageBox::Warning, tr("Unwritten Changes"),
                    tr("These changes are not written to the device. They will be lost if you do not write them."),
                    QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(list.trimmed());
    QAbstractButton *write = box.addButton(writeText, QMessageBox::AcceptRole);
    QAbstractButton *skip = box.addButton(skipText, QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    Utility::setStyleProperty(box.button(QMessageBox::Cancel), "plainDefault", true);
    box.exec();

    bool res = box.clickedButton() == skip;
    if (box.clickedButton() == write) {
        res = writeChanges();
        if (!res) {
            QMessageBox::warning(this, tr("Write Changes"),
                                 tr("The device did not confirm that all changes were written. Check the "
                                    "connection and try again."));
        }
    }
    mLeaving = false;

    return res;
}

// Marks the write buttons and the pages that have parameters not written to the device, while connected
// to one. The motor and app configurations only on a motor controller, the other devices do not have them.
void MainWindow::updateConfigChanges()
{
    bool connected = mVesc->isPortConnected();
    bool motorConfs = connected && mVesc->getFwSupportsConfiguration();
    int mcChanges = motorConfs ? mVesc->mcConfig()->getChangedParams().size() : 0;
    int appChanges = motorConfs ? mVesc->appConfig()->getChangedParams().size() : 0;

    // The tool tip of a write key lists what it would write: the value on the VESC and the new one
    auto changes = [](ConfigParams *conf, int count) {
        QString list = changeList(conf, 12);
        return count > 12 ? list + "\n" + tr("and %n more", "", count - 12) : list;
    };
    ui->actionWriteMcconf->setToolTip(mcChanges > 0 ? tr("Write motor configuration (%n unwritten change(s))", "", mcChanges) +
                                                      changes(mVesc->mcConfig(), mcChanges) : tr("Write motor configuration"));
    ui->actionWriteAppconf->setToolTip(appChanges > 0 ? tr("Write app configuration (%n unwritten change(s))", "", appChanges) +
                                                        changes(mVesc->appConfig(), appChanges) : tr("Write app configuration"));

    // The write keys of the toolbar and the write buttons of the pages count the changes
    for (auto write: {qMakePair(ui->actionWriteMcconf, mcChanges), qMakePair(ui->actionWriteAppconf, appChanges)}) {
        for (QObject *object: write.first->associatedObjects()) {
            QToolButton *button = qobject_cast<QToolButton*>(object);
            if (!button) {
                continue;
            }

            // The count is a small disc. On a key of the toolbar it hangs over the top right corner, so it
            // belongs to the toolbar and not to the key, which would cut it off.
            bool key = ui->rail->isAncestorOf(button);
            QWidget *owner = key ? ui->rail : button;
            QLabel *badge = owner->findChild<QLabel*>(button->objectName() + "Badge", Qt::FindDirectChildrenOnly);
            if (!badge) {
                badge = new QLabel(owner);
                badge->setObjectName(button->objectName() + "Badge");
                badge->setProperty("badge", true);
                badge->setAlignment(Qt::AlignCenter);
                badge->setAttribute(Qt::WA_TransparentForMouseEvents);
            }
            badge->setNum(write.second);
            badge->adjustSize();
            QPoint corner = button->mapTo(owner, QPoint(button->width(), 0));
            badge->move(corner.x() - badge->width() + (key ? 5 : -21), key ? corner.y() - 5 : (button->height() - badge->height()) / 2);
            badge->raise();
            badge->setVisible(write.second > 0);
            Utility::setStyleProperty(button, "changed", write.second > 0);
            button->setVisible(key || write.second > 0);
        }
    }

    for (int i = 0;i < ui->pageList->count();i++) {
        PageListItem *item = dynamic_cast<PageListItem*>(ui->pageList->itemWidget(ui->pageList->item(i)));
        QWidget *page = ui->pageWidget->widget(i);
        if (!item || !page) {
            continue;
        }

        bool custom = false;
        for (int c = 0;c < 3;c++) {
            custom = custom || i == mPageNameIdList.value(QString("app_custom_config_%1").arg(c), -1);
        }

        bool changed = (i == mPageNameIdList.value("motor", -1) && mcChanges > 0) ||
                       (i == mPageNameIdList.value("app", -1) && appChanges > 0);
        for (ParamTable *t: page->findChildren<ParamTable*>()) {
            changed = changed || t->hasChanges();
        }
        item->setChanged((custom ? connected : motorConfs) && changed);
    }
}

void MainWindow::showPage(const QString &name)
{
    for (int i = 0;i < ui->pageList->count();i++) {
        PageListItem *p = dynamic_cast<PageListItem*>(ui->pageList->itemWidget(ui->pageList->item(i)));
        if (p->name() == name) {
            ui->pageList->setCurrentRow(i);
            break;
        }
    }
}

void MainWindow::reloadPages()
{
    // Remove pages (if any)
    ui->pageList->clear();
    while (ui->pageWidget->count() != 0) {
        QWidget* widget = ui->pageWidget->widget(0);
        ui->pageWidget->removeWidget(widget);
        widget->deleteLater();
    }

    // The pages are made in the widget that they belong to, as moving them there would style all of their widgets again
    mPageWelcome = new PageWelcome(ui->pageWidget);
    mPageWelcome->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageWelcome);
    QString theme = Utility::getThemePath();
    addPageItem(tr("Welcome & Wizards"),  theme + "icons/Home-96.png", "", true);
    // The motor and input wizards open on the welcome page, from wherever they are started
    auto startFocWizard = [this]() {
        ui->pageList->setCurrentRow(ui->pageWidget->indexOf(mPageWelcome));
        mPageWelcome->startSetupWizardFocQml();
    };
    auto startAppWizard = [this]() {
        ui->pageList->setCurrentRow(ui->pageWidget->indexOf(mPageWelcome));
        mPageWelcome->startSetupWizardApp();
    };
    connect(ui->actionAutoSetupFOC, &QAction::triggered, this, startFocWizard);
    connect(ui->actionMotorSetupWizard, SIGNAL(triggered(bool)),
            mPageWelcome, SLOT(startSetupWizardMotor()));
    connect(ui->actionAppSetupWizard, &QAction::triggered, this, startAppWizard);
    connect(ui->actionSetupMotorsFOCQuick, SIGNAL(triggered(bool)),
            mPageWelcome, SLOT(startSetupWizardFocSimple()));
    // A wizard on the Welcome page is modal: the window except the bottom deck is dimmed and takes no input
    mScrim = new QWidget(ui->centralWidget);
    mScrim->setAutoFillBackground(true);
    mScrim->setPalette(Utility::getAppQColor("overlay"));
    mScrim->hide();
    mScrim->installEventFilter(this);
    ui->gridLayout->addWidget(mScrim, 0, 0, ui->gridLayout->rowCount(), ui->gridLayout->columnCount());
    connect(mPageWelcome, &PageWelcome::wizardOpenChanged, [this](bool open) {
        menuBar()->setEnabled(!open);
        mScrim->setVisible(open);
    });

    mPageConnection = new PageConnection(ui->pageWidget);
    mPageConnection->setVesc(mVesc);
    mPageConnection->setLeaveCheck([this](bool switchDevice) {
        return confirmLeave(switchDevice ? Leave::SwitchDevice : Leave::Disconnect);
    });
    ui->pageWidget->addWidget(mPageConnection);
    addPageItem(tr("Connection"),  theme + "icons/Connected-96.png", "", true);

    mPageFirmware = new PageFirmware(ui->pageWidget);
    mPageFirmware->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageFirmware);
    addPageItem(tr("Firmware"),  theme + "icons/Electronics-96.png", "", true);

    mPagePackage = new PageVescPackage(ui->pageWidget);
    mPagePackage->setVesc(mVesc);
    ui->pageWidget->addWidget(mPagePackage);
    addPageItem(tr("VESC Packages"),  theme + "icons/Package-96.png", "", true);

    mPageMotorSettings = new PageMotorSettings(ui->pageWidget);
    mPageMotorSettings->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageMotorSettings);
    addPageItem(tr("Motor Settings"),  theme + "icons/motor.png", "", true);
    mPageNameIdList.insert("motor", ui->pageList->count() - 1);
    connect(mPageMotorSettings, &PageMotorSettings::startFocWizard, this, startFocWizard);

    mPageMotor = new PageMotor(ui->pageWidget);
    mPageMotor->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageMotor);
    addPageItem(tr("General"),  theme + "icons/Horizontal Settings Mixer-96.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_general", ui->pageList->count() - 1);

    mPageBldc = new PageBldc(ui->pageWidget);
    mPageBldc->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageBldc);
    addPageItem(tr("BLDC"),  theme + "icons/bldc.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_bldc", ui->pageList->count() - 1);

    mPageDc = new PageDc(ui->pageWidget);
    mPageDc->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageDc);
    addPageItem(tr("DC"),  theme + "icons/Car Battery-96.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_dc", ui->pageList->count() - 1);

    mPageFoc = new PageFoc(ui->pageWidget);
    mPageFoc->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageFoc);
    addPageItem(tr("FOC"),  theme + "icons/3ph_sine.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_foc", ui->pageList->count() - 1);

    mPageGpd = new PageGPD(ui->pageWidget);
    mPageGpd->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageGpd);
    addPageItem(tr("GPDrive"),  theme + "icons/3ph_sine.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_gpdrive", ui->pageList->count() - 1);

    mPageControllers = new PageControllers(ui->pageWidget);
    mPageControllers->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageControllers);
    addPageItem(tr("PID Controllers"),  theme + "icons/Speed-96.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_pid", ui->pageList->count() - 1);

    mPageMotorInfo = new PageMotorInfo(ui->pageWidget);
    mPageMotorInfo->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageMotorInfo);
    addPageItem(tr("Additional Info"),  theme + "icons/About-96.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_additional_info", ui->pageList->count() - 1);

    mPageExperiments = new PageExperiments(ui->pageWidget);
    mPageExperiments->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageExperiments);
    addPageItem(tr("Experiments"),  theme + "icons/Calculator-96.png",
                theme + "icons/mcconf.png", false, true);
    mPageNameIdList.insert("motor_experiments", ui->pageList->count() - 1);

    mPageAppSettings = new PageAppSettings(ui->pageWidget);
    mPageAppSettings->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppSettings);
    addPageItem(tr("App Settings"),  theme + "icons/Outgoing Data-96.png", "", true);
    mPageNameIdList.insert("app", ui->pageList->count() - 1);
    connect(mPageAppSettings, &PageAppSettings::startAppWizard, this, startAppWizard);

    mPageAppGeneral = new PageAppGeneral(ui->pageWidget);
    mPageAppGeneral->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppGeneral);
    addPageItem(tr("General"),  theme + "icons/Horizontal Settings Mixer-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_general", ui->pageList->count() - 1);

    mPageAppPpm = new PageAppPpm(ui->pageWidget);
    mPageAppPpm->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppPpm);
    addPageItem(tr("PPM"),  theme + "icons/Controller-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_ppm", ui->pageList->count() - 1);

    mPageAppAdc = new PageAppAdc(ui->pageWidget);
    mPageAppAdc->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppAdc);
    addPageItem(tr("ADC"),  theme + "icons/Potentiometer-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_adc", ui->pageList->count() - 1);

    mPageAppUart = new PageAppUart(ui->pageWidget);
    mPageAppUart->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppUart);
    addPageItem(tr("UART"),  theme + "icons/Rs 232 Male-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_uart", ui->pageList->count() - 1);

    mPageAppNunchuk = new PageAppNunchuk(ui->pageWidget);
    mPageAppNunchuk->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppNunchuk);
    addPageItem(tr("VESC Remote"),  theme + "icons/icons8-fantasy-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_vescremote", ui->pageList->count() - 1);

    mPageAppNrf = new PageAppNrf(ui->pageWidget);
    mPageAppNrf->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppNrf);
    addPageItem(tr("Nrf"),  theme + "icons/Online-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_nrf", ui->pageList->count() - 1);

    mPageAppPas = new PageAppPas(ui->pageWidget);
    mPageAppPas->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppPas);
    addPageItem(tr("PAS"),  theme + "icons/icons8-fantasy-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_pas", ui->pageList->count() - 1);

    mPageAppImu = new PageAppImu(ui->pageWidget);
    mPageAppImu->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageAppImu);
    addPageItem(tr("IMU"),  theme + "icons/Gyroscope-96.png",
                theme + "icons/appconf.png", false, true);
    mPageNameIdList.insert("app_imu", ui->pageList->count() - 1);

    mPageCustomConfig0 = new PageCustomConfig(ui->pageWidget);
    mPageCustomConfig0->setVesc(mVesc);
    mPageCustomConfig0->setConfNum(0);
    ui->pageWidget->addWidget(mPageCustomConfig0);
    addPageItem("Config0",  theme + "icons/Electronics-96.png", "", true);
    mPageNameIdList.insert("app_custom_config_0", ui->pageList->count() - 1);
    ui->pageList->item(ui->pageList->count() - 1)->setHidden(true);

    mPageCustomConfig1 = new PageCustomConfig(ui->pageWidget);
    mPageCustomConfig1->setVesc(mVesc);
    mPageCustomConfig1->setConfNum(1);
    ui->pageWidget->addWidget(mPageCustomConfig1);
    addPageItem(tr("Config1"),  theme + "icons/Electronics-96.png", "", true);
    mPageNameIdList.insert("app_custom_config_1", ui->pageList->count() - 1);
    ui->pageList->item(ui->pageList->count() - 1)->setHidden(true);

    mPageCustomConfig2 = new PageCustomConfig(ui->pageWidget);
    mPageCustomConfig2->setVesc(mVesc);
    mPageCustomConfig2->setConfNum(2);
    ui->pageWidget->addWidget(mPageCustomConfig2);
    addPageItem(tr("Config2"),  theme + "icons/Electronics-96.png", "", true);
    mPageNameIdList.insert("app_custom_config_2", ui->pageList->count() - 1);
    ui->pageList->item(ui->pageList->count() - 1)->setHidden(true);

    mPageDataAnalysis = new PageDataAnalysis(ui->pageWidget);
    mPageDataAnalysis->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageDataAnalysis);
    addPageItem(tr("Data Analysis"),  theme + "icons/Line Chart-96.png", "", true);

    mPageRtData = new PageRtData(ui->pageWidget);
    mPageRtData->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageRtData);
    addPageItem(tr("Realtime Data"),  theme + "icons/rt_off.png", "", false, true);
    mPageNameIdList.insert("data_rt", ui->pageList->count() - 1);

    mPageSampledData = new PageSampledData(ui->pageWidget);
    mPageSampledData->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageSampledData);
    addPageItem(tr("Sampled Data"),  theme + "icons/Line Chart-96.png", "", false, true);
    mPageNameIdList.insert("data_sampled", ui->pageList->count() - 1);

    auto experimentPlot = new ExperimentPlot(ui->pageWidget);
    experimentPlot->setVesc(mVesc);
    ui->pageWidget->addWidget(experimentPlot);
    addPageItem(tr("Experiment Plot"),  theme + "icons/rt_off.png", "", false, true);
    mPageNameIdList.insert("data_experiment", ui->pageList->count() - 1);

    mPageImu = new PageImu(ui->pageWidget);
    mPageImu->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageImu);
    addPageItem(tr("IMU Data"),  theme + "icons/Gyroscope-96.png", "", false, true);
    mPageNameIdList.insert("data_imu", ui->pageList->count() - 1);

    mPageBms = new PageBms(ui->pageWidget);
    mPageBms->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageBms);
    addPageItem(tr("BMS Data"),  theme + "icons/icons8-battery-100.png", "", false, true);
    mPageNameIdList.insert("data_bms", ui->pageList->count() - 1);

    mPageLogAnalysis = new PageLogAnalysis(ui->pageWidget);
    mPageLogAnalysis->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageLogAnalysis);
    addPageItem(tr("Log Analysis"),  theme + "icons/Waypoint Map-96.png", "", false, true);

    mPageMotorComparison = new PageMotorComparison(ui->pageWidget);
    mPageMotorComparison->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageMotorComparison);
    addPageItem(tr("Motor Analysis"),  theme + "icons/motor.png", "", false, true);
    mPageNameIdList.insert("motor_comparison", ui->pageList->count() - 1);

    QWidget *devTools = new QWidget(ui->pageWidget);
    mDevToolsText = new VTextBrowser;
    Utility::setToolDescription(mDevToolsText, "dev_tools_description");
    (new QVBoxLayout(devTools))->addWidget(mDevToolsText);
    ui->pageWidget->addWidget(devTools);
    addPageItem(tr("VESC Dev Tools"),  theme + "icons/v_icon-96.png", "", true);

    mPageTerminal = new PageTerminal(ui->pageWidget);
    mPageTerminal->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageTerminal);
    addPageItem("Terminal",  theme + "icons/Console-96.png", "", false, true);

    mPageScripting = new PageScripting(ui->pageWidget);
    mPageScripting->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageScripting);
    addPageItem("QML Scripting",  theme + "icons_textedit/Outdent-96.png", "", false, true);

    mPageLisp = new PageLisp(ui->pageWidget);
    mPageLisp->setVesc(mVesc);
    connect(mPreferences, &Preferences::settingsSaved, mPageLisp, [this]() { mPageLisp->updateLispServer(true); });
    ui->pageWidget->addWidget(mPageLisp);
    addPageItem("LispBM Scripting",  theme + "icons_textedit/Outdent-96.png", "", false, true);

    mPageCanAnalyzer = new PageCanAnalyzer(ui->pageWidget);
    mPageCanAnalyzer->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageCanAnalyzer);
    addPageItem(tr("CAN Tools"),  theme + "icons/can_off.png", "", false, true);

    mPageDisplayTool = new PageDisplayTool(ui->pageWidget);
    ui->pageWidget->addWidget(mPageDisplayTool);
    addPageItem(tr("Display Tool"),  theme + "icons/Calculator-96.png", "", false, true);

    mPageDebugPrint = new PageDebugPrint(ui->pageWidget);
    ui->pageWidget->addWidget(mPageDebugPrint);
    addPageItem(tr("Debug Console"),  theme + "icons/Bug-96.png", "", false, true);

    mPageEspProg = new PageEspProg(ui->pageWidget);
    mPageEspProg->setVesc(mVesc);
    ui->pageWidget->addWidget(mPageEspProg);
    addPageItem(tr("ESP Programmer"),  theme + "icons/Electronics-96.png", "", true);

    /*
     * Page IDs
     *
     * motor
     * motor_general
     * motor_bldc
     * motor_dc
     * motor_foc
     * motor_gpdrive
     * motor_pid
     * motor_additional_info
     * motor_experiments
     * motor_comparison
     * app
     * app_general
     * app_ppm
     * app_adc
     * app_uart
     * app_vescremote
     * app_nrf
     * app_imu
     * app_custom_config_0
     * app_custom_config_1
     * app_custom_config_2
     * data_rt
     * data_sampled
     * data_experiment
     * data_imu
     * data_bms
     */

    // Adjust sizes
    QFontMetrics fm(this->font());
    int width = fm.horizontalAdvance("Welcome & Wizards++++++++++++");
    int height = fm.height()*1.6;

    for(int i = 0; i < ui->pageList->count(); i++) {
        QListWidgetItem *item = ui->pageList->item(i);
        item->setSizeHint(QSize(item->sizeHint().width(), height));

        // Keep pins independent of page order and translated labels.
        const auto *page = ui->pageWidget->widget(i);
        const QString id = mPageNameIdList.key(i, QString::fromLatin1(page->metaObject()->className()));
        item->setData(SearchBox::PageIdRole, id);
    }

    ui->pageList->setMinimumWidth(width);
    ui->pageList->setMaximumWidth(width);
    ui->canList->setMinimumWidth(width);
    ui->canList->setMaximumWidth(width);
    ui->searchEdit->setFixedWidth(width);
    ui->scanCanButton->setMaximumWidth(width);

    ui->pageList->setCurrentRow(0);
    ui->pageList->setGridSize(QSize(0.85*width , height));
    ui->pageWidget->setCurrentIndex(0);
}

void MainWindow::checkUdev()
{
    // Check if udev rules for modemmanager are installed
#ifdef Q_OS_LINUX
    QFileInfo fi_mm("/lib/udev/rules.d/77-mm-usb-device-blacklist.rules");
    if (fi_mm.exists()) {
        QFileInfo fi_vesc("/lib/udev/rules.d/45-vesc.rules");
        if (!fi_vesc.exists()) {
            QMessageBox::StandardButton reply;
            reply = QMessageBox::information(this,
                                             tr("Modemmanager"),
                                             tr("It looks like modemmanager is installed on your system, and that "
                                                "there are no VESC udev rules installed. This will cause a delay "
                                                "from when you plug in the device until you can use it. Would you like "
                                                "to add a udev rule to prevent modemmanager from grabbing the device?"),
                                             QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

            if (reply == QMessageBox::Yes) {
                QFile f_vesc(QDir::temp().absoluteFilePath(fi_vesc.fileName()));
                if (!f_vesc.open(QIODevice::WriteOnly | QIODevice::Text)) {
                    showMessageDialog(tr("Create File Error"),
                                      f_vesc.errorString(),
                                      false, false);
                    return;
                }

                f_vesc.write("# Prevent modemmanager from grabbing the VESC\n"
                             "ATTRS{idVendor}==\"0483\", ATTRS{idProduct}==\"5740\", ENV{ID_MM_DEVICE_IGNORE}=\"1\"\n");
                f_vesc.close();

                QFileInfo fi_new(f_vesc);
                QProcess process;
                process.setEnvironment(QProcess::systemEnvironment());
                process.start("pkexec", QStringList() <<
                              "mv" <<
                              fi_new.absoluteFilePath() <<
                              fi_vesc.absolutePath());
                waitProcess(process);

                if (process.exitCode() == 0) {
                    QMessageBox::StandardButton reply;
                    reply = QMessageBox::information(this,
                                                     tr("Modemmanager"),
                                                     tr("The udev rule was created successfully. Would you like "
                                                        "to reload udev to apply the new rule?"),
                                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

                    if (reply == QMessageBox::Yes) {
                        QProcess process;
                        process.setEnvironment(QProcess::systemEnvironment());
                        process.start("pkexec", QStringList() <<
                                      "udevadm" <<
                                      "control" <<
                                      "--reload-rules");
                        waitProcess(process);

                        if (process.exitCode() == 0) {
                            showMessageDialog(tr("Command Result"),
                                              tr("Reloaded udev rules sucessfully."),
                                              true, false);
                        } else {
                            QString out = process.readAll();

                            if (out.isEmpty()) {
                                showMessageDialog(tr("Command Result"),
                                                  tr("Could not reload udev rules. A reboot is probably "
                                                     "required for this change to take effect."),
                                                  false, false);
                            }
                        }
                        process.close();
                    }
                } else {
                    showMessageDialog(tr("Command Result"),
                                      tr("Could not move rules file:\n\n"
                                         "%1").
                                      arg(QString(process.readAllStandardOutput())),
                                      false, false);
                }
                process.close();
            }
        }
    }
#endif
}
#ifdef Q_OS_LINUX
bool MainWindow::waitProcess(QProcess &process, bool block, int timeoutMs)
{
    bool wasEnables = isEnabled();
    bool killed = false;

    if (block) {
        setEnabled(false);
    }

    process.waitForStarted();

    QEventLoop loop;
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.start(timeoutMs);
    connect(&process, SIGNAL(finished(int)), &loop, SLOT(quit()));
    connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
    loop.exec();

    if (process.state() == QProcess::Running) {
        process.kill();
        process.waitForFinished();
        killed = true;
    }

    setEnabled(wasEnables);

    return !killed;
}

QString MainWindow::runCmd(QString cmd, QStringList args)
{
    QProcess process;
    process.setEnvironment(QProcess::systemEnvironment());
    process.start(cmd, args);
    waitProcess(process);
    QString res = process.readAllStandardOutput();
    process.close();
    return res;
}
#endif

void MainWindow::on_pageList_currentRowChanged(int currentRow)
{
    if (currentRow >= 0) {
        ui->pageWidget->setCurrentIndex(currentRow);
    }

    for (int i = 0;i < ui->pageList->count();i++) {
        PageListItem *item = dynamic_cast<PageListItem*>(ui->pageList->itemWidget(ui->pageList->item(i)));
        if (item) {
            item->setSelected(i == currentRow);
        }
    }

    // The column of toolbar keys that reads and writes what is on this page
    QObject *write = ui->pageWidget->currentWidget() ? ui->pageWidget->currentWidget()->property("writeAction").value<QObject*>() : nullptr;
    Utility::setStyleProperty(ui->motorKeysLabel, "current", write == ui->actionWriteMcconf);
    Utility::setStyleProperty(ui->appKeysLabel, "current", write == ui->actionWriteAppconf);
}

void MainWindow::on_actionParameterEditorMcconf_triggered()
{
    ParameterEditor *p = new ParameterEditor(this);
    p->setAttribute(Qt::WA_DeleteOnClose);
    p->setParams(mVesc->mcConfig());
    p->show();
}

void MainWindow::on_actionParameterEditorAppconf_triggered()
{
    ParameterEditor *p = new ParameterEditor(this);
    p->setAttribute(Qt::WA_DeleteOnClose);
    p->setParams(mVesc->appConfig());
    p->show();
}

void MainWindow::on_actionPreferences_triggered()
{
    Preferences::showWindow();
}

void MainWindow::on_actionDeviceFiles_triggered()
{
    // Kept when it is closed, as a transfer that is cancelled then still has to return to the QML code
    if (!mDeviceFiles) {
        mDeviceFiles = new QQuickView;
        mDeviceFiles->setTitle(tr("Device Files"));
        mDeviceFiles->setTransientParent(windowHandle());
        mDeviceFiles->setResizeMode(QQuickView::SizeRootObjectToView);
        Utility::sharpenQmlImages(mDeviceFiles->engine());
        mDeviceFiles->rootContext()->setContextProperty("VescIf", mVesc);
        mDeviceFiles->rootContext()->setContextProperty("Utility", new Utility(mDeviceFiles));
        mDeviceFiles->setSource(QUrl("qrc:/res/qml/DeviceFilesPanel.qml"));
        mDeviceFiles->setMinimumSize(QSize(400, 400));
        mDeviceFiles->resize(800, 640);
    }

    mDeviceFiles->show();
    mDeviceFiles->raise();
    mDeviceFiles->requestActivate();
}

void MainWindow::on_actionMotorCalculator_triggered()
{
    (new MotorCalculator(mVesc->mcConfig(), this))->show();
}

void MainWindow::on_actionLanguageModel_triggered()
{
    Preferences::showSection(Preferences::LanguageModel);
}

void MainWindow::on_actionParameterEditorInfo_triggered()
{
    ParameterEditor *p = new ParameterEditor(this);
    p->setAttribute(Qt::WA_DeleteOnClose);
    p->setParams(mVesc->infoConfig());
    p->show();
}

void MainWindow::on_actionParameterEditorFW_triggered()
{
    ParameterEditor *p = new ParameterEditor(this);
    p->setAttribute(Qt::WA_DeleteOnClose);
    p->setParams(mVesc->fwConfig());
    p->show();
}

void MainWindow::on_actionParameterEditorCustomConf0_triggered()
{
    auto conf = mVesc->customConfig(0);

    if (conf) {
        ParameterEditor *p = new ParameterEditor(this);
        p->setAttribute(Qt::WA_DeleteOnClose);
        p->setParams(conf);
        p->show();
    } else {
        mVesc->emitMessageDialog("Edit Custom Config 0",
                                 "The connected hardware does not have a custom configuration.",
                                 false);
    }
}

void MainWindow::on_actionSaveMotorConfigurationHeader_triggered()
{
    saveParamFileDialog("mcconf", false);
}

void MainWindow::on_actionSaveAppConfigurationHeader_triggered()
{
    saveParamFileDialog("appconf", false);
}

void MainWindow::on_actionSaveMotorConfigurationHeaderWrap_triggered()
{
    saveParamFileDialog("mcconf", true);
}

void MainWindow::on_actionSaveAppConfigurationHeaderWrap_triggered()
{
    saveParamFileDialog("appconf", true);
}

void MainWindow::on_actionTerminalPrintFaults_triggered()
{
    mVesc->commands()->sendTerminalCmd("faults");
    showPage("Terminal");
}

void MainWindow::on_actionTerminalShowHelp_triggered()
{
    mVesc->commands()->sendTerminalCmd("help");
    showPage("Terminal");
}

void MainWindow::on_actionTerminalClear_triggered()
{
    mPageTerminal->clearTerminal();
    showPage("Terminal");
}

void MainWindow::on_actionTerminalPrintThreads_triggered()
{
    mVesc->commands()->sendTerminalCmd("threads");
    showPage("Terminal");
}

void MainWindow::on_actionTerminalDRVResetLatchedFaults_triggered()
{
    mVesc->commands()->sendTerminalCmd("drv_reset_faults");
}

void MainWindow::on_actionCanFwd_triggered()
{
    bool checked = ui->actionCanFwd->isChecked();

    if (checked && mVesc->commands()->getCanSendId() < 0) {
        ui->actionCanFwd->setChecked(false);
        mVesc->emitMessageDialog("CAN Forward",
                                 "No CAN device is selected. Go to the connection page and select one.",
                                 false, false);
    } else if (confirmLeave(Leave::SwitchDevice) && mVesc->isPortConnected()) {
        mVesc->commands()->setSendCan(checked);
    }
}

void MainWindow::on_actionSafetyInformation_triggered()
{
    HelpDialog::showHelp(this, mVesc->infoConfig(), "wizard_startup_usage");
}

void MainWindow::on_actionWarrantyStatement_triggered()
{
    HelpDialog::showHelp(this, mVesc->infoConfig(), "wizard_startup_warranty");
}

void MainWindow::on_actionVESCToolChangelog_triggered()
{
    HelpDialog::showVescToolChangelog(this);
}

void MainWindow::on_actionFirmwareChangelog_triggered()
{
    HelpDialog::showFwChangelog(this);
}

void MainWindow::on_actionExpressChangelog_triggered()
{
    HelpDialog::showExpressChangelog(this);
}

void MainWindow::on_actionVESCProjectForums_triggered()
{
    QDesktopServices::openUrl(QUrl("https://vesc-project.com/forum"));
}

void MainWindow::on_actionVESC_Discord_triggered()
{
    QDesktopServices::openUrl(QUrl("https://discord.gg/JgvV5NwYts"));
}

void MainWindow::on_actionLicense_triggered()
{
    HelpDialog::showHelp(this, mVesc->infoConfig(), "gpl_text");
}

void MainWindow::on_posBox_editingFinished()
{
    //    on_posButton_clicked();
}

void MainWindow::on_posBox_valueChanged(double arg1)
{
    (void)arg1;
    //    on_posButton_clicked();
}

void MainWindow::on_actionExportConfigurationParser_triggered()
{
    QString path;
    path = QFileDialog::getSaveFileName(this,
                                        tr("Choose where to save the parser C source and header file"),
                                        mLastParamParserCPath,
                                        tr("C Source/Header files (*.c *.h)"));

    if (path.isNull()) {
        return;
    }

    Utility::createParamParserC(mVesc, path);
    mLastParamParserCPath = path;
}

void MainWindow::on_actionBackupConfiguration_triggered()
{
    bool ok;
    QString name = QInputDialog::getText(this, "Backup name (Optional)",
                                         "Name (can be blank):", QLineEdit::Normal,
                                         "", &ok);
    if (ok) {
        mVesc->confStoreBackup(false, name);
    }
}

void MainWindow::on_actionRestoreConfiguration_triggered()
{
    mVesc->confRestoreBackup(false);
}

void MainWindow::on_actionClearConfigurationBackups_triggered()
{
    QMessageBox::StandardButton reply;
    reply = QMessageBox::warning(this,
                                 tr("Warning"),
                                 tr("This is going to remove all configuration backups for "
                                    "this instance of VESC Tool. Continue?"),
                                 QMessageBox::Yes | QMessageBox::Cancel);

    if (reply == QMessageBox::Yes) {
        mVesc->confClearBackups();
    }
}

void MainWindow::on_actionBackupConfigurationsCAN_triggered()
{
    bool ok;
    QString name = QInputDialog::getText(this, "Backup name (Optional)",
                                         "Name (can be blank):", QLineEdit::Normal,
                                         "", &ok);
    if (ok) {
        QProgressDialog dialog("Backing up configurations...", QString(), 0, 0, this);
        dialog.setWindowModality(Qt::WindowModal);
        dialog.show();
        mVesc->confStoreBackup(true, name);
    }
}

void MainWindow::on_actionRestoreConfigurationsCAN_triggered()
{
    QProgressDialog dialog("Restoring configurations...", QString(), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();
    mVesc->confRestoreBackup(true);
}

void MainWindow::clearCanList()
{
    ui->canList->clear();
    ui->canListLabel->setText(tr("CAN DEVICES"));
    mVesc->commands()->setSendCan(false);
    ui->scanCanButton->setEnabled(true);
    ui->pageList->item(mPageNameIdList.value("app_custom_config_0"))->setHidden(true);
    ui->pageList->item(mPageNameIdList.value("app_custom_config_1"))->setHidden(true);
    ui->pageList->item(mPageNameIdList.value("app_custom_config_2"))->setHidden(true);
}

void MainWindow::on_scanCanButton_clicked()
{
    mPageWelcome->setCanMotorId(-1);
    ui->canList->clear();
    if (mVesc->isPortConnected()) {
        ui->canListLabel->setText(tr("Scanning CAN…"));
        ui->scanCanButton->setEnabled(false);
        mVesc->canTmpOverride(false, -1);
        mVesc->commands()->pingCan();
        mVesc->canTmpOverrideEnd();
    } else {
        ui->canListLabel->setText(tr("CAN DEVICES"));
        mVesc->emitMessageDialog(
                    "Scan CAN",
                    "Please connect before scanning", false);
    }
}

void MainWindow::pingCanRx(QVector<int> devs, bool isTimeout)
{
    // Other pages can also request a CAN scan.
    if (ui->scanCanButton->isEnabled() || ui->canList->count() > 0) {
        return;
    }
    if (!mVesc->isPortConnected()) {
        ui->canListLabel->setText(tr("CAN DEVICES"));
        ui->scanCanButton->setEnabled(true);
        return;
    }

    ui->canList->setEnabled(false);
    ui->actionCanFwd->setEnabled(false);

    QFontMetrics fm(this->font());
    int width = fm.horizontalAdvance("Welcome & Wizards++++++++++");
    int height = fm.height()*1.1;
    int canMotorId = -1;

    // Read the local firmware last for the firmware pages, but show it first in the list.
    const int canCount = devs.size();
    devs.append(-1);
    for (int dev: devs) {
        FW_RX_PARAMS params;
        bool ok = Utility::getFwVersionBlockingCan(mVesc, &params, dev);
        // The blocking read processes events. A reconnect invalidates the whole scan.
        if (!mVesc->fwRx()) {
            ui->canList->clear();
            canMotorId = -1;
            break;
        }
        // Like the mobile CAN page, use the first identified motor for profiles on an Express or BMS.
        if (dev >= 0 && ok && params.hwType == HW_TYPE_VESC && canMotorId < 0) {
            canMotorId = dev;
        }
        auto item = new QListWidgetItem();
        // No width of its own, so that the row is as wide as the list and the ID at its right is not cut off
        item->setSizeHint(QSize(1, height));

        auto *device = new CANListItem(params, dev, ok, ui->canList);
        QStringList details;
        details << (dev < 0 ? tr("Local device") : tr("CAN ID %1").arg(dev));
        if (ok) {
            if (!params.hw.isEmpty()) {
                details << (params.fwName.isEmpty() ? params.hw : params.hw + "-" + params.fwName);
            }
            if (params.major >= 0 && params.minor >= 0) {
                details << tr("FW %1.%2").arg(params.major).arg(params.minor, 2, 10, QLatin1Char('0'));
            }
        } else {
            device->setName(tr("No version reply"));
            details << device->name();
        }

        const QString description = details.join(" · ");
        item->setToolTip(description);
        item->setData(Qt::AccessibleTextRole, description);
        ui->canList->insertItem(dev < 0 ? 0 : ui->canList->count(), item);
        ui->canList->setItemWidget(item, device);
    }

    if (ui->canList->count() == 0) {
        ui->canListLabel->setText(tr("CAN DEVICES"));
    } else if (isTimeout) {
        ui->canListLabel->setText(tr("Scan timed out"));
        showStatusInfo(tr("CAN scan timed out"), false);
    } else {
        ui->canListLabel->setText(tr("CAN DEVICES (%1)").arg(canCount));
    }

    ui->canList->setIconSize(QSize(20,20));
    ui->canList->setGridSize(QSize(0.85*width , 1.25*height));
    mPageWelcome->setCanMotorId(canMotorId);

    ui->canList->setEnabled(true);
    ui->actionCanFwd->setEnabled(ui->canList->isEnabled());
    ui->scanCanButton->setEnabled(true);
}

void MainWindow::on_canList_currentRowChanged(int currentRow)
{
    for (int i = 0;i < ui->canList->count();i++) {
        Utility::setStyleProperty(ui->canList->itemWidget(ui->canList->item(i)), "selected", i == currentRow);
    }

    if (!ui->canList->isEnabled()) {
        return;
    }

    ui->canList->setEnabled(false);
    ui->actionCanFwd->setEnabled(ui->canList->isEnabled());

    // The dialog is opened after the list is done with the click
    auto select = [this](bool sendCan, int id) {
        auto apply = [this, sendCan, id]() {
            mVesc->commands()->setSendCan(sendCan, id);
            mPageLogAnalysis->clearVescLogList();
        };
        if (unwrittenConfigs().isEmpty()) {
            apply();
        } else {
            QTimer::singleShot(0, this, [this, apply]() {
                if (confirmLeave(Leave::SwitchDevice) && mVesc->isPortConnected()) {
                    apply();
                }
            });
        }
    };

    if (currentRow >= 0) {
        if (currentRow == 0) {
            if (mVesc->commands()->getSendCan()) {
                select(false, -1);
            }
        } else {
            QWidget *current = ui->canList->itemWidget(ui->canList->currentItem());
            int id;
            bool ok = QMetaObject::invokeMethod(current, "getID", Q_RETURN_ARG(int, id));
            if (id >= 0 && id < 255  && ok) {
                if (!mVesc->commands()->getSendCan() || mVesc->commands()->getCanSendId() != id) {
                    select(true, id);
                }
            }
        }
    }
}

void MainWindow::on_actionRestartLispBM_triggered()
{
    mVesc->commands()->lispSetRunning(1);
}

// Everything that is shown from the documentation
void MainWindow::reloadDocumentation()
{
    findChild<HelpPanel*>()->knowledgeBase()->reloadDocs();
    mPageLisp->loadExamples();
    mPageScripting->loadExamples();

    // Reloading deletes the completer popups, which are top level widgets too, so collect the editors first
    QList<ScriptEditor*> editors;
    for (auto w: QApplication::topLevelWidgets()) {
        editors.append(w->findChildren<ScriptEditor*>());
    }
    for (auto editor: editors) {
        editor->reloadLispDocs();
    }
}

void MainWindow::on_actionUpdateDocumentation_triggered()
{
    // GitHub does not always say how much there is to download
    QProgressDialog dialog(tr("Downloading documentation..."), tr("Cancel"), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setAutoReset(false);
    dialog.show();
    auto progress = [&dialog](qint64 received, qint64 size) {
        if (received > 100000 && !dialog.wasCanceled()) {
            dialog.setMaximum(size > 0 ? int(size / 1000) : 0);
            dialog.setValue(int(received / 1000));
            dialog.setLabelText(tr("Downloading documentation: %1 MB").arg(double(received) / 1e6, 0, 'f', 1));
        }
        return !dialog.wasCanceled();
    };

    ui->actionUpdateDocumentation->setEnabled(false);
    const QString before = DocArchive::version().commit;
    const QString error = DocArchive::download(progress);
    bool online = false;
    if (!dialog.wasCanceled()) {
        dialog.setMaximum(0);
        dialog.setLabelText(tr("Downloading the FAQ of VESC Labs..."));
        online = findChild<HelpPanel*>()->knowledgeBase()->update([&dialog]() { return !dialog.wasCanceled(); });
    }
    const bool isCanceled = dialog.wasCanceled();
    dialog.hide();
    ui->actionUpdateDocumentation->setEnabled(true);

    const auto now = DocArchive::version();
    if (now.commit != before) {
        reloadDocumentation();
    }
    if (isCanceled) {
        return;
    }

    const QString date = QLocale().toString(now.date.toLocalTime().date(), QLocale::ShortFormat);
    QStringList text;
    if (!error.isEmpty() && !now.isValid()) {
        text.append(tr("The documentation could not be downloaded: %1.").arg(error));
    } else if (!error.isEmpty()) {
        text.append(tr("The documentation could not be updated: %1. It is still the one from %2.").arg(error, date));
    } else if (now.commit != before) {
        text.append(tr("The documentation is updated to the one from %1.").arg(date));
    } else {
        text.append(tr("The documentation is up to date. It is from %1.").arg(date));
    }
    text.append(online ? tr("The FAQ of VESC Labs is up to date.") :
                         tr("The FAQ of VESC Labs could not be downloaded from vesclabs.com."));
    mVesc->emitMessageDialog(tr("Update Documentation"), text.join("<br><br>"), error.isEmpty() && online);
}

void MainWindow::on_actionCachedFiles_triggered()
{
    Preferences::showSection(Preferences::CachedFiles);
}

// What uses a file has to do without it
void MainWindow::cachedFileRemoved(const QString &name)
{
    if (name == "vesc_pkg_all.rcc") {
        mPagePackage->reloadArchive();
    } else if (name == "knowledge_base") {
        DocArchive::init();
        findChild<HelpPanel*>()->knowledgeBase()->reload();
    } else if (name == "documentation") {
        DocArchive::init();
        reloadDocumentation();
    }
}
