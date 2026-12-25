---
title: Realtime Data
keywords: realtime data, live data, rt data, current, battery current, motor current, duty cycle, erpm, rpm, temperature, fault, voltage, power, watt hours, amp hours, tachometer, rotor position, encoder check, observer, log, csv, record, no data, streaming
sources: vesc_tool pages/pagertdata.cpp, vescinterface.cpp openRtLogFile, bldc comm/commands.c COMM_GET_VALUES, bldc main.c periodic_thread
---

# Realtime Data

Shows currents, speed, temperatures and faults while the motor runs. Use it to check a new setup, to see what limits the power, and to record a test.

## How to use it

1. Connect to the controller.
2. Turn on **RT** at **LIVE** in the toolbar on the right. **Streaming** and the real rate show at the top right.
3. Run the motor.
4. Press a name above the plot to hide that line, and again to show it.

The plots keep the latest 500 readings.

## The values

| Value | Meaning |
|---|---|
| Power | Voltage times battery current |
| Duty | Part of the battery voltage that goes to the motor. When it reaches the maximum duty cycle, the motor cannot run faster without field weakening. |
| ERPM | Electrical speed. Divide by the number of pole pairs, which is half the number of magnets, to get RPM. |
| Battery current | Positive when power is taken from the battery, negative when the motor brakes and charges it |
| Motor current | Positive when the motor drives, negative when it brakes. It is much higher than the battery current at low speed, and that is normal. |
| MOSFET, Motor | Temperatures. The end of the bar is marked from where the temperature limit starts (**Motor Settings > General > Temperature**). The current for acceleration starts to go down [a bit before the mark](../faults/temperature.md). |
| Fault | The fault right now, or **None** |
| Volts in | Voltage at the controller |
| Ah and Wh drawn, charged | Energy from and back to the battery |
| Tach | Counts 6 steps per electrical revolution, and backwards when the motor turns backwards |
| Tach abs | The same, but always counts up |

The currents are averages since the previous reading, so a short peak looks smaller than it is or is not seen at all. Use [Sampled Data](sampled-data.md) for those.

A fault can disappear before you see it. **Terminal > Print Faults** lists the faults since the controller started, with the values when they happened. See [faults](../faults/README.md).

## The tabs

- **Current**: battery and motor current on the left axis, duty cycle on the right, where 1.0 is 100 %.
- **Temperature**: MOSFET on the left axis, motor on the right. **MOSFET 1** to **3** show only on hardware that measures each phase.
- **RPM**: the speed in ERPM.
- **FOC**: D and Q currents on the left axis, D and Q voltages on the right. Q current makes the torque. D current is close to 0 unless field weakening or MTPA is used.
- **Rotor Position**: see below.

## Rotor position

Choose what to plot. The controller sends it about 100 times per second, also when **RT** is off. The latest 1500 samples are kept. Press **Off** when you are done.

| Button | Shows | Use it to |
|---|---|---|
| Encoder | Angle from the encoder | Turn the motor by hand. The line should go smoothly from 0 to 360 degrees once per turn, without jumps. |
| Observer | Electrical angle that the controller calculates from currents and voltages. FOC only. | See if sensorless works. It is only valid while the motor turns. |
| Obs vs Enc | Difference between observer and encoder. FOC only. | Check offset, ratio and direction of the encoder. With the motor running it should stay close to 0. |
| Obs vs Hall | Difference between observer and hall sensors. FOC only. | Check the hall table. With the motor running it should stay around 0. |
| PID Pos | Position that the position controller uses | Check angle and direction before using position control |
| PID Error | Difference between the wanted and the real position | Tune the position controller |
| Inductance | Position from signal injection. BLDC only, so it is not there with firmware 8. | |

This is how **Encoder** looks when the motor is turned two turns by hand:

![The line of the encoder when it is good, with jumps, and with the wrong counts](img/encoder-lines.svg)

If **Obs vs Enc** goes round and round while the motor runs, the ratio or the direction of the encoder is wrong. If it stays at another angle than 0, the offset is wrong. Run the [encoder detection](../encoders/setup.md) again.

## Recording a log

1. Choose the folder in **Edit > Preferences > Paths > RT Data Log**.
2. Turn on **RT**. Also turn on **IMU** if you want the IMU in the log.
3. Press **Log** on the page. Press it again to stop.

Each press starts a new file with the date and time as its name. A row is written each time values arrive, so with **RT** off the file only gets the row with the names.

To look at it, go to [Log Analysis](log-analysis.md) and press **Source > Realtime > Open current**.

The file is a CSV file with semicolons between the columns, and the first row has the names. `ms_today` is the time of day in milliseconds in UTC, not in local time.

## Problems

- **Nothing shows**: **RT** is off, or nothing is connected.
- **The plot jumps back when zooming**: turn off **Auto**.
- **The motor temperature is wrong**: check **Motor Temperature Sensor Type** in **Motor Settings > General > Temperature**.
- **Speed and distance are wrong**: ERPM and Tach do not know the motor. The speed in km/h is calculated from **Motor Poles**, **Gear Ratio** and **Wheel Diameter** in **Motor Settings > Additional Info > Setup**.
