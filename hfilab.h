// SPDX-License-Identifier: GPL-3.0-or-later
// HFI Lab firmware: additions to the motor configuration and the COMM_HFI_SAT protocol.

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

// One reply of the HFI Lab firmware to COMM_HFI_SAT
struct HFI_SAT_STATUS {
    int op = 0;
    int state = 0;
    int result = 0;
    int profileMode = 0;
    bool invert = false;
    int hall = 0;
    int fault = 0;
    double a = 0.0;
    double b = 0.0;
    double current = 0.0; // A, normalization of a and b
    double angle = 0.0; // Electrical degrees
    double peak = 0.0; // A
    double snr = 0.0;
    double saliency = 0.0;
    double travel = 0.0; // Electrical degrees
};

Q_DECLARE_METATYPE(HFI_SAT_STATUS)

/*
 * Additions to firmware 8.00. The second revision includes the saturated flux observer and
 * one extra byte in the motor configuration. The additions are made to the
 * loaded stock configuration when that firmware is connected and taken away again afterwards, so
 * that there is no second copy of the configuration XML and nothing changes for other firmwares.
 */
namespace HfiLab {

const int fwMajor = 8;
const int fwMinor = 0;
const char * const fwName = "HFI Lab";
const char * const fluxFwName = "HFI Lab 2";

// Motor configuration signatures of the stock firmware 8.00 and with the additions. The firmware
// has the second one as MCCONF_SIGNATURE.
const quint32 stockSignature = 471314414;
const quint32 signature = 2629101766;
const quint32 fluxSignature = 18482858;
const int fluxObserver = 7;

// Index of HFI Saturation in foc_sensor_mode
const int sensorMode = 10;

// The request is the command, the three characters HFI, the protocol version and the operation.
// The reply starts with the same and has the same operation.
const int protocolVersion = 1;
const int replyLength = 44;

enum Op {
    OpStatus = 0,
    OpCalibrate,
    OpScan,
    OpForward,
    OpBackward,
    OpStop,
    OpFlux
};

enum State {
    StateIdle = 0,
    StateBusy,
    StateSuccess,
    StateFailed
};

const int resultOk = 0;
const int resultMax = 13;
const int profileModeMax = 6;

// Signed 16-bit tenths of an amp. The controller selects the reference.
const double currentMax = 32767 / 10.0;

// Milliseconds to wait for a reply, including a possible second alignment.
const int timeoutStatus = 2000;
const int timeoutCalibrate = 15000;
const int timeoutScan = 10000;
const int timeoutMove = 10000;
const int timeoutStop = 3000;

// The firmware aborts a powered operation when these stop arriving
const int aliveInterval = 100;

bool fwMatches(const FW_RX_PARAMS &params);

QStringList paramNames();
bool hasOverlay(ConfigParams *mcConfig);
bool referenceFits(ConfigParams *mcConfig);
void describeProfile(ConfigParams *mcConfig);
bool applyOverlay(ConfigParams *mcConfig, bool flux = false);
bool removeOverlay(ConfigParams *mcConfig);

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
    bool controllerBusy() const;

    bool readStatus();
    bool start(int op);
    void stop();

signals:
    void phaseChanged();
    // The reply to a status read, or to a stop when nothing was running here
    void statusRead(HFI_SAT_STATUS status);
    // The reply that ends a calibration, scan or move, which can be a failure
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
    bool mControllerBusy;

    void setPhase(Phase phase, int op);
    void fail(const QString &reason);

};

#endif // HFILAB_H
