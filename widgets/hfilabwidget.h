// SPDX-License-Identifier: GPL-3.0-or-later
// HFI Saturation calibration on the FOC page.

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

class HfiLabWidget : public QGroupBox
{
    Q_OBJECT
public:
    explicit HfiLabWidget(QWidget *parent = nullptr);

    void setVesc(VescInterface *vesc);
    void reloadParams();

private slots:
    void calibrate();
    void finished(HFI_SAT_STATUS status);
    void failed(int op, QString reason);
    void updateUi();
    void updateProfile();

private:
    VescInterface *mVesc;
    HfiLabRunner *mRunner;
    QLabel *mMethod;
    QLabel *mPolarity;
    QLabel *mCurrent;
    QLabel *mCoeffA;
    QLabel *mCoeffB;
    QLabel *mNoteLabel;
    QLabel *mStatusLabel;
    QLabel *mResultLabel;
    QProgressBar *mProgress;
    QPushButton *mCalibrateButton;
    QPushButton *mStopButton;
    QTimer mElapsedTimer;
    QElapsedTimer mElapsed;

    void checkStopped();
    void setStatus(const QString &text, const QString &color = QString());

};

#endif // HFILABWIDGET_H
