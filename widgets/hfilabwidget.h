// SPDX-License-Identifier: GPL-3.0-or-later
// HFI Lab firmware: calibration and bench tests on the FOC HFI page.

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

/*
 * The calibration and the bench tests of the HFI Saturation sensor mode, on the HFI tab of the FOC
 * page. It is only shown while the motor configuration is the one of the HFI Lab firmware.
 */
class HfiLabWidget : public QGroupBox
{
    Q_OBJECT
public:
    explicit HfiLabWidget(QWidget *parent = nullptr);

    void setVesc(VescInterface *vesc);
    void reloadParams();

private slots:
    void startClicked(int op);
    void statusRead(HFI_SAT_STATUS status);
    void finished(HFI_SAT_STATUS status);
    void failed(int op, QString reason);
    void updateUi();
    void updateProfile();

private:
    VescInterface *mVesc;
    HfiLabRunner *mRunner;
    QLabel *mProfileLabel;
    QLabel *mNoteLabel;
    QLabel *mStatusLabel;
    QLabel *mResultLabel;
    QProgressBar *mProgress;
    QPushButton *mCalibrateButton;
    QPushButton *mScanButton;
    QPushButton *mForwardButton;
    QPushButton *mBackwardButton;
    QPushButton *mStatusButton;
    QPushButton *mStopButton;
    QTimer mElapsedTimer;
    QElapsedTimer mElapsed;

    bool confirm(int op);
    void setStatus(const QString &text, const QString &color = QString());
    void showResult(const HFI_SAT_STATUS &status);

};

#endif // HFILABWIDGET_H
