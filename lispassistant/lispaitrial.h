/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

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

#ifndef LISPAITRIAL_H
#define LISPAITRIAL_H

#include <QObject>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QColor>
#include <QImage>
#include <QMutex>
#include <QThread>
#include <QTimer>
#include <atomic>

// Runs LispBM code for a few seconds in a runtime of the Virtual VESC of its own, with signals that change over
// time, and records what the code does. That finds errors that only show when the code runs, without a motor.
class LispAiTrial : public QObject
{
    Q_OBJECT

public:
    struct Result {
        // Time, name, ID or -1, value and text of each output of the code
        QJsonArray events;
        QStringList prints;
        // The errors as LispBM prints them
        QStringList errors;
        // The code called something that the simulation does not have, so errors can come from that
        bool incomplete = false;
        // The code reads a throttle, and drives with a lot of current when that is released in the default scenario
        bool drivesAtRest = false;
        bool ran = false;
        // What the code had drawn on the display when the trial ended, which is null when it drew nothing
        QImage screen;
    };

    explicit LispAiTrial(QObject *parent = nullptr);
    ~LispAiTrial();

    static bool isAvailable();
    // The throttle goes up and down, the vehicle starts and stops and frames with the CAN IDs in the code arrive
    static QJsonObject defaultScenario(const QString &code, const QString &taskId = QString());

    // What ran without errors, but is not right on a motor controller, such as 50 as a relative current
    // or not what the task is about, such as a throttle that never drives in the default scenario.
    static QStringList problems(const Result &r, const QString &taskId = QString());

    // The scenario has seconds, signals as points of time and value for each name, and frames. It can also have wheel,
    // the circumference in m of the wheel with the speed sensor, and screens, a list of a time and a file name each,
    // to save what the code has drawn on the display until then as an image.
    // Imports come with the code as in an upload, so libraries and fonts among the packages are there. With an
    // import that is not found there is no trial.
    bool start(const QString &code, const QJsonObject &scenario);
    void stop();

signals:
    void finished(LispAiTrial::Result result);

private:
    QThread *mThread = nullptr;
    QTimer mTimer;
    QElapsedTimer mTime;
    QByteArray mCode;
    bool mReadsThrottle = false;
    QJsonObject mScenario;
    QVector<double> mNextFrame;
    Result mResult;
    QMutex mLock; // For the result, the EEPROM and the time, which the thread of LispBM uses
    QHash<int, quint32> mEeprom;
    std::atomic<bool> mKeep{false};
    // The wheel speed sensor: until when the wheel was turned, how far since the last pulse, and the last pulse
    double mWheelTime = 0.0;
    double mWheelTurn = 0.0;
    double mWheelPulse = 0.0;
    double mWheelPeriod = 0.0;
    // What the code has drawn on the display, which is as large as what was drawn, the color that the code cleared
    // it with, and how many of the screens of the scenario are saved
    QImage mScreen;
    QColor mScreenColor;
    int mScreensSaved = 0;

    void step();
    double signal(const QString &name, double t, double def) const;
    double wheel(bool age);
    void record(const QString &what, int id, double value, const QString &text = QString());
    void saveScreens(double time);
    void end();

    static void hostPrint(void *host, const char *str);
    static void hostSend(void *host, const char *what, int id, int arg, const uint8_t *data, int len);
    static double hostGet(void *host, const char *what, int id);
    static void hostSet(void *host, const char *what, int id, double value);
    static bool hostConf(void *host, const char *name, double *value, bool set, bool def);
    static bool hostEeprom(void *host, int addr, uint32_t *value, bool store);
    static void hostDisplay(void *host, int x, int y, int w, int h, const uint32_t *rgb, uint32_t color);
};

#endif // LISPAITRIAL_H
