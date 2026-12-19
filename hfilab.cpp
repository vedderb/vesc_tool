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

#include "hfilab.h"
#include "commands.h"
#include "configparams.h"
#include "vbytearray.h"
#include <QDebug>
#include <QHash>
#include <cmath>

namespace {

const char * const sensorModeParam = "foc_sensor_mode";
const char * const sensorModeName = "HFI Saturation";
const char * const fluxObserverName = "FOC_OBSERVER_SATURATED_FLUX";

// Stock entries that are selected again when the added ones go away
const int observerStock = 3; // FOC_OBSERVER_MXLEMMING_LAMBDA_COMP
const int satCompDisabled = 0;

// Entries that the flux observer calibration selects
const int satCompLambdaFactor = 3; // Lambda and Factor
const int ccDecouplingCrossBemf = 3; // Cross coupling and back-EMF

// foc_flux_lq in percent of the detected Lq. 111% reverses the standard detection adjustment.
const int fluxLqDefault = 111;
const int fluxLqMin = 35;
const int fluxLqMax = 255;

// Limits of a flux observer measurement
const double fluxDropMax = 0.95;
const double fluxDeadTimeMaxUs = 2.0;
const double fluxResistanceMax = 1000.0;
// The firmware checks a third DC level before accepting a reduction larger than 4:1.
const double fluxResistanceRatioMin = 0.125;
const double fluxResistanceRatioMax = 1.25;

const char * const paragraph = "<p style=\" margin-top:0px; margin-bottom:0px; margin-left:0px; "
                               "margin-right:0px; -qt-block-indent:0; text-indent:0px;\">";

// Goes at the end of the help of the sensor mode
QString sensorModeHelp()
{
    return QString(paragraph) + "<br /></p>" +
            paragraph + "<span style=\" font-weight:600;\">" + QObject::tr("HFI Saturation") + "</span></p>" +
            paragraph + QObject::tr("Tracks rotor position at low speed using current pulses. "
                                    "Set the motor profile on the HFI tab. "
                                    "Sensorless ERPM HFI sets the transition speed to the flux observer.") + "</p>";
}

QString fluxHelp()
{
    return QString(paragraph) + "<b>" + QObject::tr("Saturated flux observer") + "</b></p>" + paragraph +
            QObject::tr("Factor models the fall in q-axis inductance with load. The percentage is the drop "
                        "when low-current Lq times Iq equals the motor flux linkage. The observer limits this "
                        "drop to 95%. Lambda tracks changes in magnet flux. Choose Lambda and Factor for both "
                        "corrections.") + "</p>";
}

// The stock presentation of foc_sat_comp, kept while the observer editor replaces it
struct FactorEditor {
    bool percentage;
    double scale;
    int decimals;
    double step;
    QString suffix;
};

QHash<ConfigParams*, FactorEditor> &savedFactorEditors()
{
    static QHash<ConfigParams*, FactorEditor> saved;
    return saved;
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
void add(ConfigParams *c)
{
    ConfigParam *mode = c->getParam(sensorModeParam);
    mode->enumNames.append(sensorModeName);
    mode->description.replace("</body>", sensorModeHelp() + "</body>");

    // Polarity, the cross response under load, the d current and the two currents are the profile
    // of a calibration. A reference current of zero means that there is none.
    ConfigParam p;
    p.longName = QObject::tr("Invert Polarity");
    p.cDefine = "MCCONF_FOC_HFI_SAT_INVERT";
    p.setBool(false);
    c->addParam("foc_hfi_sat_invert", p);

    c->addParam("foc_hfi_sat_cross_1", makeDouble(
                    QObject::tr("Cross Response, Linear"), "MCCONF_FOC_HFI_SAT_CROSS_1",
                    QObject::tr("Torque current turns the axis of the magnetic response away from the "
                                "magnet pole, so a carrier on the pole draws some current across "
                                "itself. This is the part of that current that grows with the torque "
                                "current, in percent of the carrier current at Load Current. It has the "
                                "opposite sign when braking."),
                    0.0, -300.0, 300.0, 0.01, 2, VESC_TX_DOUBLE16, 100.0, " %"));
    c->addParam("foc_hfi_sat_cross_2", makeDouble(
                    QObject::tr("Cross Response, Quadratic"), "MCCONF_FOC_HFI_SAT_CROSS_2",
                    QObject::tr("The part of the current across the carrier that grows with the square of "
                                "the torque current, in percent of the carrier current at Load Current."),
                    0.0, -300.0, 300.0, 0.01, 2, VESC_TX_DOUBLE16, 100.0, " %"));
    c->addParam("foc_hfi_sat_slot", makeDouble(
                    QObject::tr("Cross Response, Slots"), "MCCONF_FOC_HFI_SAT_SLOT",
                    QObject::tr("The slots of the stator add a part to the current across the carrier that "
                                "goes around six times in an electrical turn of the rotor. This is its size "
                                "without load, in percent of the carrier current. The calibration leaves it "
                                "at zero where it cannot tell the slots from a rotor that lags the current."),
                    0.0, -50.0, 50.0, 0.01, 2, VESC_TX_DOUBLE16, 100.0, " %"));

    p = ConfigParam();
    p.longName = QObject::tr("D-Axis Bias");
    p.cDefine = "MCCONF_FOC_HFI_SAT_BIAS";
    p.description = QObject::tr("D-axis current in percent of the torque current while HFI tracks. Some motors "
                                "lose their saliency under load without it. Calibration uses it only where it "
                                "helps.");
    p.setInt(0, 100, 0, 1);
    p.vTx = VESC_TX_UINT8;
    p.suffix = " %";
    c->addParam("foc_hfi_sat_bias", p);

    c->addParam("foc_hfi_sat_current", makeDouble(
                    QObject::tr("Reference Current"), "MCCONF_FOC_HFI_SAT_CURRENT", QString(),
                    0.0, 0.0, HfiLab::currentMax, 0.1, 1, VESC_TX_DOUBLE16, 10.0, " A"));

    c->addParam("foc_hfi_sat_load", makeDouble(
                    QObject::tr("Load Current"), "MCCONF_FOC_HFI_SAT_LOAD",
                    QObject::tr("The largest current of the calibration under load. The cross responses are "
                                "given at this current. A quarter above it they stay as they are there."),
                    0.0, 0.0, HfiLab::currentMax, 0.1, 1, VESC_TX_DOUBLE16, 10.0, " A"));

    p = ConfigParam();
    p.longName = QObject::tr("D-Axis Floor");
    p.cDefine = "MCCONF_FOC_HFI_SAT_FLOOR";
    p.description = QObject::tr("The least d-axis current while HFI tracks, in percent of Load Current. Some "
                                "motors have no saliency without torque unless it flows. Calibration uses "
                                "it only where it helps.");
    p.setInt(0, 100, 0, 1);
    p.vTx = VESC_TX_UINT8;
    p.suffix = " %";
    c->addParam("foc_hfi_sat_floor", p);

    c->getParam("foc_observer_type")->enumNames.append(fluxObserverName);

    // The standard percentage editor only displays whole percent. Observer
    // calibration uses the full resolution of the existing 1/1000 wire field.
    auto factor = c->getParam("foc_sat_comp");
    savedFactorEditors().insert(c, {factor->editAsPercentage, factor->editorScale,
                                    factor->editorDecimalsDouble, factor->stepDouble, factor->suffix});
    factor->editAsPercentage = false;
    factor->editorScale = 100.0;
    factor->editorDecimalsDouble = 1;
    factor->stepDouble = 0.1;
    factor->suffix = " %";
    factor->description.replace("</body>", fluxHelp() + "</body>");

    p = ConfigParam();
    p.setInt(fluxLqDefault, fluxLqMax, fluxLqMin, 1);
    p.suffix = " %";
    p.vTx = VESC_TX_UINT8;
    p.cDefine = "MCCONF_FOC_FLUX_LQ";
    p.longName = QObject::tr("Low-Current Lq");
    p.description = QObject::tr("Unsaturated q-axis inductance as a percentage of the detected Lq. "
                                "The saturated flux observer uses this value to predict flux at high torque. "
                                "111% reverses the standard detection adjustment.");
    c->addParam("foc_flux_lq", p);

    c->setSerializeOrder(c->getSerializeOrder() + HfiLab::paramNames());
}

// Only firmware with calibration can measure the profile. Otherwise it comes from a calibration with
// that firmware on the same motor and controller type.
void describeCalibration(ConfigParams *c, bool calibration)
{
    c->getParam("foc_hfi_sat_invert")->description = calibration ?
                QObject::tr("Reverse the magnetic pole decision by 180 electrical degrees. "
                            "Calibration determines this from the direction of shaft movement.") :
                QObject::tr("Reverse the magnetic pole decision by 180 electrical degrees. "
                            "Use the value that calibration found for this motor and controller type.");
    c->getParam("foc_hfi_sat_current")->description = calibration ?
                QObject::tr("Calibration sets this reference for the pulse levels. Keep it when changing "
                            "drive or brake limits. Zero means that the motor is not calibrated.") :
                QObject::tr("Use the reference that calibration found on the same motor and controller "
                            "type. Keep it when changing drive or brake limits. Zero means unset.");
}

// Set the value directly, so that it is in range even when updates are switched off
void resetEnum(ConfigParams *c, const QString &name, int value)
{
    ConfigParam *p = c->getParam(name);
    if (p && p->valInt != value) {
        p->valInt = value;
        emit c->paramChangedEnum(nullptr, name, value);
    }
}

// The reference gets the additions by being copied from the configuration, without an entry of its
// own, so it falls back to the entry of the configuration.
void strip(ConfigParams *c, ConfigParams *owner)
{
    QStringList names = HfiLab::paramNames();

    if (auto factor = c->getParam("foc_sat_comp")) {
        ConfigParams *key = savedFactorEditors().contains(c) ? c : owner;
        if (savedFactorEditors().contains(key)) {
            const FactorEditor saved = savedFactorEditors().value(key);
            factor->editAsPercentage = saved.percentage;
            factor->editorScale = saved.scale;
            factor->editorDecimalsDouble = saved.decimals;
            factor->stepDouble = saved.step;
            factor->suffix = saved.suffix;
        }
        factor->description.remove(fluxHelp());
    }

    ConfigParam *observer = c->getParam("foc_observer_type");
    if (observer && !observer->enumNames.isEmpty() && observer->enumNames.last() == fluxObserverName) {
        observer->enumNames.removeLast();
        if (observer->valInt == HfiLab::fluxObserver) {
            resetEnum(c, "foc_observer_type", observerStock);
            resetEnum(c, "foc_sat_comp_mode", satCompDisabled);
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
                resetEnum(c, sensorModeParam, 0);
            }
        }
    }
}

}

namespace HfiLab {

// A board may append its vendor version or no-limits label to the tag.
static bool hasTag(const QString &name, const char *tag)
{
    const auto prefix = QLatin1String(tag);
    return name == prefix || (name.startsWith(prefix + QStringLiteral(" / ")) &&
                              !name.mid(prefix.size() + 3).trimmed().isEmpty());
}

bool fwMatches(const FW_RX_PARAMS &params)
{
    return params.hwType == HW_TYPE_VESC && params.major == fwMajor && params.minor == fwMinor &&
            (hasTag(params.fwName, fwName) || hasTag(params.fwName, satFwName));
}

bool fwHasCalibration(const FW_RX_PARAMS &params)
{
    return fwMatches(params) && hasTag(params.fwName, fwName);
}

// In the order that they are sent in after the parameters of the stock firmware
QStringList paramNames()
{
    return {"foc_hfi_sat_invert", "foc_hfi_sat_cross_1", "foc_hfi_sat_cross_2",
            "foc_hfi_sat_slot", "foc_hfi_sat_bias", "foc_hfi_sat_current",
            "foc_hfi_sat_load", "foc_hfi_sat_floor", "foc_flux_lq"};
}

bool hasOverlay(ConfigParams *mcConfig)
{
    return mcConfig->hasParam("foc_hfi_sat_current");
}

bool hasProfile(ConfigParams *mcConfig)
{
    return hasOverlay(mcConfig) && mcConfig->getParamDouble("foc_hfi_sat_current") > 0.0;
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

/**
 * @brief applyOverlay
 * Add the sensor mode, the observer and the parameters of the HFI firmware to the motor configuration
 * of the stock firmware 8.00. The values of the stock parameters are kept.
 *
 * @param calibration
 * The firmware can calibrate. This only changes the help texts.
 *
 * @return
 * true if the configuration has the additions now. false if it is not the one of the stock firmware
 * 8.00, it is left as it was then.
 */
bool applyOverlay(ConfigParams *mcConfig, bool calibration)
{
    if (hasOverlay(mcConfig)) {
        describeCalibration(mcConfig, calibration);
        return mcConfig->getSignature() == signature;
    }

    if (mcConfig->getSignature() != stockSignature) {
        return false;
    }

    add(mcConfig);
    describeCalibration(mcConfig, calibration);

    ConfigParams *reference = mcConfig->getReference();
    if (reference && reference->hasParam(sensorModeParam) && !hasOverlay(reference)) {
        add(reference);
    }

    if (mcConfig->getSignature() != signature) {
        qWarning() << "HFI: the motor configuration signature is" << mcConfig->getSignature()
                   << "expected" << signature;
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

    strip(mcConfig, mcConfig);

    ConfigParams *reference = mcConfig->getReference();
    if (reference && hasOverlay(reference)) {
        strip(reference, mcConfig);
    }

    savedFactorEditors().remove(mcConfig);
    if (reference) {
        savedFactorEditors().remove(reference);
    }

    return true;
}

bool opValid(int op)
{
    return op == OpStatus || op == OpCalibrate || op == OpStop || op == OpFlux;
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
        return fail(QObject::tr("successful calibration without a valid profile"));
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
// The angles are stored in whole degrees and the d current in whole percent.
bool profileValid(const HFI_SAT_STATUS &status)
{
    auto amps = [](double current) {
        return std::isfinite(current) && std::round(current * 10.0) >= 1.0 &&
                std::round(current * 10.0) <= currentMax * 10.0;
    };

    bool ok = status.profile && amps(status.current) && amps(status.a) &&
            std::isfinite(status.bias) && status.bias >= 0.0 && std::round(status.bias) <= 100.0 &&
            status.b >= 0.0 && std::round(status.b) <= 100.0;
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
    if (!hasOverlay(mcConfig) || !profileValid(status)) {
        return false;
    }

    double current = std::round(status.current * 10.0) / 10.0;
    double load = std::round(status.a * 10.0) / 10.0;
    int bias = int(std::round(status.bias));
    int floor = int(std::round(status.b));
    mcConfig->updateParamBool("foc_hfi_sat_invert", status.invert);
    mcConfig->updateParamInt("foc_hfi_sat_bias", bias);
    mcConfig->updateParamInt("foc_hfi_sat_floor", floor);
    mcConfig->updateParamDouble("foc_hfi_sat_current", current);
    mcConfig->updateParamDouble("foc_hfi_sat_load", load);
    mcConfig->updateParamEnum(sensorModeParam, sensorMode);

    // Updates can be switched off
    bool ok = mcConfig->getParamBool("foc_hfi_sat_invert") == status.invert &&
            mcConfig->getParamInt("foc_hfi_sat_bias") == bias &&
            mcConfig->getParamInt("foc_hfi_sat_floor") == floor &&
            mcConfig->getParamDouble("foc_hfi_sat_current") == current &&
            mcConfig->getParamDouble("foc_hfi_sat_load") == load &&
            mcConfig->getParamEnum(sensorModeParam) == sensorMode;
    for (int i = 0; i < terms; i++) {
        QString name = QString("foc_hfi_sat_cross_%1").arg(i + 1);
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
    p->updateParamInt("foc_flux_lq", int(lqPercent));
    p->updateParamDouble("foc_sat_comp", factor);
    p->updateParamEnum("foc_sat_comp_mode", satCompLambdaFactor);
    p->updateParamEnum("foc_cc_decoupling", ccDecouplingCrossBemf);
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
    case OpCalibrate: return QObject::tr("HFI Saturation calibration");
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
        return QObject::tr("Calibration stopped.");
    case ResultMotion:
        return QObject::tr("Too little movement. Check that the shaft turns freely.");
    case ResultAmbiguous:
        return QObject::tr("Ambiguous result. Try a different starting position.");
    case ResultUnsupported:
        if (status.op == OpCalibrate && status.peak > 0.0) {
            return QObject::tr("The measured profile does not fit this motor.");
        }

        // The request was forwarded over CAN to another controller
        return QObject::tr("Calibration runs only on the controller connected by USB.");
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
        return QObject::tr("Calibration failed (%1).").arg(resultName(status.result));
    }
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

HfiLabRunner::HfiLabRunner(Commands *commands, QObject *parent) : QObject(parent)
{
    mCommands = commands;
    mPhase = Idle;
    mOp = -1;
    mStarted = -1;
    mOwner = nullptr;
    mControllerBusy = false;
    mNoReply = false;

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
 * @brief HfiLabRunner::started
 * @return
 * The calibration that was started last, which the stops and status reads after it belong to, or -1.
 */
int HfiLabRunner::started() const
{
    return mStarted;
}

/**
 * @brief HfiLabRunner::owner
 * @return
 * Who started that calibration and shows or applies its result.
 */
const QObject *HfiLabRunner::owner() const
{
    return mOwner;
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
 * Start a calibration. The user has to have agreed to exactly this operation, as it powers the motor.
 */
bool HfiLabRunner::start(int op, const QObject *owner)
{
    if ((op != HfiLab::OpCalibrate && op != HfiLab::OpFlux) ||
            mPhase != Idle || mControllerBusy ||
            !mCommands->hfiSat(op)) {
        return false;
    }

    mStarted = op;
    mOwner = owner;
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
    mNoReply = false;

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
        mNoReply = true;
        fail(tr("No reply within %1 s. The heartbeats were stopped and a stop was sent.").arg(seconds));
    } break;

    case Stopping:
        mNoReply = true;
        if (mOp == HfiLab::OpStop) {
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
void HfiLabRunner::activeChanged(bool active)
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
