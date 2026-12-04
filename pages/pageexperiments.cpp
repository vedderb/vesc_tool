/*
    Copyright 2018 Benjamin Vedder	benjamin@vedder.se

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

#include "pageexperiments.h"
#include "ui_pageexperiments.h"
#include "utility.h"

#include <QDebug>
#include <QFileDialog>
#include <QMessageBox>
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <cmath>

#ifdef HAS_SERIALPORT
#include <QSerialPortInfo>
#endif

// A value watched on the EXT Monitor, with its unit dimmed
static QString readoutText(double value, QString unit)
{
    return QString("%1 <span style=\"color:%2;font-size:9pt\">%3</span>")
            .arg(value).arg(Utility::getAppQColor("mutedText").name(), unit);
}

PageExperiments::PageExperiments(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageExperiments)
{
    ui->setupUi(this);
    layout()->setContentsMargins(0, 0, 0, 0);
    ui->stripLayout->setAlignment(ui->saveLayout, Qt::AlignRight);
    mVesc = 0;

    ui->currentRunButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->dutyRunButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->rpmRunButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->rescaleButton->setIcon(Utility::getIcon("icons/size_off.png"));
    ui->victronRefreshButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->victronConnectButton->setIcon(Utility::getIcon("icons/Connected-96.png"));
    ui->victronDisconnectButton->setIcon(Utility::getIcon("icons/Disconnected-96.png"));
    ui->openButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->openCompButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->saveCsvButton->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->savePngButton->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->savePdfButton->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->compCloseButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
    ui->stopButton->setIcon(Utility::getIcon("icons/stop.png"));
    ui->extNoteIcon->setPixmap(Utility::getIcon("icons/About-96.png"));

    QIcon mycon = QIcon(Utility::getIcon("icons/expand_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/expand_on.png"), QIcon::Normal, QIcon::On);
    mycon.addPixmap(Utility::getIcon("icons/expand_off.png"), QIcon::Normal, QIcon::Off);
    ui->zoomHButton->setIcon(mycon);

    mycon = QIcon(Utility::getIcon("icons/expand_v_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/expand_v_on.png"), QIcon::Normal, QIcon::On);
    mycon.addPixmap(Utility::getIcon("icons/expand_v_off.png"), QIcon::Normal, QIcon::Off);
    ui->zoomVButton->setIcon(mycon);

    mycon = QIcon(Utility::getIcon("icons/size_off.png"));
    mycon.addPixmap(Utility::getIcon("icons/size_on.png"), QIcon::Normal, QIcon::On);
    mycon.addPixmap(Utility::getIcon("icons/size_off.png"), QIcon::Normal, QIcon::Off);
    ui->autoscaleButton->setIcon(mycon);


    mTimer = new QTimer(this);
    mTimer->start(ui->sampleIntervalBox->value());
    mState = EXPERIMENT_OFF;
    mRunCanTarget = -1;

    connect(mTimer, SIGNAL(timeout()),
            this, SLOT(timerSlot()));

    ui->plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);

    Utility::setPlotColors(ui->plot);
    Utility::setPlotLegendRow(ui->plot);
    ui->plot->xAxis->setLabel("Seconds (s)");
    ui->plot->yAxis2->setLabel("ERPM");
    ui->plot->yAxis2->setVisible(true);

    // The show list is the legend on screen: each name gets the colour of its line and a dimmed unit
    QList<QPair<QLabel*, QString> > showLabels = {
        {ui->showPowerLabel, "plot_graph1"}, {ui->showCurrentLabel, "plot_graph2"},
        {ui->showCurrentInLabel, "plot_graph3"}, {ui->showVoltageLabel, "plot_graph4"},
        {ui->showTempFetLabel, "plot_graph5"}, {ui->showTempFetIndLabel, "plot_graph6"},
        {ui->showTempMotorLabel, "plot_graph9"}, {ui->showDutyLabel, "plot_graph10"},
        {ui->showErpmLabel, "plot_graph11"}};
    QString muted = Utility::getAppQColor("mutedText").name();
    for (auto &l: showLabels) {
        QString text = l.first->text().toHtmlEscaped();
        text.replace(QRegularExpression(" \\((.*)\\)$"), QString(" <span style=\"color:%1\">\\1</span>").arg(muted));
        text.replace(" right axis", QString(" <span style=\"color:%1\">right axis</span>").arg(muted));
        l.first->setText(QString("<span style=\"color:%1\">\u2501</span>&nbsp;&nbsp;%2")
                         .arg(Utility::getAppQColor(l.second).name(), text));
    }

#ifdef HAS_SERIALPORT
    mVictronPort = new QSerialPort(this);
#endif
    mVictronVoltage = 0.0;
    mVictronCurrent = 0.0;
    mVictronTimer.start();

    connect(ui->showCurrentButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showPowerButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showVoltageButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCurrentInButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showTempMotorButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showTempFetButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showTempFetIndButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showDutyButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});

    connect(ui->showCCurrentButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCPowerButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCVoltageButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCCurrentInButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCTempMotorButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCTempFetButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCTempFetIndButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});
    connect(ui->showCDutyButton, &QPushButton::toggled,
            [=]() {plotSamples(false);});

    connect(ui->compAEdit, &QLineEdit::textChanged,
            [=]() {plotSamples(false);});
    connect(ui->compBEdit, &QLineEdit::textChanged,
            [=]() {plotSamples(false);});

#ifdef HAS_SERIALPORT
    connect(mVictronPort, SIGNAL(readyRead()),
            this, SLOT(victronDataAvailable()));
#endif

    plotSamples(false);
    on_victronRefreshButton_clicked();
}

PageExperiments::~PageExperiments()
{
    delete ui;
}

// A compact window has the strip in two rows, the Run buttons beside the fields, an ERPM box that is wider than the
// duty box above it and only the icon on the key that closes the comparison
void PageExperiments::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange) {
        bool compact = window()->property("compact").toBool();
        ui->stripLayout->setDirection(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        ui->gridLayout->addWidget(ui->dutyRunButton, compact ? 3 : 4, compact ? 2 : 0, 1, compact ? 1 : 2);
        ui->gridLayout_2->addWidget(ui->currentRunButton, compact ? 3 : 4, compact ? 2 : 0, 1, compact ? 1 : 2);
        ui->gridLayout_3->addWidget(ui->rpmRunButton, compact ? 3 : 4, compact ? 3 : 0, 1, compact ? 1 : 3);
        ui->gridLayout_4->addWidget(ui->groupBox_2, 0, 1, 1, compact ? 2 : 1);
        ui->gridLayout_4->addWidget(ui->groupBox_3, 1, 0, 1, compact ? 2 : 1);
        ui->gridLayout_4->addWidget(ui->groupBox_5, 1, compact ? 2 : 1, Qt::AlignTop);
        ui->gridLayout_4->setColumnMinimumWidth(1, compact ? 130 : 0);
        ui->compCloseButton->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    }
}

VescInterface *PageExperiments::vesc() const
{
    return mVesc;
}

void PageExperiments::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    connect(mVesc->commands(), SIGNAL(valuesReceived(MC_VALUES,uint)),
            this, SLOT(valuesReceived(MC_VALUES,uint)));
    connect(mVesc, &VescInterface::portConnectedChanged, this, [this]() {
        if (mState != EXPERIMENT_OFF) {
            stop();
        }
    });
}

void PageExperiments::stop()
{
    mVesc->commands()->setCurrent(0);
    mState = EXPERIMENT_OFF;
    ui->progressBar->setValue(100);
}

void PageExperiments::valuesReceived(MC_VALUES values, unsigned int mask)
{
    (void)mask;

    if (mState != EXPERIMENT_OFF) {
#ifdef HAS_SERIALPORT
        if (mVictronPort->isOpen()) {
            values.current_in = mVictronCurrent;
            values.v_in = mVictronVoltage;
        }
#endif

        mTimeVec.append((double)mExperimentTimer.elapsed() / 1000.0);
        mCurrentInVec.append(values.current_in);
        mCurrentMotorVec.append(values.current_motor);
        mPowerVec.append(values.current_in * values.v_in);
        mVoltageVec.append(values.v_in);
        mRpmVec.append(values.rpm);
        mTempFetVec.append(values.temp_mos);
        mTempFet1Vec.append(values.temp_mos_1);
        mTempFet2Vec.append(values.temp_mos_2);
        mTempFet3Vec.append(values.temp_mos_3);
        mTempMotorVec.append(values.temp_motor);
        mDutyVec.append(values.duty_now * 100.0);

        plotSamples(false);
    }
}

void PageExperiments::timerSlot()
{
#ifdef HAS_SERIALPORT
    if (mVictronPort->isOpen() && mVictronTimer.elapsed() >= 5) {
        mVictronTimer.restart();
        static bool current  = false;
        if (current) {
            victronGetCurrent();
        } else {
            victronGetVoltage();
        }
        current = !current;
    }
#endif

    if (mState != EXPERIMENT_OFF && canTarget() != mRunCanTarget) {
        stop();
        return;
    }

    if(mState == EXPERIMENT_HOLD){
        mVesc->commands()->setRpm( ui->rpmEndBox->value() );
    }else{
        if (mState != EXPERIMENT_OFF) {

            mVesc->commands()->getValues();

            double from = 0.0;
            double to = 0.0;
            double step = 0.0;
            double stepTime = 0.0;

            switch (mState) {
            case EXPERIMENT_DUTY:
                from = ui->dutyFromBox->value();
                to = ui->dutyToBox->value();
                step = ui->dutyStepBox->value();
                stepTime = ui->dutyStepTimeBox->value();
                break;

            case EXPERIMENT_CURRENT:
                from = ui->currentFromBox->value();
                to = ui->currentToBox->value();
                step = ui->currentStepBox->value();
                stepTime = ui->currentStepTimeBox->value();
                break;

            case EXPERIMENT_RPM:
                from = ui->rpmFromBox->value();
                to = ui->rpmToBox->value();
                step = ui->rpmStepBox->value();
                stepTime = ui->rpmStepTimeBox->value();
                break;

            default:
                break;
            }

            if (from > to) {
                step = -step;
            }

            double elapsedSecs = (double)mExperimentTimer.elapsed() / 1000.0;
            double totalSteps = (to - from) / step;
            double totalTime = totalSteps * stepTime;
            double progress = elapsedSecs / totalTime;
            double stepNow = floor(progress * totalSteps);
            double valueNow = from + stepNow * step;

            if (progress >= 1.0) {
                ui->progressBar->setValue(100);

                if (mState == EXPERIMENT_RPM && ui->keepRPMcheckBox->isChecked()) {
                    mVesc->commands()->setRpm(ui->rpmEndBox->value());
                    mState = EXPERIMENT_HOLD;
                } else {
                    mVesc->commands()->setCurrent(0);
                    mState = EXPERIMENT_OFF;
                }
            } else {
                if (!std::isfinite(valueNow)) {
                    return;
                }

                ui->progressBar->setValue(progress * 100);

                switch (mState) {
                case EXPERIMENT_DUTY:
                    mVesc->commands()->setDutyCycle(valueNow);
                    break;

                case EXPERIMENT_CURRENT:
                    mVesc->commands()->setCurrent(valueNow);
                    break;

                case EXPERIMENT_RPM:
                    mVesc->commands()->setRpm(valueNow);
                    break;

                default:
                    break;
                }
            }
        }
    }
}

void PageExperiments::on_dutyRunButton_clicked()
{
    if (ui->dutyStepBox->value() <= 0.0) {
        return;
    }

    mState = EXPERIMENT_DUTY;
    mRunCanTarget = canTarget();
    mExperimentTimer.start();
    resetSamples();
}

void PageExperiments::on_currentRunButton_clicked()
{
    if (ui->currentStepBox->value() <= 0.0) {
        return;
    }

    mState = EXPERIMENT_CURRENT;
    mRunCanTarget = canTarget();
    mExperimentTimer.start();
    resetSamples();
}

void PageExperiments::on_rpmRunButton_clicked()
{
    if (ui->rpmStepBox->value() <= 0.0) {
        return;
    }

    mState = EXPERIMENT_RPM;
    mRunCanTarget = canTarget();
    mExperimentTimer.start();
    resetSamples();
}

void PageExperiments::on_sampleIntervalBox_valueChanged(int arg1)
{
    mTimer->setInterval(arg1);
}

void PageExperiments::on_stopButton_clicked()
{
    stop();
}

int PageExperiments::canTarget()
{
    return mVesc->commands()->getSendCan() ? mVesc->commands()->getCanSendId() : -1;
}

void PageExperiments::resetSamples()
{
    mTimeVec.clear();
    mCurrentInVec.clear();
    mCurrentMotorVec.clear();
    mVoltageVec.clear();
    mPowerVec.clear();
    mRpmVec.clear();
    mTempFetVec.clear();
    mTempFet1Vec.clear();
    mTempFet2Vec.clear();
    mTempFet3Vec.clear();
    mTempMotorVec.clear();
    mDutyVec.clear();
}

void PageExperiments::resetCompareSamples()
{
    mCTimeVec.clear();
    mCCurrentInVec.clear();
    mCCurrentMotorVec.clear();
    mCVoltageVec.clear();
    mCPowerVec.clear();
    mCRpmVec.clear();
    mCTempFetVec.clear();
    mCTempFet1Vec.clear();
    mCTempFet2Vec.clear();
    mCTempFet3Vec.clear();
    mCTempMotorVec.clear();
    mCDutyVec.clear();
}

void PageExperiments::updateZoom()
{
    Qt::Orientations plotOrientations = (Qt::Orientations)
            ((ui->zoomHButton->isChecked() ? Qt::Horizontal : 0) |
             (ui->zoomVButton->isChecked() ? Qt::Vertical : 0));

    ui->plot->axisRect()->setRangeZoom(plotOrientations);
}

QVector<double> PageExperiments::createScaledVector(QVector<double> &inVec, double maxValue, QString &scaleStr)
{
    double highest = 0.0;
    for (double d: inVec) {
        if (fabs(d) > highest) {
            highest = fabs(d);
        }
    }

    double scale = 1.0;
    bool scaleChanged = false;
    while ((highest / scale) > maxValue) {
        scale *= 10.0;
        scaleChanged = true;
    }

    QVector<double> res;
    for (double d: inVec) {
        res.append(d / scale);
    }

    scaleStr = "";
    if (scaleChanged) {
        scaleStr = QString(" x%1").arg(scale);
    }

    return res;
}

void PageExperiments::plotSamples(bool exportFormat)
{
    int graphIndex = 0;
    int lineWidth = 0;

    if (exportFormat) {
        lineWidth = 1;
    }

    ui->plot->clearGraphs();

    if (ui->showPowerButton->isChecked()) {
        QString scaleStr;
        QVector<double> scaled = createScaledVector(mPowerVec, 150.0, scaleStr);

        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph1"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Power (W)" + scaleStr);
        ui->plot->graph(graphIndex)->setData(mTimeVec, scaled);
        graphIndex++;
    }

    if (ui->showCurrentButton->isChecked()) {
        QString scaleStr;
        QVector<double> scaled = createScaledVector(mCurrentMotorVec, 150.0, scaleStr);

        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph2"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Current motor (A)" + scaleStr);
        ui->plot->graph(graphIndex)->setData(mTimeVec, scaled);
        graphIndex++;
    }

    if (ui->showCurrentInButton->isChecked()) {
        QString scaleStr;
        QVector<double> scaled = createScaledVector(mCurrentInVec, 150.0, scaleStr);

        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph3"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Current in (A)" + scaleStr);
        ui->plot->graph(graphIndex)->setData(mTimeVec, scaled);
        graphIndex++;
    }

    if (ui->showVoltageButton->isChecked()) {
        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph4"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Voltage in (V)");
        ui->plot->graph(graphIndex)->setData(mTimeVec, mVoltageVec);
        graphIndex++;
    }

    if (ui->showTempFetButton->isChecked()) {
        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph5"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Temp MOSFET (\u00B0C)");
        ui->plot->graph(graphIndex)->setData(mTimeVec, mTempFetVec);
        graphIndex++;
    }

    if (ui->showTempFetIndButton->isChecked()) {
        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph6"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Temp MOSFET 1 (\u00B0C)");
        ui->plot->graph(graphIndex)->setData(mTimeVec, mTempFet1Vec);
        graphIndex++;

        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph7"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Temp MOSFET 2 (\u00B0C)");
        ui->plot->graph(graphIndex)->setData(mTimeVec, mTempFet2Vec);
        graphIndex++;

        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph8"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Temp MOSFET 3 (\u00B0C)");
        ui->plot->graph(graphIndex)->setData(mTimeVec, mTempFet3Vec);
        graphIndex++;
    }

    if (ui->showTempMotorButton->isChecked()) {
        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph9"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Temp Motor (\u00B0C)");
        ui->plot->graph(graphIndex)->setData(mTimeVec, mTempMotorVec);
        graphIndex++;
    }

    if (ui->showDutyButton->isChecked()) {
        ui->plot->addGraph();
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph10"), lineWidth));
        ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " Duty cycle (%)");
        ui->plot->graph(graphIndex)->setData(mTimeVec, mDutyVec);
        graphIndex++;
    }

    ui->plot->addGraph(ui->plot->xAxis, ui->plot->yAxis2);
    ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph11"), lineWidth));
    ui->plot->graph(graphIndex)->setName(ui->compAEdit->text() + " ERPM");
    ui->plot->graph(graphIndex)->setData(mTimeVec, mRpmVec);
    graphIndex++;

    if (ui->compareButtons->isEnabled()) {
        Qt::PenStyle penStyle = Qt::DashDotLine;

        if (ui->showCPowerButton->isChecked()) {
            QString scaleStr;
            QVector<double> scaled = createScaledVector(mCPowerVec, 150.0, scaleStr);

            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph1"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Power (W)" + scaleStr);
            ui->plot->graph(graphIndex)->setData(mCTimeVec, scaled);
            graphIndex++;
        }

        if (ui->showCCurrentButton->isChecked()) {
            QString scaleStr;
            QVector<double> scaled = createScaledVector(mCCurrentMotorVec, 150.0, scaleStr);

            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph2"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Current motor (A)" + scaleStr);
            ui->plot->graph(graphIndex)->setData(mCTimeVec, scaled);
            graphIndex++;
        }

        if (ui->showCCurrentInButton->isChecked()) {
            QString scaleStr;
            QVector<double> scaled = createScaledVector(mCCurrentInVec, 150.0, scaleStr);

            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph3"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Current in (A)" + scaleStr);
            ui->plot->graph(graphIndex)->setData(mCTimeVec, scaled);
            graphIndex++;
        }

        if (ui->showCVoltageButton->isChecked()) {
            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph4"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Voltage in (V)");
            ui->plot->graph(graphIndex)->setData(mCTimeVec, mCVoltageVec);
            graphIndex++;
        }

        if (ui->showCTempFetButton->isChecked()) {
            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph5"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Temp MOSFET (\u00B0C)");
            ui->plot->graph(graphIndex)->setData(mCTimeVec, mCTempFetVec);
            graphIndex++;
        }

        if (ui->showCTempFetIndButton->isChecked()) {
            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph6"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Temp MOSFET 1 (\u00B0C)");
            ui->plot->graph(graphIndex)->setData(mCTimeVec, mCTempFet1Vec);
            graphIndex++;

            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph7"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Temp MOSFET 2 (\u00B0C)");
            ui->plot->graph(graphIndex)->setData(mCTimeVec, mCTempFet2Vec);
            graphIndex++;

            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph8"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Temp MOSFET 3 (\u00B0C)");
            ui->plot->graph(graphIndex)->setData(mCTimeVec, mCTempFet3Vec);
            graphIndex++;
        }

        if (ui->showCTempMotorButton->isChecked()) {
            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph9"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Temp Motor (\u00B0C)");
            ui->plot->graph(graphIndex)->setData(mCTimeVec, mCTempMotorVec);
            graphIndex++;
        }

        if (ui->showCDutyButton->isChecked()) {
            ui->plot->addGraph();
            ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph10"), lineWidth, penStyle));
            ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " Duty cycle (%)");
            ui->plot->graph(graphIndex)->setData(mCTimeVec, mCDutyVec);
            graphIndex++;
        }

        ui->plot->addGraph(ui->plot->xAxis, ui->plot->yAxis2);
        ui->plot->graph(graphIndex)->setPen(QPen(Utility::getAppQColor("plot_graph11"), lineWidth, penStyle));
        ui->plot->graph(graphIndex)->setName(ui->compBEdit->text() + " ERPM");
        ui->plot->graph(graphIndex)->setData(mCTimeVec, mCRpmVec);
        graphIndex++;
    }

    if (ui->autoscaleButton->isChecked()) {
        ui->plot->rescaleAxes();
    }

    ui->plot->replotWhenVisible();
}

void PageExperiments::victronGetCurrent()
{
#ifdef HAS_SERIALPORT
    if (mVictronPort->isOpen()) {
        QString cmd;
        cmd += ":78FED00D2\n";
        mVictronPort->write(cmd.toLocal8Bit().data());
    }
#endif
}

void PageExperiments::victronGetVoltage()
{
#ifdef HAS_SERIALPORT
    if (mVictronPort->isOpen()) {
        QString cmd;
        cmd += ":78DED00D4\n";
        mVictronPort->write(cmd.toLocal8Bit().data());
    }
#endif
}

void PageExperiments::on_rescaleButton_clicked()
{
    ui->plot->rescaleAxes();
    ui->plot->replotWhenVisible();
}

void PageExperiments::on_zoomHButton_toggled(bool checked)
{
    (void)checked;
    updateZoom();
}

void PageExperiments::on_zoomVButton_toggled(bool checked)
{
    (void)checked;
    updateZoom();
}

void PageExperiments::on_openButton_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this,
                                                    tr("Load CSV File"), "",
                                                    tr("CSV files (*.csv)"));

    if (!fileName.isEmpty()) {
        QFile file(fileName);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::critical(this, "Load CSV File",
                                  "Could not open\n" + fileName + "\nfor reading");
            return;
        }

        QTextStream stream(&file);

        resetSamples();

        while (!stream.atEnd()) {
            QString line = stream.readLine();
            QStringList tokens = line.split(";");

            if (tokens.size() == 9 || tokens.size() == 12) {
                mTimeVec.append(tokens.at(0).toDouble());
                mPowerVec.append(tokens.at(1).toDouble());
                mCurrentInVec.append(tokens.at(2).toDouble());
                mCurrentMotorVec.append(tokens.at(3).toDouble());
                mVoltageVec.append(tokens.at(4).toDouble());
                mRpmVec.append(tokens.at(5).toDouble());
                mTempFetVec.append(tokens.at(6).toDouble());
                mTempMotorVec.append(tokens.at(7).toDouble());
                mDutyVec.append(tokens.at(8).toDouble());

                if (tokens.size() == 12) {
                    mTempFet1Vec.append(tokens.at(9).toDouble());
                    mTempFet2Vec.append(tokens.at(10).toDouble());
                    mTempFet3Vec.append(tokens.at(11).toDouble());
                } else {
                    mTempFet1Vec.append(-1.0);
                    mTempFet2Vec.append(-1.0);
                    mTempFet3Vec.append(-1.0);
                }
            }
        }

        plotSamples(false);
        file.close();
    }
}

void PageExperiments::on_saveCsvButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save CSV"), "",
                                                    tr("CSV Files (*.csv)"));

    if (!fileName.isEmpty()) {
        if (!fileName.toLower().endsWith(".csv")) {
            fileName.append(".csv");
        }

        QFile file(fileName);
        if (!file.open(QIODevice::WriteOnly)) {
            QMessageBox::critical(this, "Save CSV File",
                                  "Could not open\n" + fileName + "\nfor writing");
            return;
        }

        QTextStream stream(&file);

        for (int i = 0;i < mTimeVec.size();i++) {
            stream << mTimeVec.at(i) << ";";
            stream << mPowerVec.at(i) << ";";
            stream << mCurrentInVec.at(i) << ";";
            stream << mCurrentMotorVec.at(i) << ";";
            stream << mVoltageVec.at(i) << ";";
            stream << mRpmVec.at(i) << ";";
            stream << mTempFetVec.at(i) << ";";
            stream << mTempMotorVec.at(i) << ";";
            stream << mDutyVec.at(i) << ";";
            stream << mTempFet1Vec.at(i) << ";";
            stream << mTempFet2Vec.at(i) << ";";
            stream << mTempFet3Vec.at(i);

            if (i < (mTimeVec.size() - 1)) {
                stream << "\n";
            }
        }

        file.close();
    }
}

void PageExperiments::on_savePdfButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save PDF"), "",
                                                    tr("PDF Files (*.pdf)"));

    if (!fileName.isEmpty()) {
        if (!fileName.toLower().endsWith(".pdf")) {
            fileName.append(".pdf");
        }

        QString title = ui->titleEdit->text();

        if (!title.isEmpty()) {
            auto element = new QCPTextElement(ui->plot,
                                              title,
                                              QFont("sans", 12, QFont::Bold));
            element->setTextColor(Utility::getAppQColor("lightText"));

            ui->plot->plotLayout()->insertRow(0);
            ui->plot->plotLayout()->addElement(0, 0,element);
        }

        plotSamples(true);

        ui->plot->savePdf(fileName,
                          ui->saveWidthBox->value(),
                          ui->saveHeightBox->value());

        if (!title.isEmpty()) {
            delete ui->plot->plotLayout()->element(0, 0);
            ui->plot->plotLayout()->simplify();
        }

        plotSamples(false);
    }
}

void PageExperiments::on_savePngButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save Image"), "",
                                                    tr("PNG Files (*.png)"));

    if (!fileName.isEmpty()) {
        if (!fileName.toLower().endsWith(".png")) {
            fileName.append(".png");
        }

        QString title = ui->titleEdit->text();

        if (!title.isEmpty()) {
            auto element = new QCPTextElement(ui->plot,
                                              title,
                                              QFont("sans", 12, QFont::Bold));
            element->setTextColor(Utility::getAppQColor("lightText"));

            ui->plot->plotLayout()->insertRow(0);
            ui->plot->plotLayout()->addElement(0, 0, element);
        }

        plotSamples(true);

        ui->plot->savePng(fileName,
                          ui->saveWidthBox->value(),
                          ui->saveHeightBox->value());

        if (!title.isEmpty()) {
            delete ui->plot->plotLayout()->element(0, 0);
            ui->plot->plotLayout()->simplify();
        }

        plotSamples(false);
    }
}

void PageExperiments::on_victronRefreshButton_clicked()
{
#ifdef HAS_SERIALPORT
    ui->victronPortBox->clear();

    QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    foreach(const QSerialPortInfo &port, ports) {
        ui->victronPortBox->addItem(port.portName(), port.systemLocation());
    }

    ui->victronPortBox->setCurrentIndex(0);
#endif
}

void PageExperiments::on_victronConnectButton_clicked()
{
#ifdef HAS_SERIALPORT
    if(mVictronPort->isOpen()) {
        mVictronPort->close();
    }

    mVictronPort->setPortName(ui->victronPortBox->currentData().toString());
    mVictronPort->open(QIODevice::ReadWrite);

    if(mVictronPort->isOpen()) {
        mVictronPort->setBaudRate(19200);
        mVictronPort->setDataBits(QSerialPort::Data8);
        mVictronPort->setParity(QSerialPort::NoParity);
        mVictronPort->setStopBits(QSerialPort::OneStop);
        mVictronPort->setFlowControl(QSerialPort::NoFlowControl);
    }
#endif
}

void PageExperiments::on_victronDisconnectButton_clicked()
{
#ifdef HAS_SERIALPORT
    mVictronPort->close();
#endif
}

void PageExperiments::victronDataAvailable()
{
#ifdef HAS_SERIALPORT
    while (mVictronPort->bytesAvailable() > 0) {
        for (char c: mVictronPort->readAll()) {
            mVictronData.append(c);

            if (mVictronData.at(mVictronData.size() - 1) == '\n') {
                if (mVictronData.startsWith(':')) {
                    QString data(mVictronData);

                    // Example
                    // :7001000C80076

                    // Check checksum
                    quint8 sum = 7;
                    for (int i = 2;i < data.size();i += 2) {
                        sum += data.mid(i, 2).toInt(0, 16);
                    }

                    if (sum == 0x55) {
                        int cmd = data.mid(2, 2).toInt(0, 16) + data.mid(4, 2).toInt(0, 16) * 256;
                        double val = (double)((qint16)((data.mid(8, 2).toInt(0, 16)) | ((quint16)(data.mid(10, 2).toInt(0, 16)) << 8)));

                        switch (cmd) {
                        case 60813: {
                            mVictronVoltage = val / 100.0;
                            ui->extVoltageLabel->setText(readoutText(mVictronVoltage, "V"));
                        } break;

                        case 60815: {
                            mVictronCurrent = -val / 10.0;
                            ui->extCurrentLabel->setText(readoutText(mVictronCurrent, "A"));
                        } break;

                        default:
                            break;
                        }
                    }
                }

                mVictronData.clear();
            }
        }
    }
#endif
}

void PageExperiments::on_openCompButton_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this,
                                                    tr("Load Comparison CSV File"), "",
                                                    tr("CSV files (*.csv)"));

    if (!fileName.isEmpty()) {
        QFile file(fileName);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::critical(this, "Load Comparison CSV File",
                                  "Could not open\n" + fileName + "\nfor reading");
            return;
        }

        QTextStream stream(&file);

        resetCompareSamples();

        while (!stream.atEnd()) {
            QString line = stream.readLine();
            QStringList tokens = line.split(";");

            if (tokens.size() == 9 || tokens.size() == 12) {
                mCTimeVec.append(tokens.at(0).toDouble());
                mCPowerVec.append(tokens.at(1).toDouble());
                mCCurrentInVec.append(tokens.at(2).toDouble());
                mCCurrentMotorVec.append(tokens.at(3).toDouble());
                mCVoltageVec.append(tokens.at(4).toDouble());
                mCRpmVec.append(tokens.at(5).toDouble());
                mCTempFetVec.append(tokens.at(6).toDouble());
                mCTempMotorVec.append(tokens.at(7).toDouble());
                mCDutyVec.append(tokens.at(8).toDouble());

                if (tokens.size() == 12) {
                    mCTempFet1Vec.append(tokens.at(9).toDouble());
                    mCTempFet2Vec.append(tokens.at(10).toDouble());
                    mCTempFet3Vec.append(tokens.at(11).toDouble());
                } else {
                    mCTempFet1Vec.append(-1.0);
                    mCTempFet2Vec.append(-1.0);
                    mCTempFet3Vec.append(-1.0);
                }
            }
        }

        ui->compareButtons->setEnabled(true);
        ui->compCloseButton->setEnabled(true);
        plotSamples(false);
        file.close();
    }
}

void PageExperiments::on_compCloseButton_clicked()
{
    ui->compareButtons->setEnabled(false);
    ui->compCloseButton->setEnabled(false);
    resetCompareSamples();
    plotSamples(false);
}
