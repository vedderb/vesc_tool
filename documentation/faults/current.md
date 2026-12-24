---
title: Current and gate driver faults
keywords: abs over current, absolute maximum current, overcurrent, over current, current spike, cuts out under load, motor stops at full throttle, stops when accelerating, drv, drv8301, gate driver, maxim ph, phase current sensor, short circuit, broken mosfet, current sensor, offset, unbalanced currents, phase filter, brk, motor wires, blown
sources: bldc motor/mc_interface.c FAULT_CODE_ABS_OVER_CURRENT l_slow_abs_current HW_RESET_DRV_FAULTS HW_MAX_CURRENT_OFFSET MCCONF_MAX_CURRENT_UNBALANCE_RATE FAULT_CODE_BRK, bldc motor/mcpwm_foc.c control_current_pf_fault, bldc terminal.c drv8301_faults, vesc_tool vescinterface.cpp l_abs_current_max, res/config parameters_mcconf.xml l_abs_current_max foc_phase_filter_disable_fault
---

# Current and gate driver faults

## ABS over current

The motor current was above **Absolute Maximum Current**. The controller normally keeps the current at **Motor Current Max**, so this means that it lost control of the current for a moment. Raising the limit hides the cause and can destroy the controller.

First look at the values in **Terminal > Print Faults**:

| When it happens | Common causes |
|---|---|
| With full throttle, also at low speed | **Absolute Maximum Current** is too close to **Motor Current Max**. Set it to about 1.5 times the motor current, or the brake current if that is higher. |
| When starting, or at low speed | Wrong angle from the hall sensors or encoder, or wrong motor parameters. See [encoder troubleshooting](../encoders/troubleshooting.md). |
| At high speed, or in field weakening | Wrong motor parameters, too much field weakening, or a zero vector frequency that is too low for the speed |
| When the wheel slips or hits something | A sudden change of the speed. More room between the two limits helps. |
| At random, also with low current | A loose motor wire or connector, damaged insulation, or a damaged current sensor |

What to do:

1. Run the motor detection again, with the motor cold and free to turn. This is the most common fix.
2. Check the motor wires and connectors. Move them while the motor runs slowly without load.
3. Record the fault with **T Fault** in [Sampled Data](../data-analysis/sampled-data.md). A current that swings more and more before the fault is a control problem. A single jump is a short, a bad contact or a wrong angle.

**Slow ABS Current Limit** makes the fault less sensitive, as it uses the filtered current. VESC Tool warns about it, as it greatly increases the risk of permanent damage to the controller.

## DRV

What it means depends on the controller.

**VESC Maxim and Maxim+ with PH in the hardware name**, such as Maxim_120_PH: the fault comes from the current sensors of the phases. They report that they do not work properly, so the measured current cannot be trusted, and the motor is stopped. It is not a sign of a short in the motor or its wires. Turn the power off and on again. If the fault comes back, also with the motor disconnected, the controller is most likely damaged. No other VESC Labs controller has this fault.

**Other controllers**: the gate driver, which switches the MOSFETs, found a problem and switched them off. Common reasons are a short between the motor wires or from a wire to the motor housing, and a broken MOSFET.

1. Turn off the power, disconnect the motor, and turn it on again.
2. If the fault is there without a motor, the controller is most likely damaged.
3. If it is gone, look for damaged wires and connectors, and for a short from a motor wire to the housing.

On controllers with a driver chip such as DRV8301 the list of faults has a line with what the chip reported, and the controller tries to reset it each time the **Fault Stop Time** has passed.

## BRK

The overcurrent protection in the hardware has switched off the MOSFETs. No VESC Labs controller has it, and only a few others. The causes are as for DRV with a gate driver. It stays active until the controller is restarted.

## High offset current sensor

`HIGH_OFFSET_CURRENT_SENSOR_1`, `_2` and `_3`: the sensor does not read close to zero without current. The controller checks this with FOC after it has measured the offsets.

- If the motor was turning when the controller started, stop it and restart the controller.
- Do **Measure Offsets** in **Motor Settings > FOC > Offsets** with the motor standing still.
- If it comes back, the current sensor or its circuit is damaged.

## Unbalanced currents

The currents in the three motor wires always add up to zero. This fault comes when the measured ones do not for more than about 30 % of the time. A current sensor is then damaged, disconnected or has a wrong offset. Try **Measure Offsets** first.

This needs three current sensors, which all VESC Labs controllers have.

## Phase filter

The voltage that was measured at the motor differs from the one that the controller wanted to give by more than 5 % of **Maximum Input Voltage**. This points to the voltage measurement or the power stage, but some motors trigger it without a problem.

It is off by default, with **Disable Phase Filter Fault Code** in **Motor Settings > FOC > Filters**. It needs phase filters, which all VESC Labs controllers have.
