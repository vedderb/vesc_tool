---
title: Faults overview
keywords: fault, fault code, error, error code, motor stops, cuts out, shuts off, stops while riding, stops at full throttle, stops when accelerating, red led, blink, blinking, print faults, fault list, what does the fault mean, fault stop time, safe start, freewheel, short phases
sources: bldc datatypes.h FAULT_CODE_THROTTLE_RANGE, bldc motor/mc_interface.c mc_interface_fault_stop fault_stop_thread fault_short_bit m_ignore_iterations, bldc main.c led_thread, bldc terminal.c terminal_add_fault_data FAULT_VEC_LEN, vesc_tool mainwindow.cpp on_actionTerminalPrintFaults_triggered, pages/pagertdata.cpp faultValue, res/config parameters_mcconf.xml m_fault_stop_time_ms m_fault_short_phases l_additional_faults
---

# Faults

A fault stops the motor to protect the controller, the motor or the battery. The name of the fault says what was measured, and the pages here say what usually causes it.

## See which fault it was

**Terminal > Print Faults** lists the faults since the controller was powered on, with the values when they happened. Do this before turning off the power, as the list is lost then.

| Line in the list | What it is |
|---|---|
| Fault | The name of the fault |
| Motor | 1 or 2, on controllers with two motors |
| Current, Current filtered | Motor current in A, right then and averaged over a short time |
| Voltage | Input voltage in V |
| Duty | Duty cycle, from -1 to 1. Near 1 the motor is at its highest speed for that voltage. |
| RPM | Speed in ERPM |
| Cycles running | Control cycles since the motor was started. A low number means that it stopped right at the start. |
| Temperature | Temperature of the MOSFETs in °C |

- The list has the last 20 faults. Before firmware 8.00 it starts over after 20, so it can be short or empty although there were many.
- A new fault is not listed while another one is active. The first one is the one to look for.
- [Realtime Data](../data-analysis/realtime-data.md) shows the fault while it is active.
- To see the currents and voltages just before the fault, use **T Fault** in [Sampled Data](../data-analysis/sampled-data.md).
- The fault code can be read over CAN with a [long packet](../can/long-packets.md). It is not in the status messages.

## The red LED blinks

The red LED blinks the code of the fault while it is active, then makes a pause and starts again. Count the blinks between two pauses:

![The red LED with four blinks, a pause and four blinks](img/led-blinks.svg)

| Blinks | Fault |
|---|---|
| 1 | Over voltage |
| 2 | Under voltage |
| 3 | DRV, the gate driver, or the current sensors on VESC Maxim PH and Maxim+ PH |
| 4 | ABS over current |
| 5 | Over temp FET |
| 6 | Over temp motor |

For more blinks see the code in the table with all faults below. Controllers with two motors blink the code of motor 1, make a pause, and blink the code of motor 2. On VESC Classic, Classic+, Duet, Duet XS and Minim the light in the power button blinks red in the same way. Fast blinking without a pause means [flash corruption](other.md#flash-corruption).

## What happens at a fault

1. All MOSFETs are switched off, so that the motor rolls freely. At high speed it can still brake, when the motor gives a higher voltage than the battery.
2. Commands are ignored until the cause has been gone for the **Fault Stop Time**, which is 500 ms by default.
3. The motor can run again. With **Safe Start** on **Regular** in the PPM or ADC app, the throttle first has to go back to zero.

**Short Phases on Fault** brakes with the motor instead of letting it roll, for over voltage, overspeed and encoder faults. It only works on motors with high inductance, and it can lock a wheel at low speed. Read its help text before using it.

## It stops without a fault

When the list is empty, the controller did not stop because of a fault. Common reasons:

- **The power was cut.** The BMS or a loose connector does that. The controller restarts, and the list is empty for that reason.
- **No commands.** The motor is released when no command has arrived for the time in **App Settings > General > Timeout**. This happens when a remote loses its connection.
- **A limit.** The current is lowered at a low battery voltage, at high temperature and near **Max ERPM**. See [voltage](voltage.md) and [temperature](temperature.md).

## All faults

| Code | Fault | Page |
|---|---|---|
| 0 | `NONE` | No fault |
| 1 | `OVER_VOLTAGE` | [Voltage](voltage.md#over-voltage) |
| 2 | `UNDER_VOLTAGE` | [Voltage](voltage.md#under-voltage) |
| 3 | `DRV` | [Current](current.md#drv) |
| 4 | `ABS_OVER_CURRENT` | [Current](current.md#abs-over-current) |
| 5 | `OVER_TEMP_FET` | [Temperature](temperature.md#over-temp-fet) |
| 6 | `OVER_TEMP_MOTOR` | [Temperature](temperature.md#over-temp-motor) |
| 7 | `GATE_DRIVER_OVER_VOLTAGE` | [Voltage](voltage.md#gate-driver-voltage) |
| 8 | `GATE_DRIVER_UNDER_VOLTAGE` | [Voltage](voltage.md#gate-driver-voltage) |
| 9 | `MCU_UNDER_VOLTAGE` | [Voltage](voltage.md#supply-of-the-electronics) |
| 10 | `BOOTING_FROM_WATCHDOG_RESET` | [Other](other.md#booting-from-watchdog-reset) |
| 11 | `ENCODER_SPI` | [Encoder](../encoders/troubleshooting.md#encoder-spi) |
| 12 | `ENCODER_SINCOS_BELOW_MIN_AMPLITUDE` | [Encoder](../encoders/troubleshooting.md#sin-cos-amplitude) |
| 13 | `ENCODER_SINCOS_ABOVE_MAX_AMPLITUDE` | [Encoder](../encoders/troubleshooting.md#sin-cos-amplitude) |
| 14 | `FLASH_CORRUPTION` | [Other](other.md#flash-corruption) |
| 15 | `HIGH_OFFSET_CURRENT_SENSOR_1` | [Current](current.md#high-offset-current-sensor) |
| 16 | `HIGH_OFFSET_CURRENT_SENSOR_2` | [Current](current.md#high-offset-current-sensor) |
| 17 | `HIGH_OFFSET_CURRENT_SENSOR_3` | [Current](current.md#high-offset-current-sensor) |
| 18 | `UNBALANCED_CURRENTS` | [Current](current.md#unbalanced-currents) |
| 19 | `BRK` | [Current](current.md#brk) |
| 20 | `RESOLVER_LOT` | [Encoder](../encoders/troubleshooting.md#resolver-faults) |
| 21 | `RESOLVER_DOS` | [Encoder](../encoders/troubleshooting.md#resolver-faults) |
| 22 | `RESOLVER_LOS` | [Encoder](../encoders/troubleshooting.md#resolver-faults) |
| 23 | `FLASH_CORRUPTION_APP_CFG` | [Other](other.md#settings-lost-flash-corruption-app-cfg-and-mc-cfg) |
| 24 | `FLASH_CORRUPTION_MC_CFG` | [Other](other.md#settings-lost-flash-corruption-app-cfg-and-mc-cfg) |
| 25 | `ENCODER_NO_MAGNET` | [Encoder](../encoders/troubleshooting.md#no-magnet-and-magnet-too-strong) |
| 26 | `ENCODER_MAGNET_TOO_STRONG` | [Encoder](../encoders/troubleshooting.md#no-magnet-and-magnet-too-strong) |
| 27 | `PHASE_FILTER` | [Current](current.md#phase-filter) |
| 28 | `ENCODER_FAULT` | [Encoder](../encoders/troubleshooting.md#encoder-fault) |
| 29 | `LV_OUTPUT_FAULT` | [Voltage](voltage.md#supply-of-the-electronics) |
| 30 | `ENCODER_SLIP` | [Encoder](../encoders/troubleshooting.md#encoder-slip) |
| 31 | `OVERSPEED` | [Other](other.md#overspeed-underspeed-and-abs-overspeed) |
| 32 | `UNDERSPEED` | [Other](other.md#overspeed-underspeed-and-abs-overspeed) |
| 33 | `ABS_OVERSPEED` | [Other](other.md#overspeed-underspeed-and-abs-overspeed) |
| 34 | `THROTTLE_RANGE` | [Other](other.md#throttle-range) |

In the firmware and in the list the names start with `FAULT_CODE_`. Older firmware has fewer codes, but the numbers are the same.
