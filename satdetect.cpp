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

#include "satdetect.h"
#include "commands.h"
#include "configparams.h"
#include "vbytearray.h"
#include <QDebug>
#include <cmath>

namespace {

const char * const sensorModeParam = "foc_sensor_mode";

// Entries that the flux observer calibration selects
const int satCompLambdaFactor = 3; // Lambda and Factor
const int ccDecouplingCrossBemf = 3; // Cross coupling and back-EMF

// foc_flux_lq in percent of the detected Lq
const int fluxLqMin = 35;
const int fluxLqMax = 255;

// Limits of a flux observer measurement
const double fluxDropMax = 0.95;
const double fluxDeadTimeMaxUs = 2.0;
const double fluxResistanceMax = 1000.0;
// The firmware checks a third DC level before accepting a reduction larger than 4:1.
const double fluxResistanceRatioMin = 0.125;
const double fluxResistanceRatioMax = 1.25;

}

namespace SatDetect {

bool hasSettings(ConfigParams *mcConfig)
{
    return mcConfig->hasParam("foc_hfi_sat_current");
}

bool hasProfile(ConfigParams *mcConfig)
{
    return hasSettings(mcConfig) && mcConfig->getParamDouble("foc_hfi_sat_current") > 0.0;
}

// The reference is part of the profile. The controller also checks ADC
// resolution and limits the probe separately from the commanded torque.
bool referenceFits(ConfigParams *mcConfig)
{
    const double current = mcConfig->getParamDouble("foc_hfi_sat_current");
    return current >= 0.1 && current <= currentMax &&
            float(current) <= float(mcConfig->getParamDouble("l_abs_current_max"));
}

// The calibration under load covers the motor current limits. The controller
// continues the profile for a quarter of the load current above it.
bool loadCovered(ConfigParams *mcConfig)
{
    const double load = mcConfig->getParamDouble("foc_hfi_sat_load");
    if (load <= 0.0) {
        return true;
    }

    double limit = qMin(mcConfig->getParamDouble("l_current_max") * mcConfig->getParamDouble("l_current_max_scale"),
                        -mcConfig->getParamDouble("l_current_min") * mcConfig->getParamDouble("l_current_min_scale"));
    limit = qMin(limit, mcConfig->getParamDouble("l_abs_current_max"));
    // The controller rounds the load current down to 0.1 A
    return limit <= load + 0.1;
}

bool opValid(int op)
{
    return op == OpStatus || op == OpCalibrate || op == OpStop || op == OpFlux;
}

bool answersStatus(const HFI_SAT_STATUS &status)
{
    return status.op == OpStatus && (status.state == StateIdle || status.state == StateBusy);
}

QByteArray request(int op)
{
    VByteArray vb;
    vb.vbAppendUint8(COMM_HFI_SAT);
    vb.vbAppendUint8('H');
    vb.vbAppendUint8('F');
    vb.vbAppendUint8('I');
    vb.vbAppendUint8(protocolVersion);
    vb.vbAppendUint8(op);
    return QByteArray(vb);
}

/**
 * @brief parseReply
 * Decode a reply, which is the whole packet with the command first.
 *
 * @return
 * true if every field has a value that the protocol allows and they fit together. Only then is
 * status written.
 */
bool parseReply(const QByteArray &packet, HFI_SAT_STATUS *status, QString *error)
{
    auto fail = [error](const QString &text) {
        if (error) {
            *error = text;
        }
        return false;
    };

    if (packet.size() != replyLength) {
        return fail(QObject::tr("%1 bytes instead of %2").arg(packet.size()).arg(replyLength));
    }

    VByteArray vb(packet);
    if (vb.vbPopFrontUint8() != COMM_HFI_SAT || vb.vbPopFrontUint8() != 'H' ||
            vb.vbPopFrontUint8() != 'F' || vb.vbPopFrontUint8() != 'I') {
        return fail(QObject::tr("wrong header"));
    }

    int version = vb.vbPopFrontUint8();
    if (version != protocolVersion) {
        return fail(QObject::tr("protocol version %1 instead of %2").arg(version).arg(protocolVersion));
    }

    HFI_SAT_STATUS st;
    st.op = vb.vbPopFrontUint8();
    st.state = vb.vbPopFrontUint8();
    st.result = vb.vbPopFrontUint8();
    int profile = vb.vbPopFrontUint8();
    st.profile = profile;
    int invert = vb.vbPopFrontUint8();
    st.invert = invert;
    vb.vbPopFrontUint8(); // Hall state, not used
    st.fault = vb.vbPopFrontUint8();

    double spare = 0.0;
    double *values[12] = {&st.a, &st.b, &st.current, &st.angle, &st.peak, &st.snr, &st.saliency, &st.bias,
                          &st.cross[0], &st.cross[1], &st.slot, &spare};
    for (double *value: values) {
        *value = vb.vbPopFrontDouble32Auto();
        if (!std::isfinite(*value)) {
            return fail(QObject::tr("a number that is not finite"));
        }
    }

    if (!opValid(st.op)) {
        return fail(QObject::tr("unknown operation %1").arg(st.op));
    }

    if (st.state > StateFailed) {
        return fail(QObject::tr("unknown state %1").arg(st.state));
    }

    if (st.result > ResultNoProfile) {
        return fail(QObject::tr("unknown result %1").arg(st.result));
    }

    if (profile > 1) {
        return fail(QObject::tr("profile is %1").arg(profile));
    }

    if (invert > 1) {
        return fail(QObject::tr("invert is %1").arg(invert));
    }

    if (st.state == StateSuccess && st.result != ResultOk) {
        return fail(QObject::tr("success with result %1").arg(resultName(st.result)));
    }

    if (st.state == StateFailed && st.result == ResultOk) {
        return fail(QObject::tr("failure without a reason"));
    }

    // Calibrations answer once, when they have ended
    bool powered = st.op == OpCalibrate || st.op == OpFlux;
    if (powered && st.state != StateSuccess && st.state != StateFailed) {
        return fail(QObject::tr("%1 reported as %2").arg(opName(st.op), stateName(st.state)));
    }

    if (st.op == OpCalibrate && st.state == StateSuccess && !profileValid(st)) {
        return fail(QObject::tr("successful detection without a valid profile"));
    }

    if (st.op == OpFlux && st.state == StateSuccess &&
            (st.fault || st.profile || st.current <= 0.0 || st.peak <= 0.0 ||
             (st.saliency != 0.0 && st.saliency != 1.0) || !FluxResult(st).valid())) {
        return fail(QObject::tr("invalid flux observer measurement"));
    }

    *status = st;
    return true;
}

// The currents are stored in steps of 0.1 A and a reference of 0 means that there is no profile.
// The angles are stored in whole degrees, and the d currents are set in whole percent. A floor of
// the whole load current would leave no q current, the firmware takes up to 95 %.
bool profileValid(const HFI_SAT_STATUS &status)
{
    auto amps = [](double current) {
        return std::isfinite(current) && std::round(current * 10.0) >= 1.0 &&
                std::round(current * 10.0) <= currentMax * 10.0;
    };

    bool ok = status.profile && amps(status.current) && amps(status.a) &&
            std::isfinite(status.bias) && status.bias >= 0.0 && std::round(status.bias) <= 100.0 &&
            status.b >= 0.0 && std::round(status.b) <= 95.0;
    for (double cross: status.cross) {
        ok = ok && std::isfinite(cross) && std::fabs(cross) <= 300.0;
    }
    return ok && std::isfinite(status.slot) && std::fabs(status.slot) <= 50.0;
}

/**
 * @brief returnedHundredth
 * The controller keeps a hundredth as a float and cuts off what is below a hundredth when it sends
 * the value back. Some hundredths come back one lower, and the next one can do the same.
 *
 * @return
 * The nearest hundredth at or below the value in size that the controller returns as it was sent.
 */
static double returnedHundredth(double value)
{
    int n = int(std::round(value * 100.0));
    for (;;) {
        float kept = float(n) / 100.0f;
        float sent = kept * 100.0f;
        if (int(sent) == n) {
            return double(n) / 100.0;
        }
        n = int(sent);
    }
}

/**
 * @brief applyProfile
 * Put the profile of a reply in the motor configuration that is being edited and select the HFI
 * Saturation sensor mode. Nothing is written to the device.
 *
 * @return
 * true if the configuration has the profile now.
 */
bool applyProfile(ConfigParams *mcConfig, const HFI_SAT_STATUS &status)
{
    if (!hasSettings(mcConfig) || !profileValid(status)) {
        return false;
    }

    double current = std::round(status.current * 10.0) / 10.0;
    double load = std::round(status.a * 10.0) / 10.0;
    double bias = std::round(status.bias);
    double floor = std::round(status.b);
    mcConfig->updateParamBool("foc_hfi_sat_invert", status.invert);
    mcConfig->updateParamDouble("foc_hfi_sat_bias", bias);
    mcConfig->updateParamDouble("foc_hfi_sat_floor", floor);
    mcConfig->updateParamDouble("foc_hfi_sat_current", current);
    mcConfig->updateParamDouble("foc_hfi_sat_load", load);
    mcConfig->updateParamEnum(sensorModeParam, sensorMode);

    // Updates can be switched off
    bool ok = mcConfig->getParamBool("foc_hfi_sat_invert") == status.invert &&
            mcConfig->getParamDouble("foc_hfi_sat_bias") == bias &&
            mcConfig->getParamDouble("foc_hfi_sat_floor") == floor &&
            mcConfig->getParamDouble("foc_hfi_sat_current") == current &&
            mcConfig->getParamDouble("foc_hfi_sat_load") == load &&
            mcConfig->getParamEnum(sensorModeParam) == sensorMode;
    for (int i = 0; i < terms; i++) {
        QString name = QString("foc_hfi_sat_cross__%1").arg(i);
        double cross = returnedHundredth(status.cross[i]);
        mcConfig->updateParamDouble(name, cross);
        ok = ok && mcConfig->getParamDouble(name) == cross;
    }
    double slot = returnedHundredth(status.slot);
    mcConfig->updateParamDouble("foc_hfi_sat_slot", slot);
    return ok && mcConfig->getParamDouble("foc_hfi_sat_slot") == slot;
}

FluxResult::FluxResult(const HFI_SAT_STATUS &st) :
    lqPercent(st.a), drop(st.b), deadUs(st.angle), resistance(st.snr), measured(st.saliency == 1.0)
{
}

bool FluxResult::valid() const
{
    return lqPercent >= fluxLqMin && lqPercent <= fluxLqMax && std::round(lqPercent) == lqPercent &&
            drop >= 0.0 && drop <= fluxDropMax && deadUs > 0.0 && deadUs < fluxDeadTimeMaxUs &&
            resistance > 0.0 && resistance <= fluxResistanceMax;
}

bool FluxResult::apply(ConfigParams *p) const
{
    if (!p || !p->hasParam("foc_flux_lq") || !valid()) {
        return false;
    }

    // Keep the current loop bandwidth Ki/R unchanged. Leave the sensor mode
    // and HFI calibration alone, even when the observer is used above HFI.
    double r = p->getParamDouble("foc_motor_r");
    if (!(resistance > fluxResistanceRatioMin * r && resistance < fluxResistanceRatioMax * r)) {
        return false;
    }
    double ki = p->getParamDouble("foc_current_ki") * resistance / r;
    if (!(ki >= 0.0 && ki <= p->getParam("foc_current_ki")->maxDouble)) {
        return false;
    }

    double factor = std::round(drop * 1000.0) / 1000.0;
    p->updateParamDouble("foc_motor_r", resistance);
    p->updateParamDouble("foc_current_ki", ki);
    p->updateParamDouble("foc_dt_us", deadUs);
    p->updateParamDouble("foc_flux_lq", lqPercent);
    p->updateParamDouble("foc_sat_comp", factor);
    p->updateParamEnum("foc_sat_comp_mode", satCompLambdaFactor);
    p->updateParamEnum("foc_cc_decoupling", ccDecouplingCrossBemf);
    p->updateParamEnum("foc_observer_type", fluxObserver);

    return p->getParamEnum("foc_observer_type") == fluxObserver &&
            p->getParamDouble("foc_motor_r") == resistance &&
            p->getParamDouble("foc_flux_lq") == lqPercent &&
            p->getParamDouble("foc_sat_comp") == factor;
}

QString opName(int op)
{
    switch (op) {
    case OpStatus: return QObject::tr("status read");
    case OpCalibrate: return QObject::tr("HFI Saturation detection");
    case OpStop: return QObject::tr("stop");
    case OpFlux: return QObject::tr("flux observer detection");
    default: return QObject::tr("operation %1").arg(op);
    }
}

QString stateName(int state)
{
    switch (state) {
    case StateIdle: return QObject::tr("idle");
    case StateBusy: return QObject::tr("busy");
    case StateSuccess: return QObject::tr("success");
    case StateFailed: return QObject::tr("failed");
    default: return QObject::tr("state %1").arg(state);
    }
}

QString resultName(int result)
{
    switch (result) {
    case ResultOk: return QObject::tr("OK");
    case ResultAborted: return QObject::tr("aborted");
    case ResultWeak: return QObject::tr("response too weak");
    case ResultMotion: return QObject::tr("insufficient motion");
    case ResultAmbiguous: return QObject::tr("ambiguous");
    case ResultFit: return QObject::tr("fit failed");
    case ResultUnsupported: return QObject::tr("unsupported");
    case ResultConfig: return QObject::tr("configuration");
    case ResultNotIdle: return QObject::tr("not idle or busy");
    case ResultTiming: return QObject::tr("timing");
    case ResultLimit: return QObject::tr("current, voltage or temperature limit");
    case ResultFault: return QObject::tr("fault");
    case ResultTimeout: return QObject::tr("timeout");
    case ResultNoProfile: return QObject::tr("missing profile");
    default: return QObject::tr("result %1").arg(result);
    }
}

QString failureText(const HFI_SAT_STATUS &status, ConfigParams *mcConfig)
{
    switch (status.result) {
    case ResultAborted:
        return QObject::tr("Detection stopped.");
    case ResultMotion:
        return QObject::tr("Too little movement. Check that the shaft turns freely.");
    case ResultAmbiguous:
        return QObject::tr("Ambiguous result. Try a different starting position.");
    case ResultUnsupported:
        if (status.op == OpCalibrate && status.peak > 0.0) {
            return QObject::tr("The measured profile does not fit this motor.");
        }

        // The request was forwarded over CAN to another controller
        return QObject::tr("Detection runs only on the controller connected by USB.");
    case ResultConfig: {
        // Some firmwares calibrate only without sensors, and refuse all settings with the same code
        int mode = mcConfig->getParamEnum(sensorModeParam);
        double f = mcConfig->getParamDouble("foc_f_zv");
        if (mode != 0 && mode != sensorMode && mcConfig->getParamEnum("foc_control_sample_mode") == 0 &&
                f >= 20000.0 && f <= 40000.0) {
            return QObject::tr("Needs sensor mode Sensorless in this firmware.");
        }

        return QObject::tr("Detect the motor in FOC mode. Select V0 Only and set the zero vector frequency "
                           "to 20–30 kHz on dual controllers or 20–40 kHz on single controllers.");
    }
    case ResultNotIdle:
        return QObject::tr("The motor was still turning or in use. Try again at standstill.");
    case ResultLimit:
        return QObject::tr("A current, voltage or temperature limit stopped the test. Check that the motor current "
                           "limits allow the reference current, that the input voltage is within the configured "
                           "limits and that the FETs are not too hot.");
    default:
        return QObject::tr("Detection failed (%1).").arg(resultName(status.result));
    }
}

QStringList resultFields(const HFI_SAT_STATUS &status)
{
    QStringList fields;
    bool flux = status.op == OpFlux;
    FluxResult result(status);

    if (status.peak > 0) {
        fields << QObject::tr("Peak  %1 A").arg(status.peak, 0, 'f', 2);
    }
    if (flux && status.state == StateSuccess) {
        fields << QObject::tr("R  %1 mΩ").arg(result.resistance * 1000.0, 0, 'f', 2);
        fields << QObject::tr("Dead time  %1 µs").arg(result.deadUs, 0, 'f', 3);
        fields << (result.measured ? QObject::tr("Lq measured") : QObject::tr("Lq estimated at this current limit"));
    } else if (!flux && status.snr > 0) {
        fields << QObject::tr("SNR  %1").arg(status.snr, 0, 'f', 1);
        fields << QObject::tr("Saliency  %1%").arg(100.0 * status.saliency, 0, 'f', 1);
    }

    return fields;
}

int opTimeout(int op)
{
    switch (op) {
    case OpStatus: return timeoutStatus;
    case OpCalibrate: return timeoutCalibrate;
    case OpFlux: return timeoutFlux;
    default: return timeoutStop;
    }
}

}

SatDetectRunner::SatDetectRunner(Commands *commands, QObject *parent) : QObject(parent)
{
    mCommands = commands;
    mPhase = Idle;
    mOp = -1;
    mStarted = -1;
    mOwner = nullptr;
    mControllerBusy = false;
    mNoReply = false;

    mAliveTimer.setInterval(SatDetect::aliveInterval);
    mAliveTimer.setTimerType(Qt::PreciseTimer);
    mTimeoutTimer.setSingleShot(true);
    mTimeoutTimer.setTimerType(Qt::PreciseTimer);

    connect(&mAliveTimer, &QTimer::timeout, mCommands, &Commands::sendAlive);
    connect(&mTimeoutTimer, &QTimer::timeout, this, &SatDetectRunner::timeout);
    connect(mCommands, &Commands::hfiSatReceived, this, &SatDetectRunner::packetReceived);
    connect(mCommands, &Commands::satDetectChanged, this, &SatDetectRunner::activeChanged);
}

SatDetectRunner::Phase SatDetectRunner::phase() const
{
    return mPhase;
}

/**
 * @brief SatDetectRunner::op
 * @return
 * The operation that a reply is awaited for, or -1. While stopping it is the operation that is
 * being stopped, or the stop when no operation was running.
 */
int SatDetectRunner::op() const
{
    return mOp;
}

/**
 * @brief SatDetectRunner::started
 * @return
 * The calibration that was started last, which the stops and status reads after it belong to, or -1.
 */
int SatDetectRunner::started() const
{
    return mStarted;
}

/**
 * @brief SatDetectRunner::owner
 * @return
 * Who started that calibration and shows or applies its result.
 */
const QObject *SatDetectRunner::owner() const
{
    return mOwner;
}

/**
 * @brief SatDetectRunner::controllerBusy
 * @return
 * true when the last operation ended here without the controller saying that it ended there too.
 * No operation is started until a status read says that it is not busy, so that a late reply of
 * the old operation is not taken for the reply of a new one.
 */
bool SatDetectRunner::controllerBusy() const
{
    return mControllerBusy;
}

bool SatDetectRunner::readStatus()
{
    if (mPhase != Idle || !mCommands->hfiSat(SatDetect::OpStatus)) {
        return false;
    }

    setPhase(Reading, SatDetect::OpStatus);
    mTimeoutTimer.start(SatDetect::timeoutStatus);
    return true;
}

/**
 * @brief SatDetectRunner::start
 * Start a calibration. The user has to have agreed to exactly this operation, as it powers the motor.
 */
bool SatDetectRunner::start(int op, const QObject *owner)
{
    if ((op != SatDetect::OpCalibrate && op != SatDetect::OpFlux) ||
            mPhase != Idle || mControllerBusy ||
            !mCommands->hfiSat(op)) {
        return false;
    }

    mStarted = op;
    mOwner = owner;
    setPhase(Running, op);
    mCommands->sendAlive();
    mAliveTimer.start();
    mTimeoutTimer.start(SatDetect::opTimeout(op));
    return true;
}

/**
 * @brief SatDetectRunner::stop
 * Always sends a stop, whether an operation was started from here or not.
 */
void SatDetectRunner::stop()
{
    mAliveTimer.stop();

    if (!mCommands->hfiSat(SatDetect::OpStop)) {
        return;
    }

    if (mPhase == Running) {
        // Until the controller says otherwise
        mControllerBusy = true;
        setPhase(Stopping, mOp);
    } else if (mPhase != Stopping) {
        setPhase(Stopping, SatDetect::OpStop);
    }

    mTimeoutTimer.start(SatDetect::timeoutStop);
}

void SatDetectRunner::packetReceived(QByteArray packet)
{
    if (!mCommands->satDetect()) {
        return;
    }

    HFI_SAT_STATUS st;
    QString error;
    if (!SatDetect::parseReply(packet, &st, &error)) {
        if (mPhase == Idle) {
            emit ignored(tr("Ignored an invalid reply: %1").arg(error));
            return;
        }

        // The operation has only this one reply, so it is not waited for any longer
        if (mPhase == Running) {
            mAliveTimer.stop();
            mCommands->hfiSat(SatDetect::OpStop);
            mControllerBusy = true;
        }

        fail(tr("Invalid reply from the controller: %1").arg(error));
        return;
    }

    // Status reads that were not sent from here find out whether a controller has the detection
    if (mPhase == Idle && st.op == SatDetect::OpStatus) {
        return;
    }

    mControllerBusy = st.state == SatDetect::StateBusy;
    mNoReply = false;

    if (mPhase != Idle && st.op == mOp) {
        Phase phase = mPhase;
        mAliveTimer.stop();
        mTimeoutTimer.stop();
        setPhase(Idle, -1);

        if (phase == Reading || st.op == SatDetect::OpStop) {
            emit statusRead(st);
        } else {
            emit finished(st);
        }
    } else if (st.op != SatDetect::OpStop) {
        // A stop reply is expected here, the reply of the stopped operation follows it
        emit ignored(tr("Ignored a reply to a %1 that was not asked for.").arg(SatDetect::opName(st.op)));
    }
}

void SatDetectRunner::timeout()
{
    switch (mPhase) {
    case Running: {
        double seconds = double(SatDetect::opTimeout(mOp)) / 1000.0;
        mAliveTimer.stop();
        mCommands->hfiSat(SatDetect::OpStop);
        mControllerBusy = true;
        mNoReply = true;
        fail(tr("No reply within %1 s. The heartbeats were stopped and a stop was sent.").arg(seconds));
    } break;

    case Stopping:
        mNoReply = true;
        if (mOp == SatDetect::OpStop) {
            fail(tr("No reply to the stop."));
        } else {
            fail(tr("Stop sent, but the controller did not report how the operation ended."));
        }
        break;

    case Reading:
        // A controller that answers nothing would otherwise stay busy until it is disconnected
        if (mNoReply) {
            mNoReply = false;
            mControllerBusy = false;
            fail(tr("The controller did not answer. Check the connection, then try again."));
        } else {
            fail(tr("No reply from the controller."));
        }
        break;

    default:
        break;
    }
}

// Not active any longer when the port is closed or another firmware or CAN device is selected
void SatDetectRunner::activeChanged(bool active)
{
    if (active) {
        return;
    }

    mControllerBusy = false;
    mNoReply = false;

    if (mPhase != Idle) {
        fail(tr("The connection to the HFI firmware was lost."));
    } else {
        mAliveTimer.stop();
        mTimeoutTimer.stop();
    }

    mStarted = -1;
}

void SatDetectRunner::setPhase(Phase phase, int op)
{
    bool changed = phase != mPhase || op != mOp;
    mPhase = phase;
    mOp = op;

    if (changed) {
        emit phaseChanged();
    }
}

void SatDetectRunner::fail(const QString &reason)
{
    int op = mOp;
    mAliveTimer.stop();
    mTimeoutTimer.stop();
    setPhase(Idle, -1);
    emit failed(op, reason);
}
