#ifndef BOARDSETUPWINDOW_H
#define BOARDSETUPWINDOW_H

#include <QMainWindow>
#include <QLabel>
#include <QFrame>
#include <QProgressBar>
#include <QTimer>
#include <QElapsedTimer>
#include <QSettings>
#include "vescinterface.h"
#include "mobile/fwhelper.h"

namespace Ui {
class BoardSetupWindow;
}

class BoardSetupWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit BoardSetupWindow(QWidget *parent = nullptr);
    ~BoardSetupWindow();

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void timerSlot();
    void showStatusInfo(QString info, bool isGood);
    void showMessageDialog(const QString &title, const QString &msg, bool isGood, bool richText);
    void fwUploadStatus(const QString &status, double progress, bool isOngoing);
    void fwArchiveDlProgress(QString msg, double prog);

    void on_refreshButton_clicked();
    void on_motorFileButton_clicked();
    void on_appFileButton_clicked();
    void on_reportButton_clicked();
    void on_downloadButton_clicked();
    void on_motorsBox_toggled(bool checked);
    void on_inputBox_toggled(bool checked);
    void on_tolSlider_valueChanged(int value);
    void on_dirBox_currentIndexChanged(int index);
    void on_scanButton_clicked();
    void on_startButton_clicked();
    void on_stopButton_clicked();
    void on_toolButton_clicked();

private:
    // The connected device (canId -1) or one on the CAN-bus, with its row in the board list
    struct Device {
        int canId;
        FW_RX_PARAMS fw;
        int motor; // Number of the motor, 0 when it is not a motor controller
        bool mcu; // False for the second motor of a dual controller, which shares firmware and app configuration
        QVector<double> mcSet; // Values of the last motor and app configuration written, for the verification
        QVector<double> appSet;
        QLabel *led;
        QLabel *name;
        QLabel *info;
    };

    struct Step {
        QFrame *frame;
        QLabel *mark;
        QLabel *status;
        QProgressBar *bar;
    };

    Ui::BoardSetupWindow *ui;

    QSettings mSettings;
    VescInterface *mVesc;
    FwHelper mFwHelper;
    QTimer *mTimer;
    QLabel *mStatusLabel;
    int mStatusInfoTime;

    ConfigParams *mMcTarget;
    ConfigParams *mAppTarget;
    QString mMotorPath;
    QString mAppPath;

    QVector<Step> mSteps;
    QVector<Device> mDevs;
    int mStep;
    bool mRunning;
    bool mStop;
    QString mFailure;
    QStringList mLog;
    QElapsedTimer mRunTime;

    void loadSettings();
    void saveSettings();
    void loadMotorFile(QString path);
    void loadAppFile(QString path);
    void updateSummary();
    void updateSteps();
    bool updatePack();
    bool downloadPack();
    void setLocked(bool locked);
    void setLed(QLabel *led, const QString &state);
    void setResult(const QString &text, bool ok, bool failed);
    void log(const QString &text, bool bad = false);
    void stepStatus(const QString &text);
    bool fail(const QString &reason);
    void writeReport(bool ok);

    void run(bool scanOnly);
    bool stepConnect();
    bool stepScan();
    bool stepFirmware();
    bool stepMotorConf();
    bool stepDetect();
    bool stepDirection();
    bool stepInput();
    bool stepVerify();

    bool connectPort();
    bool waitFw(int timeoutMs);
    bool selectDevice(int canId);
    void clearDevices();
    bool scanBoard();
    bool checkFw();
    bool upToDate(const FW_RX_PARAMS &fw);
    QString packFw(const FW_RX_PARAMS &fw);
    QString firmwareFile(const FW_RX_PARAMS &fw);
    bool upload(const QString &path, bool bootloader, bool lzo, bool disconnect);
    bool updateDevice(Device &d, const QString &file);
    bool readConf(const Device &d, bool motor);
    bool writeConf(const Device &d, bool motor);
    bool readTacho(const Device &d, int &tacho);
    bool spinByHand(QVector<bool> &invert);

};

#endif // BOARDSETUPWINDOW_H
