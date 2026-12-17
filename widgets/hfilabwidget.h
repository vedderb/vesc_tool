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

#ifndef HFILABWIDGET_H
#define HFILABWIDGET_H

#include <QGroupBox>
#include <QElapsedTimer>
#include <QTimer>
#include "hfilab.h"

class QLabel;
class QProgressBar;
class QPushButton;
class VescInterface;

// HFI Saturation or flux observer calibration on the FOC page
class HfiLabWidget : public QGroupBox
{
    Q_OBJECT
public:
    explicit HfiLabWidget(QWidget *parent = nullptr);

    void setVesc(VescInterface *vesc, HfiLabRunner *runner, HfiLab::Op operation = HfiLab::OpCalibrate);
    void reloadParams();

private slots:
    void calibrate();
    void finished(HFI_SAT_STATUS status);
    void failed(int op, QString reason);
    void updateUi();

private:
    VescInterface *mVesc;
    HfiLabRunner *mRunner;
    HfiLab::Op mOperation;
    QLabel *mNoteLabel;
    QLabel *mStatusLabel;
    QLabel *mResultLabel;
    QProgressBar *mProgress;
    QPushButton *mCalibrateButton;
    QPushButton *mStopButton;
    QTimer mElapsedTimer;
    QElapsedTimer mElapsed;

    bool owner() const;
    void checkStopped();
    void setStatus(const QString &text, const QString &color = QString());

};

#endif // HFILABWIDGET_H
