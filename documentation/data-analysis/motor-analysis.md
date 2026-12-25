---
title: Motor Analysis
keywords: motor analysis, motor comparison, compare motors, efficiency, losses, copper loss, kv, top speed, required voltage, field weakening, mtpa, gearing, gear ratio, range, wh/km, torque, power, propeller, sweep, motor calculator
sources: vesc_tool pages/pagemotorcomparison.cpp, pages/pagemotorcomparison.h MotorData, res/qml/Examples/MotorComparisonModel.qml
---

# Motor Analysis

Calculates how a motor behaves from its configuration: efficiency, losses, currents, and the voltage it needs. Use it to choose a gear ratio, to compare two motors, or to see if a battery voltage is high enough. **Nothing runs**, so it is safe to try anything.

## Before you start

The result is only as good as the motor configuration. These settings are used:

| Setting | Where |
|---|---|
| Motor Resistance (R), Motor Inductance (L), Motor Inductance Difference (Lq - Ld), Motor Flux Linkage (λ) | **Motor Settings > FOC > General**. The motor detection sets them. |
| Motor Poles | **Motor Settings > Additional Info > Setup**. This is the number of magnets, not of pole pairs. If it is wrong, nearly everything here is wrong. |
| Motor No Load Current | The same place. Losses that are there without load. If it is 0, the efficiency at low load looks too good. |
| Wheel Diameter | The same place. Only for km/h and Wh/km. |
| Saturation Model Lq0 and the settings after it | **Motor Settings > FOC > Advanced**. The packages for saturation detection set them. With them the inductances change with the current. |

## How to use it

1. Under **Motor A**, choose the configuration: **Local** is the one in VESC Tool now, and **File** is a motor configuration saved as XML. The button with the motor next to the path of the file is not needed for that: it loads the file as the motor configuration of VESC Tool, in place of the one that is there.
2. Set the gearing. The button next to it gets it from the configuration.
3. Do the same under **Motor B** if you want to compare.
4. Choose a sweep, see below, and press **Run**.
5. Select one or more rows in the table of the motor, for example **Efficiency**. Hold Ctrl to select several. Only selected rows are plotted.
6. Press the right mouse button in the plot and drag. The tables show all values at that point.

With **Live Update** on, the plot follows all changes. **Scale** in the table multiplies a value, so that it can be seen next to a larger one.

## The sweeps

Torque and RPM are after the gearing, so at the wheel or the propeller.

| Sweep | Changes | Fixed | Use it for |
|---|---|---|---|
| Torque | Torque from 0 | RPM | Efficiency at one speed |
| RPM | RPM from 0 | Torque | Efficiency and needed voltage over the speed |
| RPM/Power | RPM from the start RPM | Power | The best gearing for a certain power |
| Exp | RPM from 0 | Power at the end RPM, exponent, base torque, start RPM | Propellers, and vehicles with air resistance |
| VBus | Torque from 0 | Bus voltage | The RPM that the motor reaches at a voltage |
| VB+FW | Torque from 0 | RPM and bus voltage | How field weakening helps at one speed |
| VB+RPM | RPM from 0 | Bus voltage and largest torque | The torque that is left at high speed |

For **Exp**, a propeller usually has only the exponent. A vehicle also has a base torque from rolling resistance. Below the start RPM, which is 500 by default, the load is only the base torque.

**Negative** also calculates negative torque or RPM, which is braking.

## Settings for each motor

- **Gearing**: motor turns for each turn of the output.
- **Gear Eff**: how much of the power gets through the gearing.
- **Motors**: motors that share the load.
- **FW**: largest field weakening current. In **VB+FW** and **VB+RPM** only as much as needed is used. In the other sweeps all of it is always used, so leave it at 0 there.
- **MTPA**: uses the saliency of the motor for more torque per ampere. It only makes a difference when Lq and Ld differ.
- **Temp Increase**: how much warmer the windings are than when the resistance was measured. The resistance goes up by about 0.39 % per °C.
- **Max RPM**: the sweep stops when the motor shaft reaches this.

## The values

| Value | Meaning |
|---|---|
| Efficiency | Power out divided by power in, from the controller output to after the gearing |
| Mot Loss Res | Losses in the resistance of the windings. They grow with the square of the current. |
| Mot Loss Other | Losses from the no load current. They grow with the speed. |
| iq, id, i_abs (per motor) | Motor currents. Compare **i_abs** with the maximum motor current. |
| VBus Min | Lowest battery voltage that is enough, with 5 % margin |
| Torque Out, RPM Out | After the gearing |
| Torque Shaft, RPM Shaft | At the shaft of each motor |
| wh/km | Energy per distance at this point |
| KV Noload (BLDC) | About the KV that a motor is sold with |

If **VBus Min** is higher than the voltage of your battery under load, the motor cannot do this point without field weakening.

## What is not included

- **Limits**: the current, power and temperature limits of the configuration are not used. The plot can show a torque that the controller would never give.
- **Losses in the controller**.
- **Heating**: the motor does not get warmer during a sweep. A point that looks fine can still overheat the motor after some time.
- **Eddy currents**: all losses except those in the resistance are taken as a constant torque. Very fast motors can lose more.

## Your own load

The **Script** tab runs a QML file that decides RPM and torque for each point, for example from the speed and weight of a vehicle. Start from the example **MotorComparisonModel.qml** under **VESC Dev Tools > QML Scripting > Examples**, which explains each function. Save it as a file, choose it here and press the play button next to it.

## Problems

- **The plot is empty**: no row is selected in the tables.
- **Could not load motor 1 configuration**: **File** is chosen, but the path is not a motor configuration.
- **Maximum motor shaft RPM exceeded**: raise **Max RPM**, or lower the RPM or the gearing.
- **The efficiency is far too low or the voltage far too high**: check **Motor Poles**, and run the motor detection.
