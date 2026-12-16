// SPDX-License-Identifier: GPL-3.0-or-later
// HFI Lab firmware: additions to the motor configuration and the COMM_HFI_SAT protocol.

#include "hfilab.h"
#include "commands.h"
#include "configparams.h"
#include "vbytearray.h"
#include <QDebug>
#include <cmath>

namespace {

const char * const sensorModeParam = "foc_sensor_mode";
const char * const sensorModeName = "HFI Saturation";
const char * const fluxObserverName = "FOC_OBSERVER_SATURATED_FLUX";

const char * const paragraph = "<p style=\" margin-top:0px; margin-bottom:0px; margin-left:0px; "
                               "margin-right:0px; -qt-block-indent:0; text-indent:0px;\">";

// Goes at the end of the help of the sensor mode
QString sensorModeHelp()
{
    return QString(paragraph) + "<br /></p>" +
            paragraph + "<span style=\" font-weight:600;\">HFI Saturation</span></p>" +
            paragraph + "Tracks rotor position at low speed using current pulses. "
                        "Set the motor profile on the HFI tab or calibrate with the shaft free to turn. "
                        "Sensorless ERPM HFI sets the transition speed to the flux observer.</p>";
}

QString fluxHelp()
{
    return QString(paragraph) + "<b>Saturated flux observer</b></p>" + paragraph +
            "Factor models the fall in q-axis inductance with load. The percentage is the drop "
            "when low-current Lq times Iq equals the motor flux linkage. The observer limits this "
            "drop to 95%. Lambda tracks changes in magnet flux. Choose Lambda and Factor for both "
            "corrections.</p>";
}

// The standard percentage editor only displays whole percent. Observer
// calibration uses the full resolution of the existing 1/1000 wire field.
void setFactorEditor(ConfigParam *factor, bool flux)
{
    factor->editAsPercentage = !flux;
    factor->editorScale = flux ? 100.0 : 1.0;
    factor->editorDecimalsDouble = flux ? 1 : 2;
    factor->stepDouble = flux ? 0.1 : 0.01;
    factor->suffix = flux ? " %" : "";
}

ConfigParam makeDouble(QString longName, QString cDefine, QString description, double val, double min,
                       double max, double step, int decimals, VESC_TX_T tx, double txScale, QString suffix)
{
    ConfigParam p;
    p.longName = longName;
    p.cDefine = cDefine;
    p.description = description;
    p.setDouble(val, max, min, step, decimals);
    p.setDoubleTx(tx, txScale);
    p.suffix = suffix;
    return p;
}

// The same for the reference, which is a copy of the configuration as the device has it
void add(ConfigParams *c, bool flux)
{
    ConfigParam *mode = c->getParam(sensorModeParam);
    mode->enumNames.append(sensorModeName);
    mode->description.replace("</body>", sensorModeHelp() + "</body>");

    // Method, polarity and reference current identify the calibration.
    // Its two fitted terms share the same wire format across methods.
    ConfigParam p;
    p.longName = "Method";
    p.cDefine = "MCCONF_FOC_HFI_SAT_MODE";
    p.description = "Select the injection method or let calibration choose it. Changing the method "
                    "keeps both values below. Check their meaning before writing.";
    p.setInt(0, HfiLab::profileModeMax, 0, 1);
    p.vTx = VESC_TX_UINT8;
    for (int i = 0; i <= HfiLab::profileModeMax; i++) {
        p.intNames.append(HfiLab::profileModeName(i));
    }
    c->addParam("foc_hfi_sat_mode", p);

    p = ConfigParam();
    p.longName = "Invert Polarity";
    p.cDefine = "MCCONF_FOC_HFI_SAT_INVERT";
    p.description = "Reverse the magnetic pole decision by 180 electrical degrees. "
                    "Calibration determines this from the direction of shaft movement.";
    p.setBool(false);
    c->addParam("foc_hfi_sat_invert", p);

    c->addParam("foc_hfi_sat_a", makeDouble(
                    "HFI Load Correction", "MCCONF_FOC_HFI_SAT_A",
                    "Calibrate to measure the motor response.",
                    0.0, -99.999, 99.999, 0.001, 6, VESC_TX_DOUBLE32_AUTO, 1.0, ""));
    c->addParam("foc_hfi_sat_b", makeDouble(
                    "HFI Response Correction", "MCCONF_FOC_HFI_SAT_B",
                    "Calibrate to measure the motor response.",
                    0.0, -99.999, 99.999, 0.001, 6, VESC_TX_DOUBLE32_AUTO, 1.0, ""));
    c->addParam("foc_hfi_sat_current", makeDouble(
                    "Reference Current", "MCCONF_FOC_HFI_SAT_CURRENT",
                    "Calibration uses the motor current limits, flux and available voltage to set this "
                    "reference for the fitted coefficients. Use Carrier Scale to change the pulse level. "
                    "Zero means unset.",
                    0.0, 0.0, HfiLab::currentMax, 0.1, 1, VESC_TX_DOUBLE16, 10.0, " A"));

    c->addParam("foc_hfi_sat_gain", makeDouble(
                    "Tracker Gain", "MCCONF_FOC_HFI_SAT_GAIN",
                    "Higher gain follows faster changes in rotor speed but passes more noise. "
                    "The default is 0.30.",
                    0.30, 0.15, 0.60, 0.01, 3, VESC_TX_DOUBLE16, 1000.0, ""));
    c->addParam("foc_hfi_sat_scale", makeDouble(
                    "Carrier Scale", "MCCONF_FOC_HFI_SAT_SCALE",
                    "At 1.00 the controller adjusts the running pulses to motor saliency, load and "
                    "measurement noise. Lower this ceiling for quieter operation. Too little signal "
                    "can cause loss of position. Startup and calibration use their own levels.",
                    1.0, 0.01, 1.20, 0.01, 3, VESC_TX_DOUBLE16, 1000.0, ""));

    QStringList order = c->getSerializeOrder() + HfiLab::paramNames();
    if (flux) {
        c->getParam("foc_observer_type")->enumNames.append(fluxObserverName);
        auto factor = c->getParam("foc_sat_comp");
        setFactorEditor(factor, true);
        factor->description.replace("</body>", fluxHelp() + "</body>");
        p = ConfigParam();
        p.setInt(111, 255, 35, 1);
        p.suffix = " %";
        p.vTx = VESC_TX_UINT8;
        p.cDefine = "MCCONF_FOC_FLUX_LQ";
        p.longName = "Low-Current Lq";
        p.description = "Unsaturated q-axis inductance as a percentage of the detected Lq. "
                        "The saturated flux observer uses this value to predict flux at high torque. "
                        "111% reverses the standard detection adjustment.";
        c->addParam("foc_flux_lq", p);
        order.append("foc_flux_lq");
    }
    c->setSerializeOrder(order);
}

void strip(ConfigParams *c)
{
    QStringList names = HfiLab::paramNames();
    if (c->hasParam("foc_flux_lq")) {
        names.append("foc_flux_lq");
        if (auto factor = c->getParam("foc_sat_comp")) {
            setFactorEditor(factor, false);
            factor->description.remove(fluxHelp());
        }
        ConfigParam *observer = c->getParam("foc_observer_type");
        if (observer && !observer->enumNames.isEmpty() && observer->enumNames.last() == fluxObserverName) {
            observer->enumNames.removeLast();
            if (observer->valInt == HfiLab::fluxObserver) {
                c->updateParamEnum("foc_observer_type", 3);
                c->updateParamEnum("foc_sat_comp_mode", 0);
            }
        }
    }
    QStringList order = c->getSerializeOrder();
    for (const QString &name: names) {
        c->deleteParam(name);
        order.removeAll(name);
    }
    c->setSerializeOrder(order);

    if (c->hasParam(sensorModeParam)) {
        ConfigParam *mode = c->getParam(sensorModeParam);
        if (!mode->enumNames.isEmpty() && mode->enumNames.last() == sensorModeName) {
            mode->enumNames.removeLast();
            mode->description.remove(sensorModeHelp());

            // The stock firmwares do not have the mode. It is sensorless, so that is what is left.
            if (mode->valInt >= mode->enumNames.size()) {
                mode->valInt = 0;
                emit c->paramChangedEnum(nullptr, sensorModeParam, 0);
            }
        }
    }
}

}

namespace HfiLab {

bool fwMatches(const FW_RX_PARAMS &params)
{
    return params.hwType == HW_TYPE_VESC && params.major == fwMajor && params.minor == fwMinor &&
            (params.fwName == QLatin1String(fwName) || params.fwName == QLatin1String(fluxFwName));
}

// In the order that they are sent in after the parameters of the stock firmware
QStringList paramNames()
{
    return {"foc_hfi_sat_mode", "foc_hfi_sat_invert", "foc_hfi_sat_a", "foc_hfi_sat_b",
            "foc_hfi_sat_current", "foc_hfi_sat_gain", "foc_hfi_sat_scale"};
}

bool hasOverlay(ConfigParams *mcConfig)
{
    return mcConfig->hasParam("foc_hfi_sat_mode");
}

// Only change presentation. The two numbers and their order on the wire stay fixed.
void describeProfile(ConfigParams *mcConfig)
{
    auto a = mcConfig->getParam("foc_hfi_sat_a");
    auto b = mcConfig->getParam("foc_hfi_sat_b");
    auto crossSaturation = [](ConfigParam *p) {
        p->longName = QObject::tr("Cross-Saturation");
        p->description = QObject::tr("Torque current tilts the magnetic response. Calibration measures "
                                      "how much to compensate, relative to the reference current.");
    };

    switch (mcConfig->getParamInt("foc_hfi_sat_mode")) {
    case 0:
        a->longName = QObject::tr("Load Correction");
        b->longName = QObject::tr("Response Correction");
        a->description = b->description = QObject::tr("Select a method to see how it uses this value.");
        break;
    case 1:
        crossSaturation(a);
        b->longName = QObject::tr("Slot Harmonics");
        b->description = QObject::tr("Corrects the sixth and twelfth harmonics of the measured axis. "
                                     "Zero selects plain axis tracking.");
        break;
    case 2:
        a->longName = QObject::tr("Linear Axis Tilt");
        a->description = QObject::tr("Initial slope of magnetic axis tilt in radians per unit of torque "
                                     "current. One unit is the reference current.");
        b->longName = QObject::tr("Nonlinear Axis Tilt");
        b->description = QObject::tr("Extra tilt at high load. For torque current q divided by the reference "
                                     "current, this term multiplies q³ / (1 + 2q²) in radians.");
        break;
    case 3:
        a->longName = QObject::tr("Load Curvature");
        a->description = QObject::tr("Fractional change in pulse response proportional to the square of "
                                     "torque current divided by the reference current.");
        crossSaturation(b);
        break;
    case 4:
        crossSaturation(a);
        b->longName = QObject::tr("Slot Center Curvature");
        b->description = QObject::tr("Corrects the shift in the center of the slot response as the square "
                                     "of torque current increases.");
        break;
    case 5:
        crossSaturation(a);
        b->longName = QObject::tr("Current Echo");
        b->description = QObject::tr("Fraction of the pulse response that remains after the pulse pair. "
                                     "Calibration uses this delay to correct the axis under load.");
        break;
    case 6:
        crossSaturation(a);
        b->longName = QObject::tr("Sixth Harmonic");
        b->description = QObject::tr("Signed amplitude of the measured response that repeats six times per "
                                     "electrical turn. The tracker subtracts it before updating the angle.");
        break;
    }
}

// Use the same single-precision products as the motor controller.
bool referenceFits(ConfigParams *mcConfig)
{
    const float current = mcConfig->getParamDouble("foc_hfi_sat_current");
    const float high = mcConfig->getParamDouble("l_current_max");
    const float low = mcConfig->getParamDouble("l_current_min");
    return current > 0 && current <= high * float(mcConfig->getParamDouble("l_current_max_scale")) &&
            current <= -low * float(mcConfig->getParamDouble("l_current_min_scale")) &&
            current <= float(mcConfig->getParamDouble("l_abs_current_max"));
}

/**
 * @brief applyOverlay
 * Add the sensor mode and the parameters of the HFI Lab firmware to the motor configuration of the
 * stock firmware 8.00. The values of the stock parameters are kept.
 *
 * @return
 * true if the configuration has the additions now. false if it is not the one of the stock firmware
 * 8.00, it is left as it was then.
 */
bool applyOverlay(ConfigParams *mcConfig, bool flux)
{
    const quint32 expected = flux ? fluxSignature : signature;
    if (hasOverlay(mcConfig) && mcConfig->hasParam("foc_flux_lq") != flux) {
        removeOverlay(mcConfig);
    }
    if (hasOverlay(mcConfig)) {
        return mcConfig->getSignature() == expected;
    }

    if (mcConfig->getSignature() != stockSignature) {
        return false;
    }

    add(mcConfig, flux);

    ConfigParams *reference = mcConfig->getReference();
    if (reference && reference->hasParam(sensorModeParam) && !hasOverlay(reference)) {
        add(reference, flux);
    }

    if (mcConfig->getSignature() != expected) {
        qWarning() << "HFI Lab: the motor configuration signature is" << mcConfig->getSignature()
                   << "expected" << expected;
        removeOverlay(mcConfig);
        return false;
    }

    return true;
}

/**
 * @brief removeOverlay
 * Take the additions away again, which leaves the motor configuration of the stock firmware with
 * the values that it has.
 *
 * @return
 * true if the configuration had the additions.
 */
bool removeOverlay(ConfigParams *mcConfig)
{
    if (!hasOverlay(mcConfig)) {
        return false;
    }

    strip(mcConfig);

    ConfigParams *reference = mcConfig->getReference();
    if (reference && hasOverlay(reference)) {
        strip(reference);
    }

    return true;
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
    st.profileMode = vb.vbPopFrontUint8();
    int invert = vb.vbPopFrontUint8();
    st.invert = invert;
    st.hall = vb.vbPopFrontUint8();
    st.fault = vb.vbPopFrontUint8();

    double *values[8] = {&st.a, &st.b, &st.current, &st.angle, &st.peak, &st.snr, &st.saliency, &st.travel};
    for (double *value: values) {
        *value = vb.vbPopFrontDouble32Auto();
        if (!std::isfinite(*value)) {
            return fail(QObject::tr("a number that is not finite"));
        }
    }

    if (st.op > OpFlux) {
        return fail(QObject::tr("unknown operation %1").arg(st.op));
    }

    if (st.state > StateFailed) {
        return fail(QObject::tr("unknown state %1").arg(st.state));
    }

    if (st.result > resultMax) {
        return fail(QObject::tr("unknown result %1").arg(st.result));
    }

    if (st.profileMode > profileModeMax) {
        return fail(QObject::tr("unknown profile %1").arg(st.profileMode));
    }

    if (invert > 1) {
        return fail(QObject::tr("invert is %1").arg(invert));
    }

    if (st.state == StateSuccess && st.result != resultOk) {
        return fail(QObject::tr("success with result %1").arg(resultName(st.result)));
    }

    if (st.state == StateFailed && st.result == resultOk) {
        return fail(QObject::tr("failure without a reason"));
    }

    // Calibrations, scans and moves answer once, when they have ended
    bool powered = st.op != OpStatus && st.op != OpStop;
    if (powered && st.state != StateSuccess && st.state != StateFailed) {
        return fail(QObject::tr("%1 reported as %2").arg(opName(st.op), stateName(st.state)));
    }

    if (st.op == OpCalibrate && st.state == StateSuccess && !profileValid(st)) {
        return fail(QObject::tr("successful calibration without a valid profile"));
    }

    if (st.op == OpFlux && st.state == StateSuccess &&
            (st.fault || st.profileMode || st.current <= 0.0 || st.peak <= 0.0 ||
             (st.saliency != 0.0 && st.saliency != 1.0) || !FluxResult(st).valid())) {
        return fail(QObject::tr("invalid flux observer measurement"));
    }

    *status = st;
    return true;
}

// The current is stored in steps of 0.1 A and 0 means that there is no profile
bool profileValid(const HFI_SAT_STATUS &status)
{
    return status.profileMode >= 1 && status.profileMode <= profileModeMax &&
            std::isfinite(status.a) && std::isfinite(status.b) && std::isfinite(status.current) &&
            std::round(status.current * 10.0) >= 1.0 && std::round(status.current * 10.0) <= currentMax * 10.0;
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
    if (!hasOverlay(mcConfig) || !profileValid(status)) {
        return false;
    }

    double current = std::round(status.current * 10.0) / 10.0;
    mcConfig->updateParamInt("foc_hfi_sat_mode", status.profileMode);
    mcConfig->updateParamBool("foc_hfi_sat_invert", status.invert);
    mcConfig->updateParamDouble("foc_hfi_sat_a", status.a);
    mcConfig->updateParamDouble("foc_hfi_sat_b", status.b);
    mcConfig->updateParamDouble("foc_hfi_sat_current", current);
    mcConfig->updateParamEnum(sensorModeParam, sensorMode);

    // Updates can be switched off
    return mcConfig->getParamInt("foc_hfi_sat_mode") == status.profileMode &&
            mcConfig->getParamBool("foc_hfi_sat_invert") == status.invert &&
            mcConfig->getParamDouble("foc_hfi_sat_a") == status.a &&
            mcConfig->getParamDouble("foc_hfi_sat_b") == status.b &&
            mcConfig->getParamDouble("foc_hfi_sat_current") == current &&
            mcConfig->getParamEnum(sensorModeParam) == sensorMode;
}

FluxResult::FluxResult(const HFI_SAT_STATUS &st) :
    lqPercent(st.a), drop(st.b), deadUs(st.angle), resistance(st.snr), measured(st.saliency == 1.0)
{
}

bool FluxResult::valid() const
{
    return lqPercent >= 35 && lqPercent <= 255 && std::round(lqPercent) == lqPercent &&
            drop >= 0.0 && drop <= 0.95 && deadUs > 0.0 && deadUs < 2.0 &&
            resistance > 0.0 && resistance <= 1000.0;
}

bool FluxResult::apply(ConfigParams *p) const
{
    if (!p || !p->hasParam("foc_flux_lq") || !valid()) {
        return false;
    }

    // Keep the current loop bandwidth Ki/R unchanged. Leave the sensor mode
    // and HFI calibration alone, even when the observer is used above HFI.
    double r = p->getParamDouble("foc_motor_r");
    if (!(resistance > 0.25 * r && resistance < 1.25 * r)) {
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
    p->updateParamInt("foc_flux_lq", int(lqPercent));
    p->updateParamDouble("foc_sat_comp", factor);
    p->updateParamEnum("foc_sat_comp_mode", 3); // Lambda and Factor
    p->updateParamEnum("foc_cc_decoupling", 3); // Cross coupling and back-EMF
    p->updateParamEnum("foc_observer_type", fluxObserver);

    return p->getParamEnum("foc_observer_type") == fluxObserver &&
            p->getParamDouble("foc_motor_r") == resistance &&
            p->getParamInt("foc_flux_lq") == int(lqPercent) &&
            p->getParamDouble("foc_sat_comp") == factor;
}

QString opName(int op)
{
    switch (op) {
    case OpStatus: return QObject::tr("status read");
    case OpCalibrate: return QObject::tr("calibration");
    case OpScan: return QObject::tr("scan");
    case OpForward: return QObject::tr("move forward");
    case OpBackward: return QObject::tr("move backward");
    case OpStop: return QObject::tr("stop");
    case OpFlux: return QObject::tr("flux observer calibration");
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
    case 0: return QObject::tr("OK");
    case 1: return QObject::tr("aborted");
    case 2: return QObject::tr("response too weak");
    case 3: return QObject::tr("insufficient motion");
    case 4: return QObject::tr("ambiguous");
    case 5: return QObject::tr("fit failed");
    case 6: return QObject::tr("unsupported");
    case 7: return QObject::tr("configuration");
    case 8: return QObject::tr("not idle or busy");
    case 9: return QObject::tr("timing");
    case 10: return QObject::tr("current, voltage or temperature limit");
    case 11: return QObject::tr("fault");
    case 12: return QObject::tr("timeout");
    case 13: return QObject::tr("missing profile");
    default: return QObject::tr("result %1").arg(result);
    }
}

QString profileModeName(int mode)
{
    switch (mode) {
    case 0: return QObject::tr("Not set");
    case 1: return QObject::tr("Axis");
    case 2: return QObject::tr("Rotating");
    case 3: return QObject::tr("Curvature");
    case 4: return QObject::tr("Slots");
    case 5: return QObject::tr("Echo");
    case 6: return QObject::tr("Axis with sixth harmonic");
    default: return QObject::tr("Unknown (%1)").arg(mode);
    }
}

int opTimeout(int op)
{
    switch (op) {
    case OpStatus: return timeoutStatus;
    case OpCalibrate: return timeoutCalibrate;
    case OpFlux: return timeoutScan;
    case OpScan: return timeoutScan;
    case OpForward:
    case OpBackward: return timeoutMove;
    default: return timeoutStop;
    }
}

}

HfiLabRunner::HfiLabRunner(Commands *commands, QObject *parent) : QObject(parent)
{
    mCommands = commands;
    mPhase = Idle;
    mOp = -1;
    mControllerBusy = false;

    mAliveTimer.setInterval(HfiLab::aliveInterval);
    mAliveTimer.setTimerType(Qt::PreciseTimer);
    mTimeoutTimer.setSingleShot(true);
    mTimeoutTimer.setTimerType(Qt::PreciseTimer);

    connect(&mAliveTimer, &QTimer::timeout, mCommands, &Commands::sendAlive);
    connect(&mTimeoutTimer, &QTimer::timeout, this, &HfiLabRunner::timeout);
    connect(mCommands, &Commands::hfiSatReceived, this, &HfiLabRunner::packetReceived);
    connect(mCommands, &Commands::hfiLabChanged, this, &HfiLabRunner::activeChanged);
}

HfiLabRunner::Phase HfiLabRunner::phase() const
{
    return mPhase;
}

/**
 * @brief HfiLabRunner::op
 * @return
 * The operation that a reply is awaited for, or -1. While stopping it is the operation that is
 * being stopped, or the stop when no operation was running.
 */
int HfiLabRunner::op() const
{
    return mOp;
}

/**
 * @brief HfiLabRunner::controllerBusy
 * @return
 * true when the last operation ended here without the controller saying that it ended there too.
 * No operation is started until a status read says that it is not busy, so that a late reply of
 * the old operation is not taken for the reply of a new one.
 */
bool HfiLabRunner::controllerBusy() const
{
    return mControllerBusy;
}

bool HfiLabRunner::readStatus()
{
    if (mPhase != Idle || !mCommands->hfiSat(HfiLab::OpStatus)) {
        return false;
    }

    setPhase(Reading, HfiLab::OpStatus);
    mTimeoutTimer.start(HfiLab::timeoutStatus);
    return true;
}

/**
 * @brief HfiLabRunner::start
 * Start a calibration, scan or move. The user has to have agreed to exactly this operation, as it
 * powers the motor.
 */
bool HfiLabRunner::start(int op)
{
    if (op < HfiLab::OpCalibrate || op > HfiLab::OpFlux || op == HfiLab::OpStop ||
            mPhase != Idle || mControllerBusy ||
            !mCommands->hfiSat(op)) {
        return false;
    }

    setPhase(Running, op);
    mCommands->sendAlive();
    mAliveTimer.start();
    mTimeoutTimer.start(HfiLab::opTimeout(op));
    return true;
}

/**
 * @brief HfiLabRunner::stop
 * Always sends a stop, whether an operation was started from here or not.
 */
void HfiLabRunner::stop()
{
    mAliveTimer.stop();

    if (!mCommands->hfiSat(HfiLab::OpStop)) {
        return;
    }

    if (mPhase == Running) {
        // Until the controller says otherwise
        mControllerBusy = true;
        setPhase(Stopping, mOp);
    } else if (mPhase != Stopping) {
        setPhase(Stopping, HfiLab::OpStop);
    }

    mTimeoutTimer.start(HfiLab::timeoutStop);
}

void HfiLabRunner::packetReceived(QByteArray packet)
{
    HFI_SAT_STATUS st;
    QString error;
    if (!HfiLab::parseReply(packet, &st, &error)) {
        if (mPhase == Idle) {
            emit ignored(tr("Ignored an invalid reply: %1").arg(error));
            return;
        }

        // The operation has only this one reply, so it is not waited for any longer
        if (mPhase == Running) {
            mAliveTimer.stop();
            mCommands->hfiSat(HfiLab::OpStop);
            mControllerBusy = true;
        }

        fail(tr("Invalid reply from the controller: %1").arg(error));
        return;
    }

    mControllerBusy = st.state == HfiLab::StateBusy;

    if (mPhase != Idle && st.op == mOp) {
        Phase phase = mPhase;
        mAliveTimer.stop();
        mTimeoutTimer.stop();
        setPhase(Idle, -1);

        if (phase == Reading || st.op == HfiLab::OpStop) {
            emit statusRead(st);
        } else {
            emit finished(st);
        }
    } else if (st.op != HfiLab::OpStop) {
        // A stop reply is expected here, the reply of the stopped operation follows it
        emit ignored(tr("Ignored a reply to a %1 that was not asked for.").arg(HfiLab::opName(st.op)));
    }
}

void HfiLabRunner::timeout()
{
    switch (mPhase) {
    case Running: {
        double seconds = double(HfiLab::opTimeout(mOp)) / 1000.0;
        mAliveTimer.stop();
        mCommands->hfiSat(HfiLab::OpStop);
        mControllerBusy = true;
        fail(tr("No reply within %1 s. The heartbeats were stopped and a stop was sent.").arg(seconds));
    } break;

    case Stopping:
        if (mOp == HfiLab::OpStop) {
            fail(tr("No reply to the stop."));
        } else {
            fail(tr("Stop sent, but the controller did not report how the operation ended."));
        }
        break;

    case Reading:
        fail(tr("No reply from the controller."));
        break;

    default:
        break;
    }
}

// Not active any longer when the port is closed or another firmware or CAN device is selected
void HfiLabRunner::activeChanged(bool active)
{
    if (active) {
        return;
    }

    mControllerBusy = false;

    if (mPhase != Idle) {
        fail(tr("The connection to the HFI Lab firmware was lost."));
    } else {
        mAliveTimer.stop();
        mTimeoutTimer.stop();
    }
}

void HfiLabRunner::setPhase(Phase phase, int op)
{
    bool changed = phase != mPhase || op != mOp;
    mPhase = phase;
    mOp = op;

    if (changed) {
        emit phaseChanged();
    }
}

void HfiLabRunner::fail(const QString &reason)
{
    int op = mOp;
    mAliveTimer.stop();
    mTimeoutTimer.stop();
    setPhase(Idle, -1);
    emit failed(op, reason);
}
