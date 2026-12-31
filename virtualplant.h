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

#ifndef VIRTUALPLANT_H
#define VIRTUALPLANT_H

#include <QVector>
#include "configparams.h"

/*
 * The hardware behind the Virtual VESC: a dual motor vehicle with a battery,
 * hall sensors and a rider with a remote. The motor, battery and hall
 * sensors have "true" values that detection measures, adjustable with the
 * sim terminal command. The motor and app configurations act as the
 * controller, so limits, input mappings and a wrong hall table behave like
 * on real hardware.
 *
 * Simplifications: the current controller is ideal up to the voltage limit,
 * id is 0 while it runs, the currents are steady state on faults and both
 * motors share the state of motor 1.
 */
class VirtualPlant
{
public:
    VirtualPlant(ConfigParams *mcConf, ConfigParams *appConf);

    void step(double dt);

    // True vehicle, as measured by detection and the BMS. The pack does not
    // follow si_battery_cells, so the wizards can measure it.
    double motorR, motorL, motorLdLqDiff, motorLambda, encOffset, hallOffset;
    double packCells, cellRes, soc, soh, packTemp, charge, mass;
    int hallAngle(int state) const;

    // Adjustable with sim set, in the units shown to the user. resetParams
    // also restores the rider, the fault, the cells and the values that are
    // forced, and stops the log.
    struct Param {
        const char *name;
        const char *unit;
        double scale; // To SI units
        double def;
        double min;
        double max;
        int decimals;
        double VirtualPlant::*value;
    };
    static const QVector<Param> params;
    void resetParams();

    // What the devices report can be forced, by hand or with the columns of a
    // log, to see what code does with it. NAN when not forced.
    static const QVector<Param> outputs;
    QVector<double> forced; // In SI units
    // Plays a log over and over. Returns the number of columns that it can use.
    int play(const QByteArray &csv);
    bool isPlaying() const { return !mLog.isEmpty(); }
    bool moved; // The log had a new position in the last step
    double course; // Where the front points, in degrees from the north

    // The vehicle drives along the positions of a log, and back again when it is not a round trip. Returns the number of
    // positions, and keeps the route when there are too few.
    int setRoute(const QByteArray &csv);
    bool hasRoute() const { return !mRoute.isEmpty(); }

    // MANUAL is only for the display, which gets its position from the sim gnss command
    enum Gnss {GNSS_GOOD, GNSS_POOR, GNSS_OFF, GNSS_MANUAL}; // Same order as the names of the sim terminal command
    Gnss gnss;
    double gnssAcc, gnssAge; // In m and s
    double hdop() const { return gnssAcc / 4.0; } // As in the logs of the firmware

    static constexpr int motorCount = 2;
    static constexpr int maxCells = 32;

    // Rider and remote
    enum Scenario {CRUISE, HILL, STOPGO, IDLE}; // Same order as the names of the sim terminal command
    Scenario scenario;
    double throttleOverride; // NAN when the rider is in control
    double inputPolledS; // Last poll of the decoded input, sweeps the throttle

    // Direct control from VESC Tool, expires after a second
    enum Control {CTRL_NONE, CTRL_CURRENT, CTRL_BRAKE, CTRL_DUTY, CTRL_RPM};
    void setControl(Control mode, double value);
    void alive() { mControlAgeS = 0.0; }
    double appDisabledS;

    int fault; // mc_fault_code, the motor is off when set
    bool shorted; // The phases are shorted on the fault, see m_fault_short_phases
    int faultForced;
    QVector<double> cellOverride; // NAN when not overridden

    // State
    double timeS, speed, erpm, id, iq, vd, vq, duty, vBus, iIn;
    double tempFet, tempMotor, angleE;
    double ah, ahCharged, wh, whCharged, tacho, tachoAbs, dist, distAbs, odometer;
    double slope, heading, turnRate, lat, lon, alt, accel;
    double throttle, ppmPulse, adc1, adc2, decodedPpm, decodedAdc, decodedAdc2, decodedChuk;

    // Statistics as in COMM_GET_STATS
    double statTime, statSpeedSum, statSpeedMax, statPowerSum, statPowerMax;
    double statCurrSum, statCurrMax, statFetSum, statFetMax, statMotorSum, statMotorMax;
    void resetStats();

    double cellVoltage(int cell) const;
    bool cellBalancing(int cell) const;
    double packTempNow() const { return packTemp + (tempFet - 22.0) * 0.3; } // Warms up a bit with the electronics
    double packCurrent() const { return iIn * motorCount - charge; }
    double iMotor() const { return vq < 0.0 ? -iq : iq; } // As reported by the firmware

private:
    ConfigParams *mMc;
    ConfigParams *mApp;
    Control mControl;
    double mControlValue;
    double mControlAgeS;
    double mRpmInt;
    double mSweepStartS;
    double mVBusFilt;
    QVector<QVector<double>> mLog; // Rows with the time and one value for each output
    double mLogTime;
    int mLogRow;
    QVector<double> mLogNow;
    QVector<double> mBefore; // What the outputs were before they were forced, or NAN
    bool mVBusForced;

    struct RoutePoint { double dist, lat, lon, alt, course; }; // Distance from the start, and course from the point before
    QVector<RoutePoint> mRoute;
    bool mRouteLoop;
    double mRouteDist;
    double mGnssErrTime, mGnssErrNorth, mGnssErrEast;

    double erpmPerSpeed() const;
    double hallTorqueFactor() const;
    void updateRider(double dt);
    void updateInputs();
    double requestedIq();
    void setOutput(int output, double value);
    void playStep(double dt);
    void addRoutePoint(double latNew, double lonNew, double altNew, double spacing);
    void startRoute();
    void routeStep(double distStep);
    void gnssError();
};

#endif // VIRTUALPLANT_H
