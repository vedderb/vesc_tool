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

#include "virtualplant.h"
#include "datatypes.h"

#include <QRandomGenerator>
#include <cmath>

const QVector<VirtualPlant::Param> VirtualPlant::params = {
    {"motor_r", "mOhm", 1e-3, 21.3, 1.0, 1000.0, 1, &VirtualPlant::motorR},
    {"motor_l", "uH", 1e-6, 17.6, 1.0, 5000.0, 1, &VirtualPlant::motorL},
    {"motor_ld_lq", "uH", 1e-6, 3.1, 0.0, 1000.0, 1, &VirtualPlant::motorLdLqDiff},
    {"motor_flux", "mWb", 1e-3, 4.11, 0.1, 200.0, 2, &VirtualPlant::motorLambda},
    {"enc_offset", "deg", 1.0, 123.4, 0.0, 360.0, 1, &VirtualPlant::encOffset},
    {"hall_offset", "deg", 1.0, 0.0, -180.0, 180.0, 0, &VirtualPlant::hallOffset},
    {"cells", "S", 1.0, 12.0, 1.0, maxCells, 0, &VirtualPlant::packCells},
    {"cell_res", "mOhm", 1e-3, 6.0, 0.0, 100.0, 1, &VirtualPlant::cellRes},
    {"soc", "%", 1e-2, 85.0, 0.0, 100.0, 0, &VirtualPlant::soc},
    {"soh", "%", 1e-2, 97.0, 0.0, 100.0, 0, &VirtualPlant::soh},
    {"pack_temp", "degC", 1.0, 24.0, -20.0, 80.0, 0, &VirtualPlant::packTemp},
    {"charge", "A", 1.0, 0.0, 0.0, 50.0, 1, &VirtualPlant::charge},
    {"mass", "kg", 1.0, 90.0, 10.0, 500.0, 0, &VirtualPlant::mass},
};

const QVector<VirtualPlant::Param> VirtualPlant::outputs = {
    {"speed", "km/h", 1.0 / 3.6, 0.0, -200.0, 200.0, 1, &VirtualPlant::speed},
    {"current", "A", 1.0, 0.0, -1000.0, 1000.0, 1, &VirtualPlant::iq},
    {"current_in", "A", 1.0, 0.0, -1000.0, 1000.0, 1, &VirtualPlant::iIn},
    {"duty", "", 1.0, 0.0, -1.0, 1.0, 2, &VirtualPlant::duty},
    {"voltage", "V", 1.0, 0.0, 1.0, 150.0, 1, &VirtualPlant::vBus},
    {"temp_fet", "degC", 1.0, 0.0, -40.0, 200.0, 0, &VirtualPlant::tempFet},
    {"temp_motor", "degC", 1.0, 0.0, -40.0, 250.0, 0, &VirtualPlant::tempMotor},
    {"soc", "%", 1e-2, 0.0, 0.0, 100.0, 0, &VirtualPlant::soc},
    {"lat", "deg", 1.0, 0.0, -85.0, 85.0, 6, &VirtualPlant::lat},
    {"lon", "deg", 1.0, 0.0, -180.0, 180.0, 6, &VirtualPlant::lon},
    {"altitude", "m", 1.0, 0.0, -500.0, 9000.0, 0, &VirtualPlant::alt},
    {"accuracy", "m", 1.0, 0.0, 0.0, 400.0, 1, &VirtualPlant::gnssAcc},
};

namespace {
// The outputs in the logs of LogUI and the displays, and the fault
const QStringList LOG_COLUMNS = {"kmh_vesc", "Current", "Current In", "Duty", "Input Voltage", "Temp Fet", "Temp Motor",
                                 "Batt", "gnss_lat", "gnss_lon", "gnss_alt", "gnss_h_acc", "fault"};
const int LAT = 8, LON = 9; // In the outputs

// Forward rotation goes through the hall states 1, 3, 2, 6, 4, 5. Angles are
// in the firmware format, where 200 is one electrical revolution.
const int HALL_TABLE[8] = {255, 11, 78, 44, 144, 178, 111, 255};

const double GRAVITY = 9.81;
const double ROLL_RES = 0.015;
const double DRAG_AREA = 0.5; // Cd * A
const double AIR_DENSITY = 1.2;
const double AMBIENT = 22.0;
const double GNSS_LAT = 57.7089;
const double GNSS_LON = 11.9746;
const double GNSS_ALT = 12.0;
const double GNSS_ACC = 3.6;
const double M_PER_DEG = 111320.0;

// Control type tables: current, duty or rpm, and what happens below 0:
// clamp, reverse or brake. Same order as ppm_control_type in the firmware
// and adc_control_type in datatypes.h, unknown types are off. Types without
// center use the full input range.
enum Kind {OFF, CURR, DUTY, RPM};
enum Neg {CLAMP, REVERSE, BRAKE};
struct CtrlType { Kind kind; Neg neg; bool center; };

const CtrlType PPM_TYPES[] = {
    {OFF, CLAMP, true}, {CURR, REVERSE, true}, {CURR, CLAMP, false}, {CURR, BRAKE, true},
    {DUTY, REVERSE, true}, {DUTY, CLAMP, false}, {RPM, REVERSE, true}, {RPM, CLAMP, false},
    {CURR, BRAKE, true}, {CURR, BRAKE, true}
};

const CtrlType ADC_TYPES[] = {
    {OFF, CLAMP, false}, {CURR, CLAMP, false}, {CURR, REVERSE, true}, {CURR, CLAMP, false},
    {CURR, CLAMP, false}, {CURR, BRAKE, true}, {CURR, BRAKE, true}, {CURR, CLAMP, false},
    {CURR, CLAMP, false}, {DUTY, CLAMP, false}, {DUTY, REVERSE, true}, {DUTY, CLAMP, false},
    {RPM, CLAMP, false}, {RPM, REVERSE, true}, {RPM, CLAMP, false}
};

// 0 at zeroAt, 1 at oneAt and linear in between
double fade(double value, double zeroAt, double oneAt)
{
    return qBound(0.0, (value - zeroAt) / (oneAt - zeroAt), 1.0);
}

// Map value to -1..1 (center) or 0..1 between start and end
double mapRange(double value, double start, double center, double end, bool useCenter)
{
    double res;
    if (useCenter) {
        res = value >= center ? (value - center) / (end - center) : (value - center) / (center - start);
    } else {
        res = (value - start) / (end - start);
    }
    return qBound(useCenter ? -1.0 : 0.0, std::isfinite(res) ? res : 0.0, 1.0);
}

double eastPerDeg(double lat)
{
    return M_PER_DEG * cos(lat * M_PI / 180.0);
}

double cellOcv(double soc)
{
    return 3.0 + 1.2 * pow(qBound(0.0, soc, 1.0), 0.6);
}
}

VirtualPlant::VirtualPlant(ConfigParams *mcConf, ConfigParams *appConf) :
    mMc(mcConf), mApp(appConf)
{
    inputPolledS = -100.0;
    appDisabledS = 0.0;
    fault = FAULT_CODE_NONE;
    shorted = false;
    resetParams();

    timeS = speed = erpm = id = iq = vd = vq = duty = iIn = 0.0;
    angleE = accel = slope = heading = turnRate = throttle = 0.0;
    ah = ahCharged = wh = whCharged = tacho = tachoAbs = dist = distAbs = 0.0;
    odometer = 1234567.0;
    tempFet = AMBIENT + 3.0;
    tempMotor = AMBIENT + 1.0;
    lat = GNSS_LAT;
    lon = GNSS_LON;
    alt = GNSS_ALT;
    gnssAcc = GNSS_ACC;
    gnssAge = 0.1;
    vBus = packCells * cellOcv(soc);
    mVBusFilt = vBus;
    resetStats();

    mControl = CTRL_NONE;
    mControlValue = 0.0;
    mControlAgeS = 10.0;
    mRpmInt = 0.0;
    mSweepStartS = 0.0;

    updateInputs();
}

void VirtualPlant::setControl(Control mode, double value)
{
    mControl = mode;
    mControlValue = value;
    mControlAgeS = 0.0;
}

void VirtualPlant::resetParams()
{
    scenario = CRUISE;
    throttleOverride = NAN;
    faultForced = FAULT_CODE_NONE;
    cellOverride.fill(NAN, maxCells);
    forced.fill(NAN, outputs.size());
    mBefore.resize(outputs.size(), NAN);
    mLog.clear();
    mLogNow.fill(NAN, LOG_COLUMNS.size());
    moved = mVBusForced = false;
    course = 0.0;
    mRoute.clear();
    gnss = GNSS_GOOD;
    mGnssErrTime = -1.0;
    for (const auto &p: params) {
        this->*p.value = p.def * p.scale;
    }
}

int VirtualPlant::hallAngle(int state) const
{
    if (HALL_TABLE[state] > 200) {
        return HALL_TABLE[state];
    }

    int angle = HALL_TABLE[state] + int(round(hallOffset / 360.0 * 200.0));
    return (angle % 200 + 200) % 200;
}

void VirtualPlant::resetStats()
{
    statTime = statSpeedSum = statSpeedMax = statPowerSum = statPowerMax = 0.0;
    statCurrSum = statCurrMax = statFetSum = statFetMax = statMotorSum = statMotorMax = 0.0;
}

// The cells above the lowest one are balanced
bool VirtualPlant::cellBalancing(int cell) const
{
    double vMin = 10.0;
    for (int i = 0;i < int(packCells);i++) {
        vMin = qMin(vMin, cellVoltage(i));
    }
    return cellVoltage(cell) > vMin + 0.005;
}

double VirtualPlant::cellVoltage(int cell) const
{
    if (std::isfinite(cellOverride.at(cell))) {
        return cellOverride.at(cell);
    }

    // Small spread between the cells, as in a real pack
    const double v = mVBusForced ? vBus / packCells : cellOcv(soc) - packCurrent() * cellRes;
    return v + 0.004 * sin(cell * 2.1);
}

double VirtualPlant::erpmPerSpeed() const
{
    double wheelD = qMax(0.01, mMc->getParamDouble("si_wheel_diameter"));
    double rpmPerMs = mMc->getParamDouble("si_gear_ratio") * 60.0 / (M_PI * wheelD);
    return rpmPerMs * mMc->getParamInt("si_motor_poles") / 2.0;
}

// The bit of a fault in m_fault_short_phases and m_fault_short_release, as fault_short_bit in the firmware
static int faultShortBit(int fault)
{
    switch (fault) {
    case FAULT_CODE_OVER_VOLTAGE:
        return 1 << 0;
    case FAULT_CODE_OVERSPEED:
    case FAULT_CODE_ABS_OVERSPEED:
        return 1 << 1;
    case FAULT_CODE_ENCODER_SPI:
    case FAULT_CODE_ENCODER_SINCOS_BELOW_MIN_AMPLITUDE:
    case FAULT_CODE_ENCODER_SINCOS_ABOVE_MAX_AMPLITUDE:
    case FAULT_CODE_RESOLVER_LOT:
    case FAULT_CODE_RESOLVER_DOS:
    case FAULT_CODE_RESOLVER_LOS:
    case FAULT_CODE_ENCODER_NO_MAGNET:
    case FAULT_CODE_ENCODER_MAGNET_TOO_STRONG:
    case FAULT_CODE_ENCODER_FAULT:
    case FAULT_CODE_ENCODER_SLIP:
        return 1 << 2;
    default:
        return 0;
    }
}

double VirtualPlant::hallTorqueFactor() const
{
    // The torque follows the cosine of the angle error, so a wrong table
    // gives a weak, rough or reversed start.
    double sum = 0.0;
    for (int i = 1;i < 7;i++) {
        int conf = mMc->getParamInt(QString("foc_hall_table__%1").arg(i));
        if (conf <= 200) {
            sum += cos(double(conf - hallAngle(i)) / 200.0 * 2.0 * M_PI);
        }
    }
    return sum / 6.0;
}

void VirtualPlant::updateRider(double dt)
{
    double target = 0.0;
    switch (scenario) {
    case CRUISE:
        target = 5.5 + 1.5 * sin(timeS * 2.0 * M_PI / 45.0) + 0.8 * sin(timeS * 2.0 * M_PI / 13.0);
        if (fmod(timeS, 120.0) > 108.0) {
            target = 0.0;
        }
        break;
    case HILL: target = 5.5; break;
    case STOPGO: target = fmod(timeS, 20.0) < 12.0 ? 6.5 : 0.0; break;
    case IDLE: break;
    }

    double cmd = scenario == IDLE ? 0.0 : qBound(-1.0, 0.35 * (target - speed), 1.0);

    // Something shows the input mapping: sweep 0, 1, 0, -1, 0 over 8 seconds
    // and rest in the center for 8 seconds, so the wizards can finish
    if ((timeS - inputPolledS) < 1.5) {
        double p = fmod(timeS - mSweepStartS, 16.0) / 2.0;
        cmd = p < 1.0 ? p : (p < 3.0 ? 2.0 - p : (p < 4.0 ? p - 4.0 : 0.0));
    } else {
        mSweepStartS = timeS;
    }

    if (std::isfinite(throttleOverride)) {
        cmd = throttleOverride;
    }

    throttle += (cmd - throttle) * qMin(1.0, dt / 0.25);
    slope = scenario == HILL ? 0.06 * sin(timeS * 2.0 * M_PI / 40.0) : 0.0;
}

void VirtualPlant::updateInputs()
{
    // The remote: PPM stick, ADC thumb throttle and brake lever, nunchuk
    ppmPulse = 1.5 + throttle * 0.45;
    adc1 = 0.85 + qMax(throttle, 0.0) * 1.75;
    adc2 = 0.85 + qMax(-throttle, 0.0) * 1.75;
    decodedChuk = throttle;

    // Decoded with the configured mapping, like the apps in the firmware. ADC
    // levels are 0 to 1, also with center.
    decodedPpm = mapRange(ppmPulse, mApp->getParamDouble("app_ppm_conf.pulse_start"),
                          mApp->getParamDouble("app_ppm_conf.pulse_center"),
                          mApp->getParamDouble("app_ppm_conf.pulse_end"), true);

    int adcType = mApp->getParamEnum("app_adc_conf.ctrl_type");
    bool center = adcType >= 0 && adcType < int(sizeof(ADC_TYPES) / sizeof(ADC_TYPES[0])) &&
            ADC_TYPES[adcType].center;
    decodedAdc = mapRange(adc1, mApp->getParamDouble("app_adc_conf.voltage_start"),
                          mApp->getParamDouble("app_adc_conf.voltage_center"),
                          mApp->getParamDouble("app_adc_conf.voltage_end"), center);
    if (center) {
        decodedAdc = (decodedAdc + 1.0) / 2.0;
    }
    if (mApp->getParamBool("app_adc_conf.voltage_inverted")) {
        decodedAdc = 1.0 - decodedAdc;
    }

    decodedAdc2 = mapRange(adc2, mApp->getParamDouble("app_adc_conf.voltage2_start"), 0.0,
                           mApp->getParamDouble("app_adc_conf.voltage2_end"), false);
    if (mApp->getParamBool("app_adc_conf.voltage2_inverted")) {
        decodedAdc2 = 1.0 - decodedAdc2;
    }
}

double VirtualPlant::requestedIq()
{
    double iMax = mMc->getParamDouble("l_current_max");
    double iBrake = -mMc->getParamDouble("l_current_min");

    Control mode = CTRL_NONE;
    double value = 0.0;

    if (mControlAgeS < 1.0) {
        mode = mControl;
        value = mControlValue;
    } else if (appDisabledS <= 0.0) {
        CtrlType type = {OFF, CLAMP, false};
        double level = 0.0;
        int ctrl = 0;
        bool adc = false;

        switch (mApp->getParamEnum("app_to_use")) {
        case 1: case 4: // PPM, PPM and UART
            ctrl = mApp->getParamEnum("app_ppm_conf.ctrl_type");
            if (ctrl >= 0 && ctrl < int(sizeof(PPM_TYPES) / sizeof(PPM_TYPES[0]))) {
                type = PPM_TYPES[ctrl];
            }
            level = type.center ? decodedPpm : (decodedPpm + 1.0) / 2.0;
            break;
        case 2: case 5: // ADC, ADC and UART
            ctrl = mApp->getParamEnum("app_adc_conf.ctrl_type");
            if (ctrl >= 0 && ctrl < int(sizeof(ADC_TYPES) / sizeof(ADC_TYPES[0]))) {
                type = ADC_TYPES[ctrl];
            }
            level = type.center ? decodedAdc * 2.0 - 1.0 : decodedAdc;
            adc = true;
            break;
        case 3: case 6: case 7: // UART, Nunchuk, NRF
            if (mApp->getParamEnum("app_chuk_conf.ctrl_type") != 0) {
                type = {CURR, BRAKE, true};
            }
            level = decodedChuk;
            break;
        default:
            break;
        }

        if (type.neg == CLAMP) {
            level = qMax(level, 0.0);
        }

        if (type.kind == CURR) {
            if (level >= 0.0 || type.neg == REVERSE) {
                mode = CTRL_CURRENT;
                value = level * (level >= 0.0 ? iMax : iBrake);
            } else {
                mode = CTRL_BRAKE;
                value = -level * iBrake;
            }
        } else if (type.kind == DUTY) {
            mode = CTRL_DUTY;
            value = level * mMc->getParamDouble("l_max_duty");
        } else if (type.kind == RPM) {
            mode = CTRL_RPM;
            if (adc) {
                value = level * (level >= 0.0 ? mMc->getParamDouble("l_max_erpm") :
                                                -mMc->getParamDouble("l_min_erpm"));
            } else {
                value = level * mApp->getParamDouble("app_ppm_conf.pid_max_erpm");
            }
        }

        // Brake on ADC2
        bool adc2Brake = ctrl == ADC_CTRL_TYPE_CURRENT_REV_BUTTON_BRAKE_ADC ||
                ctrl == ADC_CTRL_TYPE_CURRENT_NOREV_BRAKE_ADC;
        if (adc && adc2Brake && decodedAdc2 > 0.05) {
            mode = CTRL_BRAKE;
            value = decodedAdc2 * iBrake;
        }
    }

    if (mode != CTRL_RPM) {
        mRpmInt = 0.0;
    }

    double backEmf = erpm / 60.0 * 2.0 * M_PI * motorLambda;
    double vMax = mVBusFilt / sqrt(3.0);

    switch (mode) {
    case CTRL_CURRENT: return value;
    case CTRL_BRAKE: return -value * tanh(erpm / 200.0);
    case CTRL_DUTY: return (value * vMax - backEmf) / motorR;
    case CTRL_RPM: {
        double err = value - erpm;
        mRpmInt = qBound(-iMax, mRpmInt + err * 0.02 * 0.01, iMax);
        return err * 0.01 + mRpmInt;
    }
    default: return 0.0;
    }
}

int VirtualPlant::play(const QByteArray &csv)
{
    const QStringList lines = QString::fromUtf8(csv).split('\n', Qt::SkipEmptyParts);
    QStringList names;
    for (const QString &column: lines.value(0).split(';')) {
        names.append(column.section(':', 0, 0).trimmed());
    }
    QList<int> columns;
    int found = 0;
    for (const QString &name: LOG_COLUMNS) {
        columns.append(names.indexOf(name));
        found += columns.last() >= 0;
    }

    mLog.clear();
    mLogNow.fill(NAN, columns.size());
    mLogTime = 0.0;
    mLogRow = -1;
    const int timeColumn = names.indexOf("t_day");
    const double start = lines.value(1).split(';').value(timeColumn).toDouble();
    for (int i = 1;found > 0 && i < lines.size();i++) {
        const QStringList values = lines.at(i).split(';');
        auto value = [&](int column, double other) {
            bool ok = false;
            const double v = values.value(column).toDouble(&ok);
            return ok ? v : other;
        };
        const double last = mLog.isEmpty() ? 0.0 : mLog.last().first();
        // Logs without the time have about 10 rows per second. The time of the day starts at 0 at midnight.
        const double time = timeColumn < 0 ? i * 0.1 : value(timeColumn, start + last) - start;
        QVector<double> row = {qMax(time < -1.0 ? time + 86400.0 : time, last)};
        for (int c = 0;c < columns.size();c++) {
            row.append(value(columns.at(c), NAN) * (c < outputs.size() ? outputs.at(c).scale : 1.0));
        }
        mLog.append(row);
    }
    return mLog.isEmpty() ? 0 : found;
}

void VirtualPlant::setOutput(int output, double value)
{
    const auto to = outputs.at(output).value;
    double &before = mBefore[output];
    const bool force = std::isfinite(value);
    if (!force && !std::isfinite(before)) {
        return;
    }
    if (!force) {
        // A motor would need minutes to cool down again
        value = std::exchange(before, NAN);
    } else if (!std::isfinite(before)) {
        before = this->*to;
    }
    this->*to = to == &VirtualPlant::iq && vq < 0.0 ? -value : value; // See iMotor
    if (to == &VirtualPlant::speed) {
        erpm = speed * erpmPerSpeed();
    }
    mVBusForced = mVBusForced || (force && to == &VirtualPlant::vBus);
}

void VirtualPlant::playStep(double dt)
{
    moved = false;
    if (mLog.isEmpty()) {
        return;
    }
    mLogTime += dt;
    if (mLogRow + 1 >= mLog.size()) {
        mLogTime = 0.0;
        mLogRow = -1;
    }
    while (mLogRow + 1 < mLog.size() && mLog.at(mLogRow + 1).first() <= mLogTime) {
        const auto &row = mLog.at(++mLogRow);
        const double latNew = row.at(LAT + 1), lonNew = row.at(LON + 1);
        if (std::isfinite(latNew) && std::isfinite(lonNew)) {
            const double north = latNew - mLogNow.at(LAT);
            const double east = (lonNew - mLogNow.at(LON)) * cos(latNew * M_PI / 180.0);
            course = hypot(north, east) > 1e-6 ? atan2(east, north) * 180.0 / M_PI : course;
            moved = true;
        }
        for (int i = 0;i < mLogNow.size();i++) {
            mLogNow[i] = std::isfinite(row.at(i + 1)) ? row.at(i + 1) : mLogNow.at(i);
        }
    }
    fault = std::isfinite(mLogNow.last()) ? int(mLogNow.last()) : fault;
}

void VirtualPlant::addRoutePoint(double latNew, double lonNew, double altNew, double spacing)
{
    RoutePoint p = {0.0, latNew, lonNew, altNew, 0.0};
    if (!mRoute.isEmpty()) {
        const RoutePoint &last = mRoute.last();
        const double north = (latNew - last.lat) * M_PER_DEG;
        const double east = (lonNew - last.lon) * eastPerDeg(latNew);
        const double dist = hypot(north, east);
        if (dist < spacing) {
            return;
        }
        p.dist = last.dist + dist;
        p.course = atan2(east, north) * 180.0 / M_PI;
    }
    mRoute.append(p);
}

int VirtualPlant::setRoute(const QByteArray &csv)
{
    const QStringList lines = QString::fromUtf8(csv).split('\n', Qt::SkipEmptyParts);
    QStringList names;
    for (const QString &column: lines.value(0).split(';')) {
        names.append(column.section(':', 0, 0).trimmed());
    }
    const int latInd = names.indexOf("gnss_lat"), lonInd = names.indexOf("gnss_lon"), altInd = names.indexOf("gnss_alt");

    const auto before = std::exchange(mRoute, {});
    for (int i = 1;latInd >= 0 && lonInd >= 0 && i < lines.size();i++) {
        const QStringList values = lines.at(i).split(';');
        bool latOk = false, lonOk = false, altOk = false;
        const double latNew = values.value(latInd).toDouble(&latOk), lonNew = values.value(lonInd).toDouble(&lonOk);
        const double altNew = values.value(altInd).toDouble(&altOk);
        // Without a position it is 0. The spacing leaves out the noise when standing still.
        if (latOk && lonOk && (latNew != 0.0 || lonNew != 0.0)) {
            addRoutePoint(latNew, lonNew, altOk ? altNew : GNSS_ALT, 10.0);
        }
    }

    const int points = mRoute.size();
    if (points < 2) {
        mRoute = before;
    } else {
        startRoute();
    }
    return points < 2 ? 0 : points;
}

void VirtualPlant::startRoute()
{
    const RoutePoint first = mRoute.first(), last = mRoute.last();
    mRouteLoop = mRoute.size() > 3 && hypot((last.lat - first.lat) * M_PER_DEG, (last.lon - first.lon) * eastPerDeg(first.lat)) < 30.0;
    if (mRouteLoop) {
        addRoutePoint(first.lat, first.lon, first.alt, 0.1);
    }
    mRouteDist = 0.0;
    heading = (90.0 - mRoute.at(1).course) * M_PI / 180.0;
}

void VirtualPlant::routeStep(double distStep)
{
    const double length = mRoute.last().dist, cycle = mRouteLoop ? length : 2.0 * length;
    mRouteDist = fmod(mRouteDist + distStep + cycle, cycle);
    const bool back = mRouteDist > length;
    const double dist = back ? cycle - mRouteDist : mRouteDist;

    const auto to = std::upper_bound(mRoute.begin() + 1, mRoute.end() - 1, dist,
                                     [](double d, const RoutePoint &p) { return d < p.dist; });
    const auto from = to - 1;
    const double part = (dist - from->dist) / (to->dist - from->dist);
    lat = from->lat + part * (to->lat - from->lat);
    lon = from->lon + part * (to->lon - from->lon);
    alt = from->alt + part * (to->alt - from->alt);
    course = to->course + (back ? 180.0 : 0.0);
}

// The position jumps every second, as between houses
void VirtualPlant::gnssError()
{
    if (timeS >= mGnssErrTime) {
        auto error = []() { return (QRandomGenerator::global()->generateDouble() - 0.5) * 50.0; };
        mGnssErrTime = timeS + 1.0;
        mGnssErrNorth = error();
        mGnssErrEast = error();
    }
    lat += mGnssErrNorth / M_PER_DEG;
    lon += mGnssErrEast / eastPerDeg(lat);
    gnssAcc = qMax(gnssAcc, 25.0);
}

void VirtualPlant::step(double dt)
{
    if (mRoute.isEmpty()) {
        for (int i = 0;i < 60;i++) {
            const double a = i / 60.0 * 2.0 * M_PI;
            addRoutePoint(GNSS_LAT + 150.0 * sin(a) / M_PER_DEG, GNSS_LON + 150.0 * cos(a) / eastPerDeg(GNSS_LAT), GNSS_ALT, 0.0);
        }
        startRoute();
    }

    const double speedLast = speed; // Before the ride changes a forced one
    timeS += dt;
    mControlAgeS += dt;
    appDisabledS -= dt;

    updateRider(dt);
    updateInputs();

    double omegaE = erpm / 60.0 * 2.0 * M_PI;
    double backEmf = omegaE * motorLambda;
    double vMax = mVBusFilt * mMc->getParamDouble("l_max_duty") / sqrt(3.0);

    // Limits as in mc_interface: temperature, battery cutoff and ERPM. The bus
    // voltage is filtered, so that the sag does not make the limits oscillate.
    double tempScale = 1.0 - qMax(fade(tempFet, mMc->getParamDouble("l_temp_fet_start"),
                                       mMc->getParamDouble("l_temp_fet_end")),
                                  fade(tempMotor, mMc->getParamDouble("l_temp_motor_start"),
                                       mMc->getParamDouble("l_temp_motor_end")));
    double battScale = fade(mVBusFilt, mMc->getParamDouble("l_battery_cut_end"),
                            mMc->getParamDouble("l_battery_cut_start"));
    double iMax = mMc->getParamDouble("l_current_max") * tempScale * battScale;
    double iMin = mMc->getParamDouble("l_current_min") * tempScale;

    // The limits apply to motoring and braking, also in reverse
    double iqReq = requestedIq();
    double iqNew = backEmf >= 0.0 ? qBound(iMin, iqReq, iMax) : qBound(-iMax, iqReq, -iMin);
    if ((erpm > mMc->getParamDouble("l_max_erpm") && iqNew > 0.0) ||
            (erpm < mMc->getParamDouble("l_min_erpm") && iqNew < 0.0)) {
        iqNew = 0.0;
    }

    // Voltage limit, which gives the top speed
    iqNew = qBound((-vMax - backEmf) / motorR, iqNew, (vMax - backEmf) / motorR);

    // Input current limit
    double iInNew = 1.5 * (motorR * iqNew + backEmf) * iqNew / vBus;
    double iInMax = mMc->getParamDouble("l_in_current_max");
    double iInMin = mMc->getParamDouble("l_in_current_min");
    if (iInNew > iInMax || iInNew < iInMin) {
        iqNew *= (iInNew > iInMax ? iInMax : iInMin) / iInNew;
    }

    // Under- and overvoltage faults, or one set from the terminal
    int faultNew = faultForced;
    if (faultNew == FAULT_CODE_NONE && vBus < mMc->getParamDouble("l_min_vin")) {
        faultNew = FAULT_CODE_UNDER_VOLTAGE;
    } else if (faultNew == FAULT_CODE_NONE && vBus > mMc->getParamDouble("l_max_vin")) {
        faultNew = FAULT_CODE_OVER_VOLTAGE;
    }

    // As in the firmware: the short holds the fault until the back-EMF is below the input voltage, unless
    // the fault is released, and is only used when the abs max current covers the peak when it starts
    if (shorted && sqrt(3.0) * fabs(backEmf) < 0.9 * vBus) {
        shorted = false;
    }
    if (faultNew == FAULT_CODE_NONE && shorted &&
            !(mMc->getParamInt("m_fault_short_release") & faultShortBit(fault))) {
        faultNew = fault;
    }
    if (faultNew != FAULT_CODE_NONE && faultNew != fault) {
        double ldConf = mMc->getParamDouble("foc_motor_l") - 0.5 * mMc->getParamDouble("foc_motor_ld_lq_diff");
        shorted = mMc->hasParam("m_fault_short_phases") &&
                (mMc->getParamInt("m_fault_short_phases") & faultShortBit(faultNew)) &&
                2.0 * mMc->getParamDouble("foc_motor_flux_linkage") <= mMc->getParamDouble("l_abs_current_max") * ldConf;
    }
    if (faultNew == FAULT_CODE_NONE) {
        shorted = false;
    }
    fault = faultNew;

    if (fault == FAULT_CODE_NONE) {
        id = 0.0;
        iq = iqNew;
        vq = motorR * iq + backEmf;
        vd = -omegaE * motorL * iq;
    } else {
        // Switched off phases rectify through the body diodes when the back-EMF exceeds the input voltage. The
        // diodes are a voltage of 2 / pi * vBus against the current, the fundamental of six-step, which is a
        // resistance of that voltage over the current in series with the motor. Steady state, iterated from the
        // last step as the resistance depends on the current.
        double ld = motorL - 0.5 * motorLdLqDiff;
        double lq = motorL + 0.5 * motorLdLqDiff;
        double vDiode = shorted ? 0.0 : 2.0 / M_PI * vBus;
        double iAbs = fabs(backEmf) > vDiode ? qMax(hypot(id, iq), 1.0) : 0.0;
        id = iq = 0.0;
        if (iAbs > 0.0) {
            for (int i = 0;i < 20;i++) {
                double rt = motorR + vDiode / iAbs;
                double den = rt * rt + omegaE * omegaE * ld * lq;
                iq = -backEmf * rt / den;
                id = -backEmf * omegaE * lq / den;
                iAbs = 0.5 * iAbs + 0.5 * hypot(id, iq);
            }
        }
        double k = iAbs > 0.0 ? vDiode / hypot(id, iq) : 0.0;
        vd = -k * id;
        vq = iAbs > 0.0 ? -k * iq : backEmf;
    }
    duty = vq / (vBus / sqrt(3.0));
    iIn = 1.5 * (vd * id + vq * iq) / vBus;

    // Hall sensors are used below the sensorless ERPM
    double torqueFactor = 1.0;
    if (mMc->getParamEnum("foc_sensor_mode") == 2 &&
            fabs(erpm) < mMc->getParamDouble("foc_sl_erpm")) {
        torqueFactor = hallTorqueFactor();
    }

    // Vehicle
    double wheelR = qMax(0.01, mMc->getParamDouble("si_wheel_diameter")) / 2.0;
    double torque = 1.5 * mMc->getParamInt("si_motor_poles") / 2.0 *
            (motorLambda * iq - motorLdLqDiff * id * iq) * torqueFactor;
    double force = motorCount * torque * mMc->getParamDouble("si_gear_ratio") / wheelR;
    double drag = ROLL_RES * mass * GRAVITY * tanh(speed / 0.1) +
            0.5 * AIR_DENSITY * DRAG_AREA * speed * fabs(speed) + mass * GRAVITY * sin(slope);
    accel = (force - drag) / mass;
    speed += accel * dt;
    erpm = speed * erpmPerSpeed();

    angleE = fmod(angleE + erpm / 60.0 * 2.0 * M_PI * dt + 2.0 * M_PI, 2.0 * M_PI);
    tacho += erpm / 60.0 * 6.0 * dt;
    tachoAbs += fabs(erpm) / 60.0 * 6.0 * dt;
    dist += speed * dt;
    distAbs += fabs(speed) * dt;
    odometer += fabs(speed) * dt;

    // Battery and counters, per controller like the firmware
    double cap = qMax(0.1, mMc->getParamDouble("si_battery_ah"));
    soc = qBound(0.0, soc - packCurrent() * dt / 3600.0 / cap, 1.0);
    mVBusForced = false;
    double v = 0.0;
    for (int i = 0;i < int(packCells);i++) {
        v += cellVoltage(i);
    }
    vBus = qMax(1.0, v);
    mVBusFilt += (vBus - mVBusFilt) * qMin(1.0, dt / 0.1);

    if (iIn >= 0.0) {
        ah += iIn * dt / 3600.0;
        wh += iIn * vBus * dt / 3600.0;
    } else {
        ahCharged -= iIn * dt / 3600.0;
        whCharged -= iIn * vBus * dt / 3600.0;
    }

    // First order thermal models
    tempMotor += dt * (1.5 * motorR * (id * id + iq * iq) - (tempMotor - AMBIENT) / 1.2) / 200.0;
    tempFet += dt * (1.5 * 0.003 * (id * id + iq * iq) + 1.5 - (tempFet - AMBIENT) / 1.5) / 80.0;

    const double latLast = lat, lonLast = lon, altLast = alt;
    gnssAcc = GNSS_ACC;
    if (!std::isfinite(mLogNow.at(LAT)) || !std::isfinite(mLogNow.at(LON))) {
        routeStep(speedLast * dt);
    }

    playStep(dt);
    for (int i = 0;i < outputs.size();i++) {
        setOutput(i, std::isfinite(forced.at(i)) ? forced.at(i) : mLogNow.at(i));
    }

    // Turns within some meters, and not with more than 4 m/s^2 to the side
    const double turn = remainder((90.0 - course) * M_PI / 180.0 - heading, 2.0 * M_PI);
    const double turnMax = 4.0 / qMax(fabs(speed), 0.1);
    turnRate = qBound(-turnMax, turn * fabs(speed) / 8.0, turnMax);
    heading = fmod(heading + turnRate * dt, 2.0 * M_PI);

    gnssAge = gnss == GNSS_OFF ? gnssAge + dt : 0.1;
    if (gnss == GNSS_POOR) {
        gnssError();
    } else if (gnss == GNSS_OFF) {
        lat = latLast;
        lon = lonLast;
        alt = altLast;
    }

    // Statistics like update_stats in the firmware, for the whole vehicle
    double power = fabs(iIn * vBus * motorCount);
    double current = fabs(iq) * motorCount;
    statTime += dt;
    statSpeedSum += fabs(speed) * dt;
    statPowerSum += power * dt;
    statCurrSum += current * dt;
    statFetSum += tempFet * dt;
    statMotorSum += tempMotor * dt;
    statSpeedMax = qMax(statSpeedMax, fabs(speed));
    statPowerMax = qMax(statPowerMax, power);
    statCurrMax = qMax(statCurrMax, current);
    statFetMax = qMax(statFetMax, tempFet);
    statMotorMax = qMax(statMotorMax, tempMotor);
}
