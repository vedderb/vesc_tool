/*
    Copyright 2019 Benjamin Vedder	benjamin@vedder.se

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


#include "pageloganalysis.h"
#include "ui_pageloganalysis.h"
#include "utility.h"
#include "vesclogfile.h"
#include <QFileDialog>
#include <QMessageBox>
#include <algorithm>
#include <cmath>
#include <QStandardPaths>
#include <QScrollBar>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QPainter>
#include <QPixmap>
#include <QToolButton>
#include <QDoubleSpinBox>
#include <QSignalBlocker>
#include <QShortcut>

static const int dataTableColName = 0;
static const int dataTableColValue = 1;
static const int dataTableColY1 = 2;
static const int dataTableColY2 = 3;
static const int dataTableColScale = 4;

static const int selectedTableColSeries = 0;
static const int selectedTableColValue = 1;
static const int selectedTableColScale = 2;
static const int selectedTableColAxis = 3;
static const int selectedTableColRemove = 4;

// A rounded square in the colour of a trace; a transparent one keeps the names of unplotted series in line
static QIcon swatchIcon(const QColor &color)
{
    QPixmap px(24, 24);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawRoundedRect(QRectF(4, 4, 16, 16), 4, 4);
    return QIcon(px);
}

// Duration, distance and energy of a .vesclog file from its summary, after its size
static QString logSummary(const FILE_LIST_ENTRY &info)
{
    if (!info.hasSummary) {
        return {};
    }
    int s = qRound(info.durationMs / 1000.0);
    QString res = QString::asprintf(" · %d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    if (info.distance >= 0.0) {
        res += QString(" · %1 km").arg(info.distance / 1000.0, 0, 'f', 2);
    }
    if (!qIsNaN(info.wh)) {
        res += QString(" · %1 Wh").arg(info.wh, 0, 'f', 2);
    }
    return info.cleanEnd ? res : res + " · " + QObject::tr("Partial");
}

PageLogAnalysis::PageLogAnalysis(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageLogAnalysis)
{
    ui->setupUi(this);
    mVesc = nullptr;
    mVescLogListed = false;

    resetInds();

    ui->centerButton->setIcon(Utility::getIcon("icons/icons8-target-96.png"));
    ui->playButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->logListRefreshButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->logListOpenButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->logListUpButton->setIcon(Utility::getIcon("icons/Up-96.png"));
    ui->logLocalRefreshButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->logLocalDeleteButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->logLocalOpenButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->openCurrentButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->openCsvButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->savePlotPdfButton->setIcon(Utility::getIcon("icons/Line Chart-96.png"));
    ui->savePlotPngButton->setIcon(Utility::getIcon("icons/Line Chart-96.png"));
    ui->saveMapPdfButton->setIcon(Utility::getIcon("icons/Waypoint Map-96.png"));
    ui->saveMapPngButton->setIcon(Utility::getIcon("icons/Waypoint Map-96.png"));
    ui->vescLogListRefreshButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->vescLogListOpenButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->vescUpButton->setIcon(Utility::getIcon("icons/Up-96.png"));
    ui->vescSaveAsButton->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->vescLogDeleteButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->saveCsvButton->setIcon(Utility::getIcon("icons/Line Chart-96.png"));

    updateTileServers();

    ui->spanSlider->setMinimum(0);
    ui->spanSlider->setMaximum(10000);
    ui->spanSlider->setValue(10000);

    // The map stays closed until a log with positions is opened
    ui->mapSplitter->setSizes({0, 1});

    // The tabs start as narrow as they can be: the map and the plot get the rest
    ui->statSplitter->setStretchFactor(0, 1);
    ui->statSplitter->setStretchFactor(1, 0);
    ui->statSplitter->setSizes({10000, 1});

    ui->dataSplitter->setStretchFactor(0, 0);
    ui->dataSplitter->setStretchFactor(1, 1);
    ui->dataSplitter->setSizes({120, 440});

    Utility::setPlotColors(ui->plot);
    ui->plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    ui->plot->axisRect()->setRangeZoom(Qt::Orientations());
    ui->plot->axisRect()->setRangeDrag(Qt::Orientations());

    ui->statTable->setColumnWidth(0, 140);
    for (auto t: {ui->logTable, ui->vescLogTable, ui->logLocalTable}) {
        t->setColumnWidth(0, 250);
    }

    ui->dataTable->horizontalHeader()->setSectionResizeMode(dataTableColName, QHeaderView::Stretch);
    ui->dataTable->horizontalHeader()->setSectionResizeMode(dataTableColValue, QHeaderView::Fixed);
    ui->dataTable->setColumnWidth(dataTableColValue, 130);
    ui->dataTable->setColumnHidden(dataTableColY1, true);
    ui->dataTable->setColumnHidden(dataTableColY2, true);
    ui->dataTable->setColumnHidden(dataTableColScale, true);
    ui->dataTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ui->dataTable->setIconSize(QSize(12, 12));
    ui->dataTable->setMouseTracking(true);

    ui->selectedDataItems->horizontalHeader()->setSectionResizeMode(selectedTableColSeries, QHeaderView::Stretch);
    ui->selectedDataItems->horizontalHeader()->setSectionResizeMode(selectedTableColValue, QHeaderView::Fixed);
    ui->selectedDataItems->horizontalHeader()->setSectionResizeMode(selectedTableColScale, QHeaderView::Fixed);
    ui->selectedDataItems->horizontalHeader()->setSectionResizeMode(selectedTableColAxis, QHeaderView::Fixed);
    ui->selectedDataItems->horizontalHeader()->setSectionResizeMode(selectedTableColRemove, QHeaderView::Fixed);
    ui->selectedDataItems->setColumnWidth(selectedTableColValue, 100);
    ui->selectedDataItems->setColumnWidth(selectedTableColScale, 64);
    ui->selectedDataItems->setColumnWidth(selectedTableColAxis, 96);
    ui->selectedDataItems->setColumnWidth(selectedTableColRemove, 32);
    ui->selectedDataItems->verticalHeader()->setDefaultSectionSize(34);
    ui->selectedDataItems->setIconSize(QSize(12, 12));
    ui->selectedDataItems->setShowGrid(false);
    ui->selectedDataItems->setFocusPolicy(Qt::NoFocus);
    ui->selectedDataItems->setVisible(false);

    // A left click on a series plots it, or removes it when it is plotted. The second click of a double
    // click reports no click, so a double click toggles the series once. Space or Return toggles the
    // current series.
    connect(ui->dataTable, &QTableWidget::cellClicked, this, [this](int row) {
        toggleSeries(row);
    });

    auto toggleShortcut = new QShortcut(ui->dataTable);
    toggleShortcut->setKeys({QKeySequence(Qt::Key_Space), QKeySequence(Qt::Key_Return)});
    toggleShortcut->setContext(Qt::WidgetShortcut);
    connect(toggleShortcut, &QShortcut::activated, this, [this]() {
        toggleSeries(ui->dataTable->currentRow());
    });

    // Time stamps cannot be plotted, so they do not show the hand
    connect(ui->dataTable, &QTableWidget::cellEntered, this, [this](int row) {
        ui->dataTable->viewport()->setCursor(ui->dataTable->item(row, dataTableColY1) ?
                                                 Qt::PointingHandCursor : Qt::ArrowCursor);
    });

    m3dView = new Vesc3DView(this);
    m3dView->setMinimumWidth(200);
    m3dView->setRollPitchYaw(20, 20, 0);
    m3dView->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::MinimumExpanding);
    mUseYawBox = new QCheckBox("Use Yaw (will drift)");
    mUseYawBox->setChecked(true);
    ui->tab_3->layout()->addWidget(mUseYawBox);
    ui->tab_3->layout()->addWidget(m3dView);

    mPlayTimer = new QTimer(this);
    mPlayPosNow = 0.0;
    mPlayTimer->start(100);

    connect(mPlayTimer, &QTimer::timeout, [this]() {
        if (ui->playButton->isChecked() && !mLogTruncated.isEmpty()) {
            mPlayPosNow += double(mPlayTimer->interval()) / 1000.0;

            if (mInd_t_day >= 0) {
                double time = (mLogTruncated.last()[mInd_t_day] - mLogTruncated.first()[mInd_t_day]);
                if (time < 0.0) { // Handle midnight
                    time += 60.0 * 60.0 * 24.0;
                }

                if (mLogTruncated.size() > 0 &&
                        mPlayPosNow <= time) {
                    updateDataAndPlot(mPlayPosNow);
                } else {
                    ui->playButton->setChecked(false);
                }
            }
        }

        if (mVesc) {
            if (!mVesc->isPortConnected()) {
                mVescLastPath.clear();
                mVescLogListed = false;
                if (ui->vescLogTable->rowCount() > 0) {
                    ui->vescLogTable->setRowCount(0);
                }
            } else if (!mVescLogListed && mVesc->fwRx() && ui->vescLogTable->isVisible() &&
                       mVesc->getLastFwRxParams().hwType == HW_TYPE_CUSTOM_MODULE) {
                // Devices with a file system list their logs once without a click on Refresh
                mVescLogListed = true;
                on_vescLogListRefreshButton_clicked();
            }
        }
    });

    mGnssTimer = new QTimer(this);
    mGnssTimer->start(100);
    mGnssMsTodayLast = 0;

    mLogRtFieldUpdatePending = false;
    mLogRtAppendTime = false;
    mLogRtTimer = new QTimer(this);

    connect(mGnssTimer, &QTimer::timeout, [this]() {
        if (mVesc && ui->pollGnssBox->isChecked()) {
            mVesc->commands()->getGnss(0xFFFF);
        }
    });

    Utility::setPlotLegendRow(ui->plot);
    on_showLegendBox_toggled(false);
    ui->plot->xAxis->setLabel("Seconds (s)");

    mPlotHint = new QCPItemText(ui->plot);
    mPlotHint->position->setType(QCPItemPosition::ptAxisRectRatio);
    mPlotHint->position->setCoords(0.5, 0.5);
    mPlotHint->setColor(Utility::getAppQColor("mutedText"));
    mPlotHint->setText(tr("Open a log on\nthe Source tab"));

    // The range slider runs under the time axis: the ends of its handles sit under the start and end of the axis
    connect(ui->plot, &QCustomPlot::afterLayout, this, [this]() {
        QRect axis = ui->plot->axisRect()->rect();
        int left = ui->plot->mapTo(ui->plotPane, axis.topLeft()).x() - 7;
        int right = ui->plotPane->width() - ui->plot->mapTo(ui->plotPane, axis.topRight()).x() - 7;
        left -= ui->playButton->width() + ui->rangeLayout->spacing();
        ui->rangeLayout->setContentsMargins(qMax(0, left), 0, qMax(0, right), 0);
    });

    mVerticalLine = new QCPCurve(ui->plot->xAxis, ui->plot->yAxis);
    mVerticalLine->removeFromLegend();
    mVerticalLine->setVisible(false);
    mVerticalLine->setPen(QPen(Utility::getAppQColor("normalText")));

    auto updateMouse = [this](QMouseEvent *event) {
        if (event->modifiers() == Qt::ShiftModifier) {
            ui->plot->axisRect()->setRangeZoom(Qt::Vertical);
            ui->plot->axisRect()->setRangeDrag(Qt::Vertical);
        } else {
            ui->plot->axisRect()->setRangeZoom(Qt::Orientations());
            ui->plot->axisRect()->setRangeDrag(Qt::Orientations());
        }

        if (event->buttons() & Qt::LeftButton) {
            double vx = ui->plot->xAxis->pixelToCoord(event->position().x());
            updateDataAndPlot(vx);
        }
    };

    connect(ui->map, &MapWidget::infoPointClicked, [this](LocPoint info) {
        if (mInd_t_day >= 0 && !mLogTruncated.isEmpty()) {
            updateDataAndPlot(info.getInfo().toDouble() - mLogTruncated.first()[mInd_t_day]);
        }
    });

    connect(ui->plot, &QCustomPlot::mousePress, [updateMouse](QMouseEvent *event) {
        updateMouse(event);
    });

    connect(ui->plot, &QCustomPlot::mouseMove, [updateMouse](QMouseEvent *event) {
        updateMouse(event);
    });

    connect(ui->plot, &QCustomPlot::mouseWheel, [this](QWheelEvent *event) {
        if (event->modifiers() == Qt::ShiftModifier) {
            ui->plot->axisRect()->setRangeZoom(Qt::Vertical);
            ui->plot->axisRect()->setRangeDrag(Qt::Vertical);
        } else {
            ui->plot->axisRect()->setRangeZoom(Qt::Orientations());
            ui->plot->axisRect()->setRangeDrag(Qt::Orientations());

            double upper = ui->plot->xAxis->range().upper;
            double progress = ui->plot->xAxis->pixelToCoord(event->position().x()) / upper;
            double diff = event->angleDelta().y();
            double d1 = diff * progress;
            double d2 = diff * (1.0 - progress);

            ui->spanSlider->alt_setValue(ui->spanSlider->alt_value() + int(d1));
            ui->spanSlider->setValue(ui->spanSlider->value() - int(d2));
        }
    });

    connect(ui->spanSlider, &SuperSlider::alt_valueChanged, [this](int value) {
        if (value >= ui->spanSlider->value()) {
            ui->spanSlider->setValue(value);
        }
        truncateDataAndPlot(ui->autoZoomBox->isChecked());
    });

    connect(ui->spanSlider, &SuperSlider::valueChanged, [this](int value) {
        if (value <= ui->spanSlider->alt_value()) {
            ui->spanSlider->alt_setValue(value);
        }
        truncateDataAndPlot(ui->autoZoomBox->isChecked());
    });

    connect(ui->playButton, &QPushButton::toggled, this, [this](bool checked) {
        ui->playButton->setIcon(Utility::getIcon(checked ? "icons/pause.png" : "icons/Circled Play-96.png"));

        if (checked && mInd_t_day >= 0 && !mLogTruncated.isEmpty()) {
            double time = (mLogTruncated.last()[mInd_t_day] - mLogTruncated.first()[mInd_t_day]);
            if (time < 0.0) { // Handle midnight
                time += 60.0 * 60.0 * 24.0;
            }

            if (mPlayPosNow >= time) {
                mPlayPosNow = 0.0;
            }
        }
    });

    connect(ui->filterOutlierBox, &QGroupBox::toggled, [this]() {
        truncateDataAndPlot(ui->autoZoomBox->isChecked());
    });

    connect(ui->pollGnssBox, &QCheckBox::toggled, [this]() {
        if (ui->pollGnssBox->isChecked()) {
            ui->map->setInfoTraceNow(2);
            ui->map->clearInfoTrace();
            showMap(true);
        }
    });

    connect(ui->filterhAccBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            [this](double newVal) {
                (void)newVal;
                if (ui->filterOutlierBox->isChecked()) {
                    truncateDataAndPlot(ui->autoZoomBox->isChecked());
                }
            });

    connect(ui->filterdMaxBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            [this](double newVal) {
                (void)newVal;
                if (ui->filterOutlierBox->isChecked()) {
                    truncateDataAndPlot(ui->autoZoomBox->isChecked());
                }
            });

    connect(ui->tabWidget, &QTabWidget::currentChanged, [this](int index) {
        (void)index;
        logListRefresh();
    });

    on_gridBox_toggled(ui->gridBox->isChecked());
    setFileButtonsEnabled(true);
    logListRefresh();
    on_logLocalRefreshButton_clicked();

    QSettings set;
    mLastSaveCsvPath = set.value("pageloganalysis/lastSaveCsvPath", true).toString();
    mLastSaveAsPath = set.value("pageloganalysis/lastSaveAsPath", true).toString();
}

PageLogAnalysis::~PageLogAnalysis()
{
    QSettings set;
    set.setValue("pageloganalysis/lastSaveCsvPath", mLastSaveCsvPath);
    set.setValue("pageloganalysis/lastSaveAsPath", mLastSaveAsPath);
    set.sync();

    delete ui;
}

VescInterface *PageLogAnalysis::vesc() const
{
    return mVesc;
}

void PageLogAnalysis::setVesc(VescInterface *vesc)
{
    if (vesc == mVesc) {
        return;
    }

    mVesc = vesc;

    if (mVesc) {
        connect(mVesc, &VescInterface::logAnalysisRequested, this, &PageLogAnalysis::openLog);
        auto updatePlots = [this]() {
            if (mLogRtFieldUpdatePending) {
                return;
            }

            storeSelection();

            resetInds();

            ui->dataTable->setRowCount(0);

            mVescLogData.clear();
            mLogHeader = mLogRtHeader;
            mLog = mLogRt;

            updateInds();
            generateMissingEntries();

            updateSelectedDataItems();

            if (mLog.size() == 0) {
                mLogTruncated.clear();
                return;
            }

            foreach (auto e, mLogHeader) {
                addDataItem(e.name, !e.isTimeStamp, e.scaleStep, e.scaleMax);
            }

            restoreSelection();

            truncateDataAndPlot(ui->autoZoomBox->isChecked());
            showMap(ui->map->getInfoPointsInTrace(0) > 0 || ui->pollGnssBox->isChecked());

            if (mInd_t_day >= 0 && !mLog.isEmpty()) {
                updateDataAndPlot(mLog.last().at(mInd_t_day));
            }
        };

        connect(mVesc->commands(), &Commands::logStart, [this, updatePlots]
                (int fieldNum, double rateHz, bool appendTime, bool appendGnss, bool appendGnssTime) {
            (void)appendGnss; (void)appendGnssTime;

            mLogRtAppendTime = appendTime;

            if (mLogRtAppendTime) {
                fieldNum++;
            }

            if (fieldNum <= 0) {
                return;
            }

            mLogRtHeader.resize(fieldNum);

            if (mLogRtAppendTime) {
                LOG_HEADER h;
                h.key = "t_day";
                h.name = "Time";
                h.unit = "s";
                h.isTimeStamp = true;

                for (int i = (mLogRtHeader.size() - 1);i > 0;i--) {
                    mLogRtHeader[i] = mLogRtHeader[i - 1];
                }

                mLogRtHeader[0] = h;
            }

            mLogRtFieldUpdatePending = false;
            mLogRtSamplesNow.resize(fieldNum);
            mLogRtTimer->start(1000.0 / rateHz);
            mLogRt.clear();
            updatePlots();
        });

        connect(mVesc->commands(), &Commands::logStop, [this, updatePlots] () {
            mLogRtTimer->stop();
            updatePlots();

            if (mLogRt.size() >= 5) {
                auto localLogPath = QSettings().value("path_local_log").toString();
                QDir logDir(localLogPath);

                if (logDir.exists()) {
                    auto dateStr = QDateTime::currentDateTime().toString("yyyy-MM-dd_hh-mm-ss");
                    auto path = logDir.canonicalPath() + "/log_" + dateStr + ".csv";
                    saveCsv(path);
                    on_logLocalRefreshButton_clicked();
                }
            }
        });

        connect(mVesc->commands(), &Commands::logConfigField, [this](int fieldInd, LOG_HEADER h) {
            mLogRtFieldUpdatePending = true;

            if (mLogRtHeader.size() <= fieldInd) {
                mLogRtHeader.resize(fieldInd + 1);
            }

            mLogRtHeader[fieldInd] = h;
        });

        connect(mVesc->commands(), &Commands::logSamples, [this](int fieldStart, QVector<double> samples) {
            if (mLogRtAppendTime) {
                fieldStart++;
            }

            for (int i = 0;i < samples.size();i++) {
                int ind = i + fieldStart;
                if (mLogRtSamplesNow.size() > ind) {
                    mLogRtSamplesNow[ind] = samples.at(i);
                }
            }
        });

        connect(mLogRtTimer, &QTimer::timeout, [this, updatePlots]() {
            if (mLogRtAppendTime) {
                mLogRtSamplesNow[0] = (double(QTime::currentTime().msecsSinceStartOfDay()) / 1000.0);
            }

            mLogRt.append(mLogRtSamplesNow);

            if (ui->updateRtBox->isChecked()) {
                mVescLogData.clear();
                mLogHeader = mLogRtHeader;
                mLog = mLogRt;

                if (mLogHeader.size() != ui->dataTable->rowCount()) {
                    updatePlots();
                } else {
                    if (!mLog.isEmpty()) {
                        truncateDataAndPlot(ui->autoZoomBox->isChecked());
                    }
                }
            }
        });

        connect(mVesc->commands(), &Commands::fileProgress, [this]
                (int32_t prog, int32_t tot, double percentage, double bytesPerSec) {
            QTime t(0, 0, 0, 0);;
            t = t.addSecs((tot - prog) / bytesPerSec);
            ui->vescDisplay->setValue(percentage);
            ui->vescDisplay->setText(tr("%1 KB/s, %2").
                                     arg(bytesPerSec / 1024, 0, 'f', 2).
                                     arg(t.toString("hh:mm:ss")));
        });

        connect(mVesc->commands(), &Commands::gnssRx, [this](GNSS_DATA val) {
            if (val.ms_today != mGnssMsTodayLast) {
                mGnssMsTodayLast = val.ms_today;

                double llh[3];
                double i_llh[3];
                double xyz[3];

                ui->map->getEnuRef(i_llh);
                llh[0] = val.lat;
                llh[1] = val.lon;
                llh[2] = val.height;

                if (ui->filterOutlierBox->isChecked()) {
                    if ((val.hdop * 5.0) > ui->filterhAccBox->value()) {
                        return;
                    }

                    if (ui->map->isEnuRefSet() &&
                            val.distanceTo(i_llh[0], i_llh[1], i_llh[2]) > (ui->filterdMaxBox->value() * 1000.0)) {
                        return;
                    }
                }

                Utility::llhToEnu(i_llh, llh, xyz);

                LocPoint p;
                p.setXY(xyz[0], xyz[1]);
                p.setRadius(10);
                ui->map->setInfoTraceNow(2);

                LocPoint p2;
                p2.setXY(0, 0);
                p2.setInfo(tr("Hdop %1").arg(val.hdop));

                if (!ui->map->isEnuRefSet() || p2.getDistanceTo(p) > 10000) {
                    ui->map->setEnuRef(llh[0], llh[1], llh[2]);
                    p.setXY(0, 0);
                    ui->map->clearAllInfoTraces();
                }

                ui->map->addInfoPoint(p);

                if (ui->followBox->isChecked()) {
                    ui->map->moveView(xyz[0], xyz[1]);
                }
            }
        });
    }
}

void PageLogAnalysis::loadVescLog(QVector<LOG_DATA> log)
{
    if (log.isEmpty()) {
        mVesc->emitMessageDialog("Load Log", "No data", false);
        return;
    }
    ui->currentLog->setText("Realtime");
    storeSelection();

    resetInds();

    mLog.clear();
    mLogTruncated.clear();
    mLogHeader.clear();

    mLogHeader.append(LOG_HEADER("kmh_vesc", "Speed VESC", "km/h"));
    mLogHeader.append(LOG_HEADER("kmh_gnss", "Speed GNSS", "km/h"));
    mLogHeader.append(LOG_HEADER("t_day", "Time", "s", 3, false, true));
    mLogHeader.append(LOG_HEADER("t_day_pos", "Time GNSS", "s", 3, false, true));
    mLogHeader.append(LOG_HEADER("t_trip", "Time of trip", "s", 3, true, true));
    mLogHeader.append(LOG_HEADER("trip_vesc", "Trip VESC", "m", 3, true));
    mLogHeader.append(LOG_HEADER("trip_vesc_abs", "Trip VESC ABS", "m", 3, true));
    mLogHeader.append(LOG_HEADER("trip_gnss", "Trip GNSS", "m", 3, true));
    mLogHeader.append(LOG_HEADER("setup_curr_motor", "Current Motors", "A"));
    mLogHeader.append(LOG_HEADER("setup_curr_battery", "Current Battery", "A"));
    mLogHeader.append(LOG_HEADER("setup_power", "Power", "W", 0));
    mLogHeader.append(LOG_HEADER("erpm", "ERPM", "", 0));
    mLogHeader.append(LOG_HEADER("duty", "Duty", "%", 1));
    mLogHeader.append(LOG_HEADER("fault", "Fault Code", "", 0));
    mLogHeader.append(LOG_HEADER("v_in", "Input Voltage", "V"));
    mLogHeader.append(LOG_HEADER("soc", "Battery Level", "%", 1));
    mLogHeader.append(LOG_HEADER("t_mosfet", "Temp MOSFET", "°C", 1));
    mLogHeader.append(LOG_HEADER("t_motor", "Temp Motor", "°C", 1));
    mLogHeader.append(LOG_HEADER("cnt_ah", "Ah Used", "Ah", 3));
    mLogHeader.append(LOG_HEADER("cnt_ah_chg", "Ah Charged", "Ah", 3));
    mLogHeader.append(LOG_HEADER("cnt_wh", "Wh Used", "Wh", 3));
    mLogHeader.append(LOG_HEADER("cnt_wh_chg", "Wh Charged", "Wh", 3));
    mLogHeader.append(LOG_HEADER("id", "id", "A"));
    mLogHeader.append(LOG_HEADER("iq", "iq", "A"));
    mLogHeader.append(LOG_HEADER("vd", "vd", "V"));
    mLogHeader.append(LOG_HEADER("vq", "vq", "V"));
    mLogHeader.append(LOG_HEADER("t_mosfet_1", "Temp MOSFET 1", "°C", 1));
    mLogHeader.append(LOG_HEADER("t_mosfet_2", "Temp MOSFET 2", "°C", 1));
    mLogHeader.append(LOG_HEADER("t_mosfet_3", "Temp MOSFET 3", "°C", 1));
    mLogHeader.append(LOG_HEADER("position", "Motor Pos", "°", 1));
    mLogHeader.append(LOG_HEADER("roll", "Roll", "rad", 3));
    mLogHeader.append(LOG_HEADER("pitch", "Pitch", "rad", 3));
    mLogHeader.append(LOG_HEADER("yaw", "Yaw", "rad", 3));
    mLogHeader.append(LOG_HEADER("acc_x", "Accel X", "G"));
    mLogHeader.append(LOG_HEADER("acc_y", "Accel Y", "G"));
    mLogHeader.append(LOG_HEADER("acc_z", "Accel Z", "G"));
    mLogHeader.append(LOG_HEADER("gyro_x", "Gyro X", "°/s", 1));
    mLogHeader.append(LOG_HEADER("gyro_y", "Gyro Y", "°/s", 1));
    mLogHeader.append(LOG_HEADER("gyro_z", "Gyro Z", "°/s", 1));
    mLogHeader.append(LOG_HEADER("v1_curr_motor", "V1 Current", "A"));
    mLogHeader.append(LOG_HEADER("v1_curr_battery", "V1 Current Battery", "A"));
    mLogHeader.append(LOG_HEADER("v1_cnt_ah", "V1 Ah Used", "Ah", 3));
    mLogHeader.append(LOG_HEADER("v1_cnt_ah_chg", "V1 Ah Charged", "Ah", 3));
    mLogHeader.append(LOG_HEADER("v1_cnt_wh", "V1 Wh Used", "Wh", 3));
    mLogHeader.append(LOG_HEADER("v1_cnt_wh_chg", "V1 Wh Charged", "Wh", 3));
    mLogHeader.append(LOG_HEADER("gnss_lat", "Latitude", "°", 6));
    mLogHeader.append(LOG_HEADER("gnss_lon", "Longitude", "°", 6));
    mLogHeader.append(LOG_HEADER("gnss_alt", "Altitude", "m"));
    mLogHeader.append(LOG_HEADER("gnss_v_vel", "V. Speed GNSS", "km/h"));
    mLogHeader.append(LOG_HEADER("gnss_h_acc", "H. Accuracy GNSS", "m"));
    mLogHeader.append(LOG_HEADER("gnss_v_acc", "V. Accuracy GNSS", "m"));
    mLogHeader.append(LOG_HEADER("num_vesc", "VESC num", "", 0));

    LOG_DATA bestPoint = log.first();
    foreach (auto &d, log) {
        if (d.posTime >= 0 && d.hAcc > 0.0) {
            if (d.hAcc < bestPoint.hAcc || bestPoint.hAcc <= 0.0) {
                bestPoint = d;
            }
        }
    }

    if (bestPoint.posTime >= 0) {
        double i_llh[3];
        i_llh[0] = bestPoint.lat;
        i_llh[1] = bestPoint.lon;
        i_llh[2] = bestPoint.alt;
        ui->map->setEnuRef(i_llh[0], i_llh[1], i_llh[2]);
    }

    LOG_DATA prevSampleGnss;
    bool prevSampleGnssSet = false;
    double metersGnss = 0.0;

    // Values may arrive one poll before setup or IMU data. Anchor relative
    // plots to the first real measurement, leaving the raw export untouched.
    const auto firstSetup = std::find_if(log.cbegin(), log.cend(), [](const LOG_DATA &d) {
        return d.setupValTime >= 0;
    });
    const auto firstImu = std::find_if(log.cbegin(), log.cend(), [](const LOG_DATA &d) {
        return d.imuValTime >= 0;
    });
    auto setup = firstSetup != log.cend() ? &firstSetup->setupValues : &log.constFirst().setupValues;
    auto imu = firstImu != log.cend() ? &firstImu->imuValues : &log.constFirst().imuValues;
    foreach (auto &d, log) {
        if (d.setupValTime >= 0) {
            setup = &d.setupValues;
        }
        if (d.imuValTime >= 0) {
            imu = &d.imuValues;
        }
        if (d.posTime >= 0 &&
            (!ui->filterOutlierBox->isChecked() ||
                               (
                                   d.hAcc < ui->filterhAccBox->value()) &&
                                   d.distanceTo(bestPoint) < (ui->filterdMaxBox->value() * 1000.0)
                               )) {
            if (prevSampleGnssSet) {
                double i_llh[3];
                double llh[3];
                double xyz[3];
                ui->map->getEnuRef(i_llh);

                llh[0] = d.lat;
                llh[1] = d.lon;
                llh[2] = d.alt;
                Utility::llhToEnu(i_llh, llh, xyz);

                LocPoint p, p2;
                p.setXY(xyz[0], xyz[1]);
                p.setRadius(10);

                llh[0] = prevSampleGnss.lat;
                llh[1] = prevSampleGnss.lon;
                llh[2] = prevSampleGnss.alt;
                Utility::llhToEnu(i_llh, llh, xyz);

                p2.setXY(xyz[0], xyz[1]);
                p2.setRadius(10);

                metersGnss += p.getDistanceTo(p2);
            }

            prevSampleGnssSet = true;
            prevSampleGnss = d;
        }

        QVector<double> e;
        e.append(setup->speed * 3.6);
        e.append(d.gVel * 3.6);
        e.append(double(d.valTime) / 1000.0);
        e.append(double(d.posTime) / 1000.0);
        e.append(double(d.valTime) / 1000.0);
        e.append(setup->tachometer);
        e.append(setup->tachometer_abs);
        e.append(metersGnss);
        e.append(setup->current_motor);
        e.append(setup->current_in);
        e.append(setup->current_in * d.values.v_in);
        e.append(d.values.rpm);
        e.append(d.values.duty_now * 100);
        e.append(d.values.fault_code);
        e.append(d.values.v_in);
        e.append(setup->battery_level * 100.0);
        e.append(d.values.temp_mos);
        e.append(d.values.temp_motor);
        e.append(setup->amp_hours);
        e.append(setup->amp_hours_charged);
        e.append(setup->watt_hours);
        e.append(setup->watt_hours_charged);
        e.append(d.values.id);
        e.append(d.values.iq);
        e.append(d.values.vd);
        e.append(d.values.vq);
        e.append(d.values.temp_mos_1);
        e.append(d.values.temp_mos_2);
        e.append(d.values.temp_mos_3);
        e.append(d.values.position);
        e.append(imu->roll);
        e.append(imu->pitch);
        e.append(imu->yaw);
        e.append(imu->accX);
        e.append(imu->accY);
        e.append(imu->accZ);
        e.append(imu->gyroX);
        e.append(imu->gyroY);
        e.append(imu->gyroZ);
        e.append(d.values.current_motor);
        e.append(d.values.current_in);
        e.append(d.values.amp_hours);
        e.append(d.values.amp_hours_charged);
        e.append(d.values.watt_hours);
        e.append(d.values.watt_hours_charged);
        e.append(d.lat);
        e.append(d.lon);
        e.append(d.alt);
        e.append(d.vVel * 3.6);
        e.append(d.hAcc);
        e.append(d.vAcc);
        e.append(d.setupValues.num_vescs);

        mLog.append(e);
    }

    updateInds();

    ui->dataTable->setRowCount(0);
    updateSelectedDataItems();

    if (mLog.size() == 0) {
        return;
    }

    foreach (auto e, mLogHeader) {
        addDataItem(e.name, !e.isTimeStamp, e.scaleStep, e.scaleMax);
    }

    restoreSelection();
    showOpenedLog();
}

void PageLogAnalysis::clearVescLogList()
{
    mVescLastPath.clear();
    ui->vescLogTable->setRowCount(0);

    // List again on its own once the firmware of the new controller is read
    mVescLogListed = true;
    connect(mVesc, &VescInterface::fwRxChanged, this, [this]() {
        mVescLogListed = false;
    }, Qt::SingleShotConnection);
}

void PageLogAnalysis::on_openCsvButton_clicked()
{
    if (mVesc) {
        QString dirPath = QSettings().value("pageloganalysis/lastdir", "").toString();

        bool dirReset = false;
        if (dirPath.length() > 0 && !QDir(dirPath).exists()) {
            dirPath = "";
            dirReset = true;
        }

        QString fileName = QFileDialog::getOpenFileName(this,
                                                        tr("Load Log File"), dirPath,
                                                        tr("Log files (*.csv *.vesclog)"));

        if (!fileName.isEmpty()) {
            QSettings().setValue("pageloganalysis/lastdir",
                                 QFileInfo(fileName).absolutePath());

            if (dirReset) {
                logListRefresh();
            }

            QFile inFile(fileName);
            if (inFile.open(QIODevice::ReadOnly)) {
                openLog("Local: " + fileName, inFile.readAll());
            }
        }
    }
}

void PageLogAnalysis::on_openCurrentButton_clicked()
{
    if (mVesc) {
        mVescLogData.clear();
        loadVescLog(mVesc->getRtLogData());
    }
}

void PageLogAnalysis::on_gridBox_toggled(bool checked)
{
    ui->map->setDrawGrid(checked);
}

void PageLogAnalysis::on_tilesHiResButton_toggled(bool checked)
{
    (void)checked;
    updateTileServers();
    ui->map->update();
}

void PageLogAnalysis::on_tilesOsmButton_toggled(bool checked)
{
    (void)checked;
    updateTileServers();
    ui->map->update();
}

void PageLogAnalysis::truncateDataAndPlot(bool zoomGraph)
{
    double start = double(ui->spanSlider->alt_value()) / 10000.0;
    double end = double(ui->spanSlider->value()) / 10000.0;

    ui->map->setInfoTraceNow(1);
    ui->map->clearInfoTrace();
    ui->map->setInfoTraceNow(0);
    ui->map->clearInfoTrace();

    int ind = 0;
    double i_llh[3];
    int posTimeLast = -1;

    ui->map->getEnuRef(i_llh);
    mLogTruncated.clear();

    for (const auto &d: mLog) {
        ind++;
        double prop = double(ind) / double(mLog.size());
        if (prop < start || prop > end) {
            continue;
        }

        mLogTruncated.append(d);
        bool skip = false;

        if (mInd_t_day_pos >= 0 && mInd_gnss_h_acc >= 0) {
            int postime = int(d[mInd_t_day_pos] * 1000.0);
            double h_acc = d[mInd_gnss_h_acc];

            skip = true;
            if (h_acc > 0.0 &&
                    (!ui->filterOutlierBox->isChecked() ||
                     h_acc < ui->filterhAccBox->value()) &&
                    posTimeLast != postime) {
                skip = false;
                posTimeLast = postime;
            }
        }

        if (mInd_gnss_lat < 0 || mInd_gnss_lon < 0) {
            skip = true;
        }

        if (!skip) {
            double llh[3];
            double xyz[3];

            llh[0] = d[mInd_gnss_lat];
            llh[1] = d[mInd_gnss_lon];
            if (mInd_gnss_alt >= 0) {
                llh[2] = d[mInd_gnss_alt];
            } else {
                llh[2] = 0.0;
            }

            if (!ui->filterOutlierBox->isChecked() ||
                Utility::distLlhToLlh(llh[0], llh[1], 0.0, i_llh[0], i_llh[1], 0.0) < (ui->filterdMaxBox->value() * 1000.0)) {
                Utility::llhToEnu(i_llh, llh, xyz);

                LocPoint p;
                p.setXY(xyz[0], xyz[1]);
                p.setRadius(5);

                if (mInd_t_day >= 0) {
                    p.setInfo(QString("%1").arg(d[mInd_t_day]));
                }

                ui->map->addInfoPoint(p, false);
            }
        }
    }

    if (zoomGraph) {
        ui->map->zoomInOnInfoTrace(0, 0.1);
    }

    ui->map->update();
    updateGraphs();
    updateStats();
}

void PageLogAnalysis::updateGraphs()
{
    // The plotted series in list order. Each keeps the colour it got when it was plotted.
    QList<int> rows;
    for (int row = 0;row < ui->dataTable->rowCount();row++) {
        if (isPlotted(row)) {
            rows.append(row);
        }
    }

    const QList<QColor> colors = {
        Utility::getAppQColor("plot_graph1"), QColor(Qt::magenta), Utility::getAppQColor("plot_graph2"),
        Utility::getAppQColor("plot_graph3"), QColor(Qt::cyan), Utility::getAppQColor("plot_graph4")
    };

    foreach (int row, mGraphRowColors.keys()) {
        if (!rows.contains(row)) {
            mGraphRowColors.remove(row);
        }
    }

    foreach (int row, rows) {
        if (!mGraphRowColors.contains(row)) {
            QColor color = colors.at(mGraphRowColors.size() % colors.size());
            foreach (auto c, colors) {
                if (!mGraphRowColors.values().contains(c)) {
                    color = c;
                    break;
                }
            }
            mGraphRowColors[row] = color;
        }
    }

    QVector<double> scales;
    foreach (int row, rows) {
        auto sb = qobject_cast<QDoubleSpinBox*>(ui->dataTable->cellWidget(row, dataTableColScale));
        scales.append(sb ? sb->value() : 1.0);
    }

    QVector<double> xAxis;
    QVector<QVector<double> > yAxes(rows.size());

    double startTime = -1.0;
    double time = 0;
    foreach (const auto &d, mLogTruncated) {
        if (mInd_t_day >= 0) {
            if (startTime < 0) {
                startTime = d[mInd_t_day];
            }

            time = d[mInd_t_day] - startTime;
            if (time < 0) { // Handle midnight
                time += 60 * 60 * 24;
            }
        } else {
            time++;;
        }

        xAxis.append(time);

        for (int i = 0;i < rows.size();i++) {
            yAxes[i].append(d[rows.at(i)] * scales.at(i));
        }
    }

    ui->plot->clearGraphs();
    ui->plot->yAxis2->setVisible(false);

    for (int i = 0;i < rows.size();i++) {
        int row = rows.at(i);
        const auto &header = mLogHeader[row];

        if (ui->dataTable->item(row, dataTableColY2)->checkState() == Qt::Checked) {
            ui->plot->addGraph(ui->plot->xAxis, ui->plot->yAxis2);
            ui->plot->yAxis2->setVisible(true);
        } else {
            ui->plot->addGraph();
        }

        // The legend names the unit, the scale when it is not 1 and the right axis
        QString unit = header.unit;
        if (scales.at(i) != 1.0) {
            unit += QString(" * %1").arg(scales.at(i));
        }
        if (ui->plot->graph(i)->valueAxis() == ui->plot->yAxis2) {
            unit += unit.isEmpty() ? tr("right") : tr(", right");
        }

        ui->plot->graph(i)->setPen(QPen(mGraphRowColors.value(row)));
        ui->plot->graph(i)->setName(unit.isEmpty() ? header.name : QString("%1 (%2)").arg(header.name, unit));
        ui->plot->graph(i)->setData(xAxis, yAxes.at(i));
    }

    // A plotted series has a swatch in the colour of its trace and a row tinted with it
    {
        QSignalBlocker block(ui->dataTable);
        for (int row = 0;row < ui->dataTable->rowCount();row++) {
            QColor color = mGraphRowColors.value(row, Qt::transparent);
            // Saturated colours get a lighter tint, so that all tints read about as strong
            QColor tint = color;
            tint.setAlphaF(0.16 - 0.06 * color.hslSaturationF());
            QBrush background = mGraphRowColors.contains(row) ? QBrush(tint) : QBrush();
            ui->dataTable->item(row, dataTableColName)->setIcon(swatchIcon(color));
            ui->dataTable->item(row, dataTableColName)->setBackground(background);
            ui->dataTable->item(row, dataTableColValue)->setBackground(background);
        }
    }

    // The cursor line is left out of the rescale and drawn again over the new range
    bool cursorShown = mVerticalLine->visible();
    mVerticalLine->setVisible(false);

    if (rows.size() > 0) {
        ui->plot->rescaleAxes(true);
    } else if (xAxis.size() >= 2) {
        ui->plot->xAxis->setRangeLower(xAxis.first());
        ui->plot->xAxis->setRangeUpper(xAxis.last());
    }

    mPlotHint->setVisible(rows.isEmpty());
    mPlotHint->setText(tr("Click a series on\nthe Data tab to plot it"));
    ui->playButton->setEnabled(!mLogTruncated.isEmpty());
    ui->showLegendBox->setEnabled(!mLogTruncated.isEmpty());

    ui->plot->replotWhenVisible();
    updateSelectedDataItemValues();

    if (cursorShown) {
        updateDataAndPlot(mPlayPosNow);
    }
}

void PageLogAnalysis::updateSelectedDataItems()
{
    ui->selectedDataItems->setUpdatesEnabled(false);
    ui->selectedDataItems->setRowCount(0);

    for (int sourceRow = 0;sourceRow < ui->dataTable->rowCount();sourceRow++) {
        if (!isPlotted(sourceRow)) {
            continue;
        }

        int row = ui->selectedDataItems->rowCount();
        ui->selectedDataItems->insertRow(row);

        auto seriesItem = new QTableWidgetItem();
        seriesItem->setFlags(Qt::ItemIsEnabled);
        seriesItem->setData(Qt::UserRole, sourceRow);
        ui->selectedDataItems->setItem(row, selectedTableColSeries, seriesItem);

        auto valueCellItem = new QTableWidgetItem();
        valueCellItem->setFlags(Qt::ItemIsEnabled);
        valueCellItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        valueCellItem->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        ui->selectedDataItems->setItem(row, selectedTableColValue, valueCellItem);

        auto scaleBox = new QDoubleSpinBox();
        scaleBox->setObjectName("selectedScaleControl");
        scaleBox->setToolTip(tr("Scale"));
        connect(scaleBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, sourceRow](double value) {
            if (QDoubleSpinBox *source = qobject_cast<QDoubleSpinBox*>(ui->dataTable->cellWidget(sourceRow, dataTableColScale))) {
                source->setValue(value);
            }
        });
        ui->selectedDataItems->setCellWidget(row, selectedTableColScale, scaleBox);

        // Left or right Y axis, one of them always checked
        auto axisWidget = new QWidget();
        auto axisLayout = new QHBoxLayout(axisWidget);
        axisLayout->setContentsMargins(0, 0, 0, 0);
        auto axisFrame = new QFrame();
        axisFrame->setProperty("seg", true);
        auto segLayout = new QHBoxLayout(axisFrame);
        segLayout->setContentsMargins(2, 2, 2, 2);
        segLayout->setSpacing(2);
        axisLayout->addWidget(axisFrame, 0, Qt::AlignCenter);

        auto axisLeft = new QToolButton();
        axisLeft->setObjectName("axisLeftButton");
        axisLeft->setText(tr("Left"));
        axisLeft->setToolTip(tr("Plot on left Y axis"));
        axisLeft->setCheckable(true);
        axisLeft->setAutoExclusive(true);
        segLayout->addWidget(axisLeft);

        auto axisRight = new QToolButton();
        axisRight->setObjectName("axisRightButton");
        axisRight->setText(tr("Right"));
        axisRight->setToolTip(tr("Plot on right Y axis"));
        axisRight->setCheckable(true);
        axisRight->setAutoExclusive(true);
        segLayout->addWidget(axisRight);

        connect(axisRight, &QToolButton::toggled, this, [this, sourceRow](bool right) {
            {
                QSignalBlocker block(ui->dataTable);
                ui->dataTable->item(sourceRow, dataTableColY1)->setCheckState(right ? Qt::Unchecked : Qt::Checked);
                ui->dataTable->item(sourceRow, dataTableColY2)->setCheckState(right ? Qt::Checked : Qt::Unchecked);
            }
            updateGraphs();
        });

        ui->selectedDataItems->setCellWidget(row, selectedTableColAxis, axisWidget);

        auto removeButton = new QToolButton();
        removeButton->setObjectName("removeSeriesButton");
        removeButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
        removeButton->setToolTip(tr("Remove this data series"));

        connect(removeButton, &QToolButton::clicked, this, [this, sourceRow]() {
            toggleSeries(sourceRow);
        });

        ui->selectedDataItems->setCellWidget(row, selectedTableColRemove, removeButton);
    }

    bool empty = ui->selectedDataItems->rowCount() == 0;
    ui->selectedDataItems->setVisible(!empty);
    ui->plotHint->setVisible(empty);

    updateSelectedDataItemValues();
    ui->selectedDataItems->setUpdatesEnabled(true);
}

void PageLogAnalysis::updateSelectedDataItemValues()
{
    for (int row = 0; row < ui->selectedDataItems->rowCount(); ++row) {
        auto seriesItem = ui->selectedDataItems->item(row, selectedTableColSeries);
        int sourceRow = seriesItem->data(Qt::UserRole).toInt();

        seriesItem->setText(ui->dataTable->item(sourceRow, dataTableColName)->text());
        seriesItem->setIcon(swatchIcon(mGraphRowColors.value(sourceRow, Qt::transparent)));
        ui->selectedDataItems->item(row, selectedTableColValue)->setText(
                    ui->dataTable->item(sourceRow, dataTableColValue)->text());

        if (QWidget *axisWidget = ui->selectedDataItems->cellWidget(row, selectedTableColAxis)) {
            QSignalBlocker blockLeft(axisWidget->findChild<QToolButton*>("axisLeftButton"));
            QSignalBlocker blockRight(axisWidget->findChild<QToolButton*>("axisRightButton"));
            bool right = ui->dataTable->item(sourceRow, dataTableColY2)->checkState() == Qt::Checked;
            axisWidget->findChild<QToolButton*>(right ? "axisRightButton" : "axisLeftButton")->setChecked(true);
        }

        auto scaleBox = qobject_cast<QDoubleSpinBox*>(ui->selectedDataItems->cellWidget(row, selectedTableColScale));
        auto source = qobject_cast<QDoubleSpinBox*>(ui->dataTable->cellWidget(sourceRow, dataTableColScale));
        if (scaleBox && source) {
            QSignalBlocker blockScale(scaleBox);
            scaleBox->setDecimals(source->decimals());
            scaleBox->setMinimum(source->minimum());
            scaleBox->setMaximum(source->maximum());
            scaleBox->setSingleStep(source->singleStep());
            scaleBox->setValue(source->value());
        }
    }
}

void PageLogAnalysis::toggleSeries(int row)
{
    QTableWidgetItem *y1 = ui->dataTable->item(row, dataTableColY1);
    QTableWidgetItem *y2 = ui->dataTable->item(row, dataTableColY2);

    // Time stamps are not plotted
    if (!y1 || !y2) {
        return;
    }

    bool plot = !isPlotted(row);

    {
        QSignalBlocker block(ui->dataTable);
        y1->setCheckState(plot ? Qt::Checked : Qt::Unchecked);
        y2->setCheckState(Qt::Unchecked);
    }

    updateGraphs();
    updateSelectedDataItems();
}

bool PageLogAnalysis::isPlotted(int row)
{
    QTableWidgetItem *y1 = ui->dataTable->item(row, dataTableColY1);
    QTableWidgetItem *y2 = ui->dataTable->item(row, dataTableColY2);
    return (y1 && y1->checkState() == Qt::Checked) || (y2 && y2->checkState() == Qt::Checked);
}

// Shows a newly opened log over its whole range, with the Data tab in front when nothing is plotted yet
void PageLogAnalysis::showOpenedLog()
{
    {
        QSignalBlocker block(ui->spanSlider);
        ui->spanSlider->alt_setValue(0);
        ui->spanSlider->setValue(10000);
    }

    mVerticalLine->setVisible(false);
    mPlayPosNow = 0.0;
    truncateDataAndPlot();
    showMap(ui->map->getInfoPointsInTrace(0) > 0);

    if (ui->selectedDataItems->rowCount() == 0) {
        ui->tabWidget->setCurrentWidget(ui->tab);
    }
}

// The map gives its room to the plot when the log has no positions
void PageLogAnalysis::showMap(bool show)
{
    auto sizes = ui->mapSplitter->sizes();
    if (show != (sizes.first() > 0)) {
        int total = qMax(20, sizes.first() + sizes.last());
        ui->mapSplitter->setSizes(show ? QList<int>({total * 9 / 20, total - total * 9 / 20}) : QList<int>({0, total}));

        if (show) {
            ui->map->zoomInOnInfoTrace(-1, 0.1);
        }
    }
}

void PageLogAnalysis::updateStats()
{
    if (mLogTruncated.size() < 2) {
            ui->statTable->setRowCount(0);
            return;
    }

    auto startSample = mLogTruncated.first();
    auto endSample = mLogTruncated.last();

    int samples = mLogTruncated.size();
    int timeTotMs = 0;

    if (samples < 2) {
        return;
    }

    if (mInd_t_day >= 0) {
        timeTotMs = (endSample[mInd_t_day] - startSample[mInd_t_day]) * 1000.0;
        if (timeTotMs < 0) { // Handle midnight
            timeTotMs += 60 * 60 * 24 * 1000;
        }
    }

    double meters = 0.0;
    double metersAbs = 0.0;
    double metersGnss = 0.0;
    double wh = 0.0;
    double whCharge = 0.0;
    double ah = 0.0;
    double ahCharge = 0.0;

    if (mInd_trip_vesc >= 0) {
        meters = endSample[mInd_trip_vesc] - startSample[mInd_trip_vesc];
    }

    if (mInd_trip_vesc_abs >= 0) {
        metersAbs = endSample[mInd_trip_vesc_abs] - startSample[mInd_trip_vesc_abs];
    }

    if (mInd_trip_gnss >= 0) {
        metersGnss = endSample[mInd_trip_gnss] - startSample[mInd_trip_gnss];
    }

    if (mInd_cnt_wh >= 0) {
        wh = endSample[mInd_cnt_wh] - startSample[mInd_cnt_wh];
    }

    if (mInd_cnt_wh_chg >= 0) {
        whCharge = endSample[mInd_cnt_wh_chg] - startSample[mInd_cnt_wh_chg];
    }

    if (mInd_cnt_ah >= 0) {
        ah = endSample[mInd_cnt_ah] - startSample[mInd_cnt_ah];
    }

    if (mInd_cnt_ah_chg >= 0) {
        ahCharge = endSample[mInd_cnt_ah_chg] - startSample[mInd_cnt_ah_chg];
    }

    ui->statTable->setRowCount(0);
    auto addStatItem = [this](QString name) {
        ui->statTable->setRowCount(ui->statTable->rowCount() + 1);
        ui->statTable->setItem(ui->statTable->rowCount() - 1, 0, new QTableWidgetItem(name));
        ui->statTable->setItem(ui->statTable->rowCount() - 1, 1, new QTableWidgetItem(""));
    };

    addStatItem("Samples");
    addStatItem("Total Time");
    addStatItem("Distance");
    addStatItem("Distance ABS");
    addStatItem("Distance GNSS");
    addStatItem("Wh");
    addStatItem("Wh Charged");
    addStatItem("Ah");
    addStatItem("Ah Charged");
    addStatItem("Avg Speed");
    addStatItem("Avg Speed GNSS");
    addStatItem("Efficiency");
    addStatItem("Efficiency GNSS");
    addStatItem("Avg Sample Rate");

    QTime t(0, 0, 0, 0);
    t = t.addMSecs(timeTotMs);

    ui->statTable->item(0, 1)->setText(QString::number(samples));
    ui->statTable->item(1, 1)->setText(t.toString("hh:mm:ss.zzz"));
    ui->statTable->item(2, 1)->setText(QString::number(meters, 'f', 2) + " m");
    ui->statTable->item(3, 1)->setText(QString::number(metersAbs, 'f', 2) + " m");
    ui->statTable->item(4, 1)->setText(QString::number(metersGnss, 'f', 2) + " m");
    ui->statTable->item(5, 1)->setText(QString::number(wh, 'f', 2) + " Wh");
    ui->statTable->item(6, 1)->setText(QString::number(whCharge, 'f', 2) + " Wh");
    ui->statTable->item(7, 1)->setText(QString::number(ah, 'f', 2) + " Ah");
    ui->statTable->item(8, 1)->setText(QString::number(ahCharge, 'f', 2) + " Ah");
    ui->statTable->item(9, 1)->setText(QString::number(3.6 * metersAbs / (double(timeTotMs) / 1000.0), 'f', 2) + " km/h");
    ui->statTable->item(10, 1)->setText(QString::number(3.6 * metersGnss / (double(timeTotMs) / 1000.0), 'f', 2) + " km/h");
    ui->statTable->item(11, 1)->setText(QString::number((wh - whCharge) / (metersAbs / 1000.0), 'f', 2) + " Wh/km");
    ui->statTable->item(12, 1)->setText(QString::number((wh - whCharge) / (metersGnss / 1000.0), 'f', 2) + " Wh/km");
    ui->statTable->item(13, 1)->setText(QString::number(double(samples - 1) / (double(timeTotMs) / 1000.0), 'f', 2) + " Hz");
}

void PageLogAnalysis::updateDataAndPlot(double time)
{
    if (mLogTruncated.isEmpty()) {
        return;
    }

    mPlayPosNow = time;

    double upper = ui->plot->xAxis->range().upper;
    double lower = ui->plot->xAxis->range().lower;
    if (time > upper) {
        time = upper;
    } else if (time < lower) {
        time = lower;
    }
    QVector<double> x(2) , y(2);
    x[0] = time; y[0] = ui->plot->yAxis->range().lower;
    x[1] = time; y[1] = ui->plot->yAxis->range().upper;
    mVerticalLine->setData(x, y);
    mVerticalLine->setVisible(true);
    ui->plot->replotWhenVisible();

    auto sample = getLogSample(time);
    auto first = mLogTruncated.first();

    int ind = 0;
    for (int i = 0;i < sample.size();i++) {
        auto value = sample.at(i);
        const auto &header = mLogHeader[i];

        if (header.isRelativeToFirst) {
            value -= first[i];

            if (header.isTimeStamp && value < 0) {
                value += 60 * 60 * 24;
            }
        }

        if (!mInd_fault.contains(ind)) {
            if (header.isTimeStamp) {
                QTime t(0, 0, 0, 0);
                t = t.addMSecs(value * 1000);
                ui->dataTable->item(ind, dataTableColValue)->setText(t.toString("hh:mm:ss.zzz"));
            } else {
                ui->dataTable->item(ind, dataTableColValue)->setText(
                            QString::number(value, 'f', header.precision) + " " + header.unit);
            }
        } else {
            ui->dataTable->item(ind, dataTableColValue)->setText(Commands::faultToStr(mc_fault_code(round(value))).mid(11));
        }

        ind++;
    }

    updateSelectedDataItemValues();

    bool skip = false;
    if (mInd_gnss_h_acc >= 0) {
        double h_acc = sample[mInd_gnss_h_acc];

        skip = true;
        if (h_acc > 0.0 &&
                (!ui->filterOutlierBox->isChecked() ||
                 h_acc < ui->filterhAccBox->value())) {
            skip = false;
        }
    }

    if (mInd_gnss_lat < 0 || mInd_gnss_lon < 0) {
        skip = true;
    }

    if (!skip) {
        double i_llh[3];
        double llh[3];
        double xyz[3];

        ui->map->getEnuRef(i_llh);
        llh[0] = sample[mInd_gnss_lat];
        llh[1] = sample[mInd_gnss_lon];
        if (mInd_gnss_alt >= 0) {
            llh[2] = sample[mInd_gnss_alt];
        } else {
            llh[2] = 0.0;
        }

        if (!ui->filterOutlierBox->isChecked() ||
            Utility::distLlhToLlh(llh[0], llh[1], 0.0, i_llh[0], i_llh[1], 0.0) < (ui->filterdMaxBox->value() * 1000.0)) {
            Utility::llhToEnu(i_llh, llh, xyz);

            LocPoint p;
            p.setXY(xyz[0], xyz[1]);
            p.setRadius(10);

            ui->map->setInfoTraceNow(1);
            ui->map->clearInfoTrace();
            ui->map->addInfoPoint(p);

            if (ui->followBox->isChecked()) {
                ui->map->moveView(xyz[0], xyz[1]);
            }
        }
    }

    if (mInd_roll >= 0 && mInd_pitch >= 0 && mInd_yaw >= 0) {
        m3dView->setRollPitchYaw(sample[mInd_roll] * 180.0 / M_PI, sample[mInd_pitch] * 180.0 / M_PI,
                                 mUseYawBox->isChecked() ? sample[mInd_yaw] * 180.0 / M_PI : 0.0);
    }
}

QVector<double> PageLogAnalysis::getLogSample(double time)
{
    QVector<double> d;

    if (!mLogTruncated.isEmpty()) {
        d = mLogTruncated.first();

        if (mInd_t_day >= 0) {
            double startTime = d[mInd_t_day];

            for (auto dn: mLogTruncated) {
                double timeNow = dn[mInd_t_day] - startTime;
                if (timeNow < 0) { // Handle midnight
                    timeNow += 60 * 60 * 24;
                }

                if (timeNow >= time) {
                    d = dn;
                    break;
                }
            }
        }
    }

    return d;
}

void PageLogAnalysis::updateTileServers()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    if (ui->tilesOsmButton->isChecked()) {
        ui->map->osmClient()->setTileServerUrl("http://tiles.vedder.se");
        ui->map->osmClient()->setCacheDir(base + "/osm_tiles/osm");
        ui->map->osmClient()->clearCacheMemory();
    } else if (ui->tilesHiResButton->isChecked()) {
        ui->map->osmClient()->setTileServerUrl("http://c.osm.rrze.fau.de/osmhd");
        ui->map->osmClient()->setCacheDir(base + "/osm_tiles/hd");
        ui->map->osmClient()->clearCacheMemory();
    }
}

void PageLogAnalysis::logListRefresh()
{
    ui->logTable->setRowCount(0);
    QSettings set;
    if (set.contains("pageloganalysis/lastdir")) {    
        QString dirPath = set.value("pageloganalysis/lastdir").toString();

        while (dirPath.startsWith("/..")) {
            dirPath.remove(0, 3);
        }
        set.setValue("pageloganalysis/lastdir", dirPath);

        ui->pathLabel->setText(dirPath);

        QDir dir(dirPath);
        if (dir.exists()) {
            foreach (QFileInfo d, dir.entryInfoList(QDir::Dirs | QDir::NoDot, QDir::Name)) {
                if (d.fileName() == ".." && dirPath == "/") {
                    continue;
                }

                QTableWidgetItem *itName = new QTableWidgetItem(d.fileName());
                itName->setData(Qt::UserRole, d.absoluteFilePath());
                ui->logTable->setRowCount(ui->logTable->rowCount() + 1);
                ui->logTable->setItem(ui->logTable->rowCount() - 1, 0, itName);
                ui->logTable->setItem(ui->logTable->rowCount() - 1, 1,
                                      new QTableWidgetItem("Folder"));
            }
            foreach (QFileInfo f, dir.entryInfoList(QStringList() << "*.csv" << "*.Csv" << "*.CSV" << "*.vesclog",
                                                QDir::Files, QDir::Name)) {
                QTableWidgetItem *itName = new QTableWidgetItem(f.fileName());
                itName->setData(Qt::UserRole, f.absoluteFilePath());
                ui->logTable->setRowCount(ui->logTable->rowCount() + 1);
                ui->logTable->setItem(ui->logTable->rowCount() - 1, 0, itName);
                ui->logTable->setItem(ui->logTable->rowCount() - 1, 1,
                                      new QTableWidgetItem(QString("%1 MB").
                                                           arg(double(f.size())
                                                               / 1024.0 / 1024.0,
                                                               0, 'f', 2) +
                                                           logSummary(Utility::logFileInfo(f.absoluteFilePath()))));
            }
        }
    }
}

void PageLogAnalysis::on_logListUpButton_clicked()
{
    QSettings set;
    if (set.contains("pageloganalysis/lastdir")) {
        QString dirPath = set.value("pageloganalysis/lastdir").toString();
        QDir dir(dirPath);
        dir.cdUp();
        set.setValue("pageloganalysis/lastdir", dir.absolutePath());
        logListRefresh();
    }
}

void PageLogAnalysis::addDataItem(QString name, bool hasScale, double scaleStep, double scaleMax)
{
    ui->dataTable->setRowCount(ui->dataTable->rowCount() + 1);
    auto currentRow = ui->dataTable->rowCount() - 1;
    
    auto nameItem = new QTableWidgetItem(name);
    ui->dataTable->setItem(currentRow, dataTableColName, nameItem);

    auto valueItem = new QTableWidgetItem("");
    valueItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    valueItem->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    ui->dataTable->setItem(currentRow, dataTableColValue, valueItem);

    if (hasScale) {
        QDoubleSpinBox *sb = new QDoubleSpinBox;
        sb->setSingleStep(scaleStep);
        sb->setValue(1.0);
        sb->setMaximum(scaleMax);
        // Prevent mouse wheel focus to avoid changing the selection
        sb->setFocusPolicy(Qt::StrongFocus);
        ui->dataTable->setCellWidget(currentRow, dataTableColScale, sb);
        connect(sb, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                [this](double value) {
                    (void)value;
                    updateGraphs();
                });

        // Y1
        QTableWidgetItem *y1Item = new QTableWidgetItem("");
        y1Item->setCheckState(Qt::Unchecked);
        ui->dataTable->setItem(currentRow, dataTableColY1, y1Item);

        // Y2
        QTableWidgetItem *y2Item = new QTableWidgetItem("");
        y2Item->setCheckState(Qt::Unchecked);
        ui->dataTable->setItem(currentRow, dataTableColY2, y2Item);
    } else {
        ui->dataTable->setItem(currentRow, dataTableColScale, new QTableWidgetItem("N/A"));

        // Time stamps cannot be plotted, so they do not light up under the mouse
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEnabled);
        valueItem->setFlags(valueItem->flags() & ~Qt::ItemIsEnabled);
    }
}

void PageLogAnalysis::openLog(QString name, QByteArray data)
{
    VescLogFile::Reader log(data, name);
    if (!log.error.isEmpty()) {
        mVesc->emitMessageDialog(tr("Load Log"), log.error, false);
        return;
    }
    mVescLogData = log.binary ? data : QByteArray();

    storeSelection();
    // get label for current open file
    ui->currentLog->setText(name);
    if (log.isRealtime()) {
        loadVescLog(log.readSamples());
        ui->currentLog->setText(name);
    } else {
        resetInds();

        mLog.clear();
        mLogTruncated.clear();
        mLogHeader = log.columns;
        mLog = log.readRows();

        updateInds();

        generateMissingEntries();

        ui->dataTable->setRowCount(0);
        updateSelectedDataItems();

        if (mLog.size() == 0) {
            return;
        }

        foreach (auto e, mLogHeader) {
            addDataItem(e.name, !e.isTimeStamp, e.scaleStep, e.scaleMax);
        }

        restoreSelection();
        showOpenedLog();
    }

    if (!log.warning.isEmpty()) {
        mVesc->emitMessageDialog(tr("Log Recovery"), log.warning, false);
    }
}

void PageLogAnalysis::saveCsv(QString fileName)
{
    if (!fileName.toLower().endsWith(".csv")) {
        fileName += ".csv";
    }

    QFile file(fileName);

    if (!file.open(QIODevice::WriteOnly)) {
        mVesc->emitMessageDialog("Save File", "Cannot open destination", false);
        return;
    }

    mLastSaveCsvPath = fileName;

    // The plot has held values and derived columns. Export the rows of a .vesclog file as they are.
    if (!mVescLogData.isEmpty()) {
        VescLogFile::Reader(mVescLogData).writeCsv(file);
        return;
    }

    QTextStream os(&file);

    for (int i = 0;i < mLogHeader.size();i++) {
        auto h = mLogHeader.at(i);
        os << h.key << ":"
           << h.name << ":"
           << h.unit << ":"
           << h.precision << ":"
           << h.isRelativeToFirst << ":"
           << h.isTimeStamp;

        if (i < (mLogHeader.size() - 1)) {
            os << ";";
        }
    }

    os << "\n";

    for (int i = 0;i < mLog.size();i++) {
        for (int j = 0;j < mLog.at(i).size();j++) {
            os << Qt::fixed
               << qSetRealNumberPrecision(mLogHeader.at(j).precision)
               << mLog.at(i).at(j);

            if (j < (mLog.at(i).size() - 1)) {
                os << ";";
            }
        }
        os << "\n";
    }

    file.close();
}

void PageLogAnalysis::generateMissingEntries()
{
    // Create sample array if t_day is missing
    if (mInd_t_day < 0) {
        mLogHeader.append(LOG_HEADER("t_day", "Sample", "", 0));

        for (int i = 0;i < mLog.size();i++) {
            mLog[i].append(i);
        }
    }

    updateInds();

    // Initialize map enu ref
    if (mInd_gnss_lat >= 0 && mInd_gnss_lon >= 0) {
        double haccBest = 100000.0;
        double i_llh[3] = {57.71495867, 12.89134921, 220.0};
        bool refFound = false;

        foreach (auto &d, mLog) {
            double lat = d.at(mInd_gnss_lat);
            double lon = d.at(mInd_gnss_lon);
            double alt = 0;
            if (mInd_gnss_alt >= 0) {
                alt = d.at(mInd_gnss_alt);
            }

            double hacc = 0.0;
            if (mInd_gnss_h_acc >= 0) {
                hacc = d.at(mInd_gnss_h_acc);
            }

            if (hacc > 0.0 && hacc < haccBest) {
                haccBest = hacc;
                i_llh[0] = lat;
                i_llh[1] = lon;
                i_llh[2] = alt;
                refFound = true;
            }

            // Use first point with a position when hacc is not available
            if (mInd_gnss_h_acc < 0 && (lat != 0.0 || lon != 0.0)) {
                i_llh[0] = lat;
                i_llh[1] = lon;
                i_llh[2] = alt;
                refFound = true;
                break;
            }
        }

        if (refFound) {
            ui->map->setEnuRef(i_llh[0], i_llh[1], i_llh[2]);
        }

        bool tripEmpty = true;

        if (mInd_trip_gnss < 0) {
            mInd_trip_gnss = mLogHeader.size();
            mLogHeader.append(LOG_HEADER("trip_gnss", "Trip GNSS", "m", 3, true));
            for (int i = 0;i < mLog.size();i++) {
                mLog[i].append(0.0);
            }
        } else {
            auto first = mLog.size() > 0 ? mLog.first().at(mInd_trip_gnss) : 0.0;
            for (int i = 1;i < mLog.size();i++) {
                if (mLog.at(i).at(mInd_trip_gnss) != first) {
                    tripEmpty = false;
                    break;
                }
            }

            // Some logs have huge jumps. When that is the case we recompute
            // the trip counter.
            if (!tripEmpty) {
                for (int i = 1;i < mLog.size();i++) {
                    if (ui->filterOutlierBox->isChecked() &&
                        fabs(mLog.at(i - 1).at(mInd_trip_gnss) - mLog.at(i).at(mInd_trip_gnss)) >
                            (ui->filterdMaxBox->value() * 1000.0)) {
                        tripEmpty = true;
                        break;
                    }
                }
            }
        }

        if (tripEmpty) {
            double prevSampleGnss[3];
            bool prevSampleGnssSet = false;
            double metersGnss = 0.0;

            for (int i = 0;i < mLog.size();i++) {
                double lat = mLog.at(i).at(mInd_gnss_lat);
                double lon = mLog.at(i).at(mInd_gnss_lon);
                double alt = 0.0;
                if (mInd_gnss_alt >= 0) {
                    alt = mLog.at(i).at(mInd_gnss_alt);
                }

                double hacc = 0.0;
                if (mInd_gnss_h_acc >= 0) {
                    hacc = mLog.at(i).at(mInd_gnss_h_acc);
                }

                // Without hacc every point with a position counts
                bool valid = mInd_gnss_h_acc >= 0 ? hacc > 0.0 : (lat != 0.0 || lon != 0.0);

                if (valid && (!ui->filterOutlierBox->isChecked() ||
                                   (
                                       hacc < ui->filterhAccBox->value()) &&
                                       Utility::distLlhToLlh(lat, lon, alt, i_llh[0], i_llh[1], i_llh[2]) <
                                           (ui->filterdMaxBox->value() * 1000.0)
                                   )) {
                    if (prevSampleGnssSet) {
                        double i_llh[3];
                        double llh[3];
                        double xyz[3];
                        ui->map->getEnuRef(i_llh);

                        llh[0] = lat;
                        llh[1] = lon;
                        llh[2] = alt;
                        Utility::llhToEnu(i_llh, llh, xyz);

                        LocPoint p, p2;
                        p.setXY(xyz[0], xyz[1]);
                        p.setRadius(10);

                        llh[0] = prevSampleGnss[0];
                        llh[1] = prevSampleGnss[1];
                        llh[2] = prevSampleGnss[2];
                        Utility::llhToEnu(i_llh, llh, xyz);

                        p2.setXY(xyz[0], xyz[1]);
                        p2.setRadius(10);

                        metersGnss += p.getDistanceTo(p2);
                    }

                    prevSampleGnssSet = true;
                    prevSampleGnss[0] = lat;
                    prevSampleGnss[1] = lon;
                    prevSampleGnss[2] = alt;
                }

                mLog[i][mInd_trip_gnss] = metersGnss;
            }
        }
    }

    updateInds();
}

void PageLogAnalysis::storeSelection()
{
    mSelection.checkedY1Boxes.clear();
    mSelection.checkedY2Boxes.clear();

    // Selected y1 and y2 boxes
    for (int row = 0; row < ui->dataTable->rowCount(); row++) {
        auto rowText = ui->dataTable->item(row, dataTableColName)->text();

        QTableWidgetItem *itemY1 = ui->dataTable->item(row, dataTableColY1);
        if (itemY1 != nullptr && itemY1->checkState() == Qt::Checked) {
            mSelection.checkedY1Boxes.append(rowText);
        }

        QTableWidgetItem *itemY2 = ui->dataTable->item(row, dataTableColY2);
        if (itemY2 != nullptr && itemY2->checkState() == Qt::Checked) {
            mSelection.checkedY2Boxes.append(rowText);
        }
    }

    mSelection.scrollPos = ui->dataTable->verticalScrollBar()->value();
}

void PageLogAnalysis::restoreSelection()
{
    QSignalBlocker block(ui->dataTable);
    mGraphRowColors.clear();

    for (int row = 0;row < ui->dataTable->rowCount();row++) {
        auto rowText = ui->dataTable->item(row, dataTableColName)->text();
        bool checkedY1 = false;
        bool checkedY2 = false;

        foreach (auto i, mSelection.checkedY1Boxes) {
            if (rowText == i) {
                checkedY1 = true;
                break;
            }
        }

        foreach (auto i, mSelection.checkedY2Boxes) {
            if (rowText == i) {
                checkedY2 = true;
                break;
            }
        }

        if (checkedY1) {
            ui->dataTable->item(row, dataTableColY1)->setCheckState(Qt::Checked);
        }

        if (checkedY2) {
            ui->dataTable->item(row, dataTableColY2)->setCheckState(Qt::Checked);
        }
    }
    ui->dataTable->verticalScrollBar()->setValue(mSelection.scrollPos);
    updateSelectedDataItems();
}

void PageLogAnalysis::setFileButtonsEnabled(bool en)
{
    ui->vescLogListOpenButton->setEnabled(en);
    ui->vescSaveAsButton->setEnabled(en);
    ui->vescLogListRefreshButton->setEnabled(en);
    ui->vescLogDeleteButton->setEnabled(en);
    ui->vescUpButton->setEnabled(en);

    // The transfer progress shows while the buttons wait for it
    ui->vescDisplay->setVisible(!en);
    ui->vescLogCancelButton->setVisible(!en);
}

void PageLogAnalysis::on_saveMapPdfButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save PDF"), "",
                                                    tr("PDF Files (*.pdf)"));

    if (!fileName.isEmpty()) {
        if (!fileName.toLower().endsWith(".pdf")) {
            fileName.append(".pdf");
        }

        ui->map->printPdf(fileName,
                          ui->saveWidthBox->value(),
                          ui->saveHeightBox->value());
    }
}

void PageLogAnalysis::on_saveMapPngButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save Image"), "",
                                                    tr("PNG Files (*.png)"));

    if (!fileName.isEmpty()) {
        if (!fileName.toLower().endsWith(".png")) {
            fileName.append(".png");
        }

        ui->map->printPng(fileName,
                          ui->saveWidthBox->value(),
                          ui->saveHeightBox->value());
    }
}

void PageLogAnalysis::on_savePlotPdfButton_clicked()
{
    Utility::plotSavePdf(ui->plot, ui->saveWidthBox->value(), ui->saveHeightBox->value());
}

void PageLogAnalysis::on_savePlotPngButton_clicked()
{
    Utility::plotSavePng(ui->plot, ui->saveWidthBox->value(), ui->saveHeightBox->value());
}

void PageLogAnalysis::on_centerButton_clicked()
{
    ui->map->zoomInOnInfoTrace(-1, 0.1);
}

void PageLogAnalysis::on_logListOpenButton_clicked()
{
    auto items = ui->logTable->selectedItems();

    if (items.size() > 0) {
        QString fileName = items.
                first()->data(Qt::UserRole).toString();
        
        if (QDir(fileName).exists()) {
            QSettings set;
            set.setValue("pageloganalysis/lastdir", fileName);
            logListRefresh();
            return;
        }

        QFile inFile(fileName);
        if (inFile.open(QIODevice::ReadOnly)) {
            openLog("Local: " + fileName, inFile.readAll());
        } 
    } else {
        mVesc->emitMessageDialog("Open Log", "No Log Selected", false);
    }
}

void PageLogAnalysis::on_logListRefreshButton_clicked()
{
    logListRefresh();
}

void PageLogAnalysis::on_logTable_cellDoubleClicked(int row, int column)
{
    (void)row; (void)column;
    on_logListOpenButton_clicked();
}

void PageLogAnalysis::on_vescLogListRefreshButton_clicked()
{
    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog("Refresh", "Not conected", false, false);
        mVescLastPath = "";
        return;
    }

    ui->vescLogTable->setRowCount(0);

    ui->vescLogTab->setEnabled(false);
    auto res = mVesc->commands()->fileBlockList(mVescLastPath);
    ui->vescLogTab->setEnabled(true);

    for (auto f: res) {
        FILE_LIST_ENTRY fe;
        if (f.canConvert<FILE_LIST_ENTRY>()) {
            fe = f.value<FILE_LIST_ENTRY>();
        }

        if (!fe.isDir && !fe.name.toLower().endsWith(".csv") && !VescLogFile::hasBinarySuffix(fe.name)) {
            continue;
        }

        QTableWidgetItem *itName = new QTableWidgetItem(fe.name);
        itName->setData(Qt::UserRole, QVariant::fromValue(fe));
        itName->setIcon(fe.isDir ? Utility::getIcon("icons/Open Folder-96.png") : Utility::getIcon("icons/Line Chart-96.png"));
        ui->vescLogTable->setRowCount(ui->vescLogTable->rowCount() + 1);
        ui->vescLogTable->setItem(ui->vescLogTable->rowCount() - 1, 0, itName);

        if (fe.isDir) {
            ui->vescLogTable->setItem(ui->vescLogTable->rowCount() - 1, 1,
                                      new QTableWidgetItem(QString("Dir, %1 files").arg(fe.size)));
        } else {
            ui->vescLogTable->setItem(ui->vescLogTable->rowCount() - 1, 1,
                                      new QTableWidgetItem(QString("%1 MB").
                                                           arg(double(fe.size)
                                                               / 1024.0 / 1024.0,
                                                               0, 'f', 2) + logSummary(fe)));
        }
    }
}



void PageLogAnalysis::on_vescLogListOpenButton_clicked()
{
    if (!ui->vescLogListOpenButton->isEnabled()) {
        return;
    }

    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog("Open", "Not conected", false, false);
        mVescLastPath = "";
        return;
    }

    auto items = ui->vescLogTable->selectedItems();

    if (items.size() > 0) {
        FILE_LIST_ENTRY fe;
        if (items.first()->data(Qt::UserRole).canConvert<FILE_LIST_ENTRY>()) {
            fe = items.first()->data(Qt::UserRole).value<FILE_LIST_ENTRY>();
        }

        if (fe.isDir) {
            mVescLastPath += "/" + fe.name;
            mVescLastPath.replace("//", "/");
            on_vescLogListRefreshButton_clicked();
        } else {
            setFileButtonsEnabled(false);
            auto data = mVesc->commands()->fileBlockRead(mVescLastPath + "/" + fe.name);
            setFileButtonsEnabled(true);
            if (!data.isEmpty()) {
                openLog("Device: " + fe.name, data);
            }
        }
    }
}

void PageLogAnalysis::on_vescUpButton_clicked()
{
    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog("Up", "Not conected", false, false);
        mVescLastPath = "";
        return;
    }

    if (mVescLastPath.lastIndexOf("/") >= 0) {
        mVescLastPath = mVescLastPath.mid(0, mVescLastPath.lastIndexOf("/"));
        on_vescLogListRefreshButton_clicked();
    }
}

void PageLogAnalysis::on_vescLogCancelButton_clicked()
{
    mVesc->commands()->fileBlockCancel();
}

void PageLogAnalysis::on_vescLogTable_cellDoubleClicked(int row, int column)
{
    (void)row; (void)column;
    on_vescLogListOpenButton_clicked();
}

void PageLogAnalysis::on_vescSaveAsButton_clicked()
{
    auto items = ui->vescLogTable->selectedItems();

    if (items.size() <= 0) {
        mVesc->emitMessageDialog("Save File", "No file selected", false);
        return;
    }

    FILE_LIST_ENTRY fe;
    if (items.first()->data(Qt::UserRole).canConvert<FILE_LIST_ENTRY>()) {
        fe = items.first()->data(Qt::UserRole).value<FILE_LIST_ENTRY>();
    }

    if (fe.isDir) {
        mVesc->emitMessageDialog("Save File", "Cannot save directory, only files. Multiple "
                                              "files can be selected too.", false);
    } else {
        if (items.size() == 2) {
            bool binary = VescLogFile::hasBinarySuffix(fe.name);
            QString csv = tr("CSV files (*.csv)");
            QString selected;
            QString path = "";
            if (!mLastSaveAsPath.isEmpty()) {
                path = mLastSaveAsPath + "/" + fe.name;
            }

            QString fileName = QFileDialog::getSaveFileName(this,
                                                            tr("Save Log File"),
                                                            path,
                                                            binary ? tr("VESC logs (*.vesclog)") + ";;" + csv : csv,
                                                            &selected);

            if (!fileName.isEmpty()) {
                // A .vesclog file can be saved as it is or converted to CSV
                bool convert = binary && (selected == csv || fileName.endsWith(".csv", Qt::CaseInsensitive));
                if (convert && VescLogFile::hasBinarySuffix(fileName)) {
                    fileName.chop(8);
                }
                QString suffix = binary && !convert ? ".vesclog" : ".csv";
                if (!fileName.endsWith(suffix, Qt::CaseInsensitive)) {
                    fileName += suffix;
                }

                QFileInfo fi(fileName);
                mLastSaveAsPath = fi.canonicalPath();

                setFileButtonsEnabled(false);
                auto data = mVesc->commands()->fileBlockRead(mVescLastPath + "/" + fe.name);
                setFileButtonsEnabled(true);

                if (data.isEmpty()) {
                    mVesc->emitStatusMessage("Could not read " + fe.name, false);
                    return;
                }

                QFile file(fileName);

                if (!file.open(QIODevice::WriteOnly)) {
                    mVesc->emitMessageDialog("Save File", "Cannot open destination", false);
                    return;
                }

                if (convert) {
                    VescLogFile::Reader(data, fe.name).writeCsv(file);
                } else {
                    file.write(data);
                }
                file.close();
            }
        } else {
            QString path = QFileDialog::getExistingDirectory(this,
                                                             tr("Choose Destination"),
                                                             mLastSaveAsPath,
                                                             QFileDialog::ShowDirsOnly |
                                                             QFileDialog::DontResolveSymlinks);
            if (!path.isEmpty()) {
                setFileButtonsEnabled(false);

                mLastSaveAsPath = path;

                bool didCancel = false;
                foreach (auto it, items) {
                    if (didCancel) {
                        break;
                    }

                    if (it->data(Qt::UserRole).canConvert<FILE_LIST_ENTRY>()) {
                        fe = it->data(Qt::UserRole).value<FILE_LIST_ENTRY>();
                        if (!fe.isDir) {
                            auto data = mVesc->commands()->fileBlockRead(mVescLastPath + "/" + fe.name);
                            didCancel = mVesc->commands()->fileBlockDidCancel();
                            QFile file(path + "/" + fe.name);
                            if (!data.isEmpty() && file.open(QIODevice::WriteOnly)) {
                                file.write(data);
                                file.close();
                            }
                        }
                    }
                }

                setFileButtonsEnabled(true);
            }
        }
    }
}

void PageLogAnalysis::on_vescLogDeleteButton_clicked()
{
    auto items = ui->vescLogTable->selectedItems();

    if (items.size() <= 0) {
        mVesc->emitMessageDialog("Delete File", "No file selected", false);
        return;
    }

    int ret = QMessageBox::Cancel;
    if (items.size() == 2) {
        FILE_LIST_ENTRY fe;
        if (items.first()->data(Qt::UserRole).canConvert<FILE_LIST_ENTRY>()) {
            fe = items.first()->data(Qt::UserRole).value<FILE_LIST_ENTRY>();
        }

        if (fe.isDir) {
            ret = QMessageBox::warning(this,
                                       tr("Delete Directory"),
                                       tr("This is going to delete %1 and its content permanently. Are you sure?").arg(fe.name),
                                       QMessageBox::Yes | QMessageBox::Cancel);
        } else {
            ret = QMessageBox::warning(this,
                                       tr("Delete File"),
                                       tr("This is going to delete %1 permanently. Are you sure?").arg(fe.name),
                                       QMessageBox::Yes | QMessageBox::Cancel);
        }
    } else {
        ret = QMessageBox::warning(this,
                                   tr("Delete"),
                                   tr("This is going to delete the selected files and directories. Are you sure?"),
                                   QMessageBox::Yes | QMessageBox::Cancel);
    }

    if (ret == QMessageBox::Yes) {
        ui->vescLogTab->setEnabled(false);
        int cnt = 0;
        foreach (auto it, items) {
            if (it->data(Qt::UserRole).canConvert<FILE_LIST_ENTRY>()) {
                auto fe = it->data(Qt::UserRole).value<FILE_LIST_ENTRY>();
                bool ok = mVesc->commands()->fileBlockRemove(mVescLastPath + "/" + fe.name);
                if (ok) {
                    cnt++;
                    mVesc->emitStatusMessage("File deleted", true);
                }
            }
        }
        ui->vescLogTab->setEnabled(true);

        if (cnt > 0) {
            on_vescLogListRefreshButton_clicked();
        }
    }
}

void PageLogAnalysis::on_saveCsvButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save Log File"), mLastSaveCsvPath,
                                                    tr("CSV files (*.csv)"));

    if (!fileName.isEmpty()) {
        saveCsv(fileName);
    }
}

void PageLogAnalysis::on_logLocalOpenButton_clicked()
{
    auto items = ui->logLocalTable->selectedItems();

    if (items.size() > 0) {
        QString fileName = items.
                           first()->data(Qt::UserRole).toString();

        QFile inFile(fileName);
        if (inFile.open(QIODevice::ReadOnly)) {
            openLog("Local: " + fileName, inFile.readAll());
        }
    } else {
        mVesc->emitMessageDialog("Open Log", "No Log Selected", false);
    }
}

void PageLogAnalysis::on_logLocalRefreshButton_clicked()
{
    ui->logLocalTable->setRowCount(0);
    QSettings set;
    if (set.contains("path_local_log")) {
        QString dirPath = set.value("path_local_log").toString();

        while (dirPath.startsWith("/..")) {
            dirPath.remove(0, 3);
        }

        QDir dir(dirPath);
        if (dir.exists()) {
            foreach (QFileInfo f, dir.entryInfoList(QStringList() << "*.csv" << "*.Csv" << "*.CSV" << "*.vesclog",
                                                    QDir::Files, QDir::Name)) {
                QTableWidgetItem *itName = new QTableWidgetItem(f.fileName());
                itName->setData(Qt::UserRole, f.absoluteFilePath());
                ui->logLocalTable->setRowCount(ui->logLocalTable->rowCount() + 1);
                ui->logLocalTable->setItem(ui->logLocalTable->rowCount() - 1, 0, itName);
                ui->logLocalTable->setItem(ui->logLocalTable->rowCount() - 1, 1,
                                           new QTableWidgetItem(QString("%1 MB").
                                                                arg(double(f.size())
                                                                        / 1024.0 / 1024.0,
                                                                    0, 'f', 2) +
                                                                logSummary(Utility::logFileInfo(f.absoluteFilePath()))));
            }
        }
    }
}

void PageLogAnalysis::on_logLocalTable_cellDoubleClicked(int row, int column)
{
    (void)row; (void)column;
    on_logLocalOpenButton_clicked();
}

void PageLogAnalysis::on_logLocalDeleteButton_clicked()
{
    auto items = ui->logLocalTable->selectedItems();

    int ret = QMessageBox::Cancel;
    if (items.size() > 0) {
        ret = QMessageBox::warning(this,
                                   tr("Delete File(s)"),
                                   tr("This is going to delete the selected file(s) permanently. Are you sure?"),
                                   QMessageBox::Yes | QMessageBox::Cancel);

        if (ret == QMessageBox::Yes) {
            foreach (auto file, items) {
                QString fileName = file->data(Qt::UserRole).toString();

                QFile fileNow(fileName);
                if (fileNow.exists()) {
                    fileNow.remove();
                }
            }

            on_logLocalRefreshButton_clicked();
        }
    } else {
        mVesc->emitMessageDialog("Delete File(s)", "No file(s) selected", false);
    }
}

void PageLogAnalysis::on_showLegendBox_toggled(bool checked)
{
    // The legend leaves its row above the plot while it is hidden, so that the row takes no room
    auto legendRow = qobject_cast<QCPLayoutGrid*>(ui->plot->plotLayout()->element(0, 0));
    if (checked) {
        legendRow->addElement(0, 0, ui->plot->legend);
    } else {
        legendRow->take(ui->plot->legend);
    }

    ui->plot->legend->setVisible(checked);
    ui->plot->replotWhenVisible();
}

