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

#ifndef HFILAB_H
#define HFILAB_H

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QTimer>
#include "datatypes.h"

class ConfigParams;
class Commands;

// One reply of the HFI firmware to COMM_HFI_SAT
struct HFI_SAT_STATUS {
    int op = 0;
    int state = 0;
    int result = 0;
    int profileMode = 0;
    bool invert = false;
    int fault = 0;
    double a = 0.0;
    double b = 0.0;
    double current = 0.0; // A, normalization of a and b
    double angle = 0.0; // Electrical degrees
    double peak = 0.0; // A
    double snr = 0.0;
    double saliency = 0.0;
};

/*
 * Additions of the HFI firmwares to firmware 8.00: the HFI Saturation sensor mode, the saturated flux
 * observer and their parameters in the motor configuration. The additions are made to the loaded stock
 * configuration when such a firmware is connected and taken away again afterwards, so that there is
 * no second copy of the configuration XML and nothing changes for other firmwares.
 */
namespace HfiLab {

const int fwMajor = 8;
const int fwMinor = 0;
// The settings and on-board calibration
const char * const fwName = "HFI Lab 2";
// The same settings without calibration. The profile is entered by hand.
const char * const satFwName = "HFI Sat";

// Motor configuration signatures of the stock firmware 8.00 and with the additions. The firmware
// has the second one as MCCONF_SIGNATURE.
const quint32 stockSignature = 319406124;
const quint32 signature = 780602785;

// The added enum entries go after the stock ones, so these are their indices
const int sensorMode = 10; // HFI Saturation in foc_sensor_mode
const int fluxObserver = 7; // Saturated flux in foc_observer_type

// The request is the command, the three characters HFI, the protocol version and the operation.
// The reply starts with the same and has the same operation.
const int protocolVersion = 1;
const int replyLength = 44;

// The numbers are fixed by the protocol. 2 to 4 are retired.
enum Op {
    OpStatus = 0,
    OpCalibrate = 1,
    OpStop = 5,
    OpFlux = 6
};

enum State {
    StateIdle = 0,
    StateBusy,
    StateSuccess,
    StateFailed
};

enum Result {
    ResultOk = 0,
    ResultAborted,
    ResultWeak,
    ResultMotion,
    ResultAmbiguous,
    ResultFit,
    ResultUnsupported,
    ResultConfig,
    ResultNotIdle,
    ResultTiming,
    ResultLimit,
    ResultFault,
    ResultTimeout,
    ResultNoProfile
};

// Values of foc_hfi_sat_mode
enum ProfileMode {
    ProfileNone = 0,
    ProfileAxis,
    ProfileRotating,
    ProfileCurvature,
    ProfileSlots,
    ProfileEcho,
    ProfileAxisSix
};

const int profileModeMax = ProfileAxisSix;

// Signed 16-bit tenths of an amp. The controller selects the reference.
const double currentMax = 32767 / 10.0;

// Below this Carrier Scale tracking may fail
const double lowCarrierScale = 0.30;

// Milliseconds to wait for a reply, including a possible second alignment.
const int timeoutStatus = 2000;
const int timeoutCalibrate = 30000;
const int timeoutFlux = 10000;
const int timeoutStop = 3000;

// Milliseconds before the status is read after an operation ended here without the controller
const int statusReadDelay = 500;

// The firmware aborts a powered operation when these stop arriving
const int aliveInterval = 100;

// The firmware has the settings that are added here
bool fwMatches(const FW_RX_PARAMS &params);
// It also answers COMM_HFI_SAT
bool fwHasCalibration(const FW_RX_PARAMS &params);

QStringList paramNames();
bool hasOverlay(ConfigParams *mcConfig);
bool referenceFits(ConfigParams *mcConfig);
void describeProfile(ConfigParams *mcConfig);
bool applyOverlay(ConfigParams *mcConfig, bool calibration);
bool removeOverlay(ConfigParams *mcConfig);

bool opValid(int op);
QByteArray request(int op);
bool parseReply(const QByteArray &packet, HFI_SAT_STATUS *status, QString *error = nullptr);
bool profileValid(const HFI_SAT_STATUS &status);
bool applyProfile(ConfigParams *mcConfig, const HFI_SAT_STATUS &status);

// The observer test reuses the eight float slots in the original reply.
struct FluxResult {
    explicit FluxResult(const HFI_SAT_STATUS &status);
    bool valid() const;
    bool apply(ConfigParams *mcConfig) const;

    double lqPercent, drop, deadUs, resistance;
    bool measured;
};

QString opName(int op);
QString stateName(int state);
QString resultName(int result);
// What to tell when a calibration failed
QString failureText(const HFI_SAT_STATUS &status, ConfigParams *mcConfig);
QString profileModeName(int mode);
int opTimeout(int op);

}

/*
 * Runs one operation at a time. The operations that power the motor get one request, which is never
 * repeated, and COMM_ALIVE every 100 ms until their one reply arrives, they are stopped or time out,
 * or the firmware is no longer connected. Replies that were not asked for are ignored.
 */
class HfiLabRunner : public QObject
{
    Q_OBJECT
public:
    enum Phase {
        Idle = 0,
        Reading,
        Running,
        Stopping
    };

    explicit HfiLabRunner(Commands *commands, QObject *parent = nullptr);

    Phase phase() const;
    int op() const;
    int started() const;
    const QObject *owner() const;
    bool controllerBusy() const;

    bool readStatus();
    bool start(int op, const QObject *owner = nullptr);
    void stop();

signals:
    void phaseChanged();
    // The reply to a status read, or to a stop when nothing was running here
    void statusRead(HFI_SAT_STATUS status);
    // The reply that ends a calibration, which can be a failure
    void finished(HFI_SAT_STATUS status);
    // The operation ended without a valid reply
    void failed(int op, QString reason);
    void ignored(QString reason);

private slots:
    void packetReceived(QByteArray packet);
    void timeout();
    void activeChanged(bool active);

private:
    Commands *mCommands;
    QTimer mAliveTimer;
    QTimer mTimeoutTimer;
    Phase mPhase;
    int mOp;
    int mStarted;
    const QObject *mOwner;
    bool mControllerBusy;
    bool mNoReply;

    void setPhase(Phase phase, int op);
    void fail(const QString &reason);

};

#endif // HFILAB_H
