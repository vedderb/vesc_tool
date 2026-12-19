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

#ifndef SATDETECTWIDGET_H
#define SATDETECTWIDGET_H

#include <QGroupBox>
#include <QElapsedTimer>
#include <QTimer>
#include "satdetect.h"

class QLabel;
class QProgressBar;
class QPushButton;
class VescInterface;

// HFI Saturation or flux observer detection on the FOC page. It stays in place without a connection
// and with firmware that does not have the detection, and starting it then says why it cannot run.
class SatDetectWidget : public QGroupBox
{
    Q_OBJECT
public:
    explicit SatDetectWidget(QWidget *parent = nullptr);

    void setVesc(VescInterface *vesc, SatDetectRunner *runner, SatDetect::Op operation = SatDetect::OpCalibrate);
    void reloadParams();

private slots:
    void calibrate();
    void finished(HFI_SAT_STATUS status);
    void failed(int op, QString reason);
    void updateUi();

private:
    VescInterface *mVesc;
    SatDetectRunner *mRunner;
    SatDetect::Op mOperation;
    QLabel *mNoteLabel;
    QLabel *mStatusLabel;
    QLabel *mResultLabel;
    QProgressBar *mProgress;
    QPushButton *mCalibrateButton;
    QPushButton *mStopButton;
    QTimer mElapsedTimer;
    QElapsedTimer mElapsed;

    bool owner() const;
    bool sensorOk() const;
    void checkStopped();
    void setStatus(const QString &text, const QString &color = QString());

};

#endif // SATDETECTWIDGET_H
