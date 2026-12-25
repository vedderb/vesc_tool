---
title: Voltage faults
keywords: over voltage, overvoltage, under voltage, undervoltage, low battery, battery sag, voltage drop, regen, regenerative braking, full battery, bms cut off, power supply, minimum input voltage, maximum input voltage, battery cutoff, 3.3 v, 5 v, gate driver
sources: bldc motor/mc_interface.c mc_timer_isr_wrong_voltage m_gate_driver_voltage IS_LV_OUTPUT_FAULT, bldc irq_handlers.c PWR_CR_PLS_LEV7, res/config parameters_mcconf.xml l_min_vin l_max_vin l_battery_cut_start l_battery_regen_cut_start l_in_current_min
---

# Voltage faults

## Over voltage

The input voltage was above **Maximum Input Voltage**. The fault comes within a few control cycles, so a short spike is enough.

It nearly always happens when braking, as braking charges the battery:

- **The BMS stops charging.** The battery is full or too cold, the BMS disconnects it, and the energy has nowhere to go. The voltage then rises in an instant.
- **The battery is full.** Its voltage is close to the limit already.
- **There is no battery.** Most power supplies cannot take energy back. Set **Battery Current Max Regen** to 0 when testing with one.
- **A thin or long battery cable**, a loose connector or a blown fuse.

What to do:

1. Set **Battery Voltage Regen Cutoff Start** and **Battery Voltage Regen Cutoff End** so that the braking gets weaker before the battery is full, see the [picture](#under-voltage) below. By default they are at 1000 and 1100 V, which means that they are off.
2. Lower the magnitude of **Battery Current Max Regen** to what the battery and BMS accept.
3. Set **Maximum Input Voltage** a bit above the full battery, but never above what the controller is rated for.

With the regen cutoff the motor brakes less with a full battery. Have a mechanical brake.

## Under voltage

The input voltage was below **Minimum Input Voltage**.

- **The battery is empty, weak or cold.** Its voltage sags when much current is drawn. In the list of faults, compare the voltage with the one at rest.
- **The BMS or a fuse disconnected the battery.**
- **A loose connector or a thin cable.** The voltage drops with the current and comes back at once.
- **The power supply limits its current.** Raise its limit, or lower **Battery Current Max**.
- **The setting is too high** for the battery.

To avoid the sudden stop, set **Battery Voltage Cutoff Start** and **Battery Voltage Cutoff End** for the battery. Between them the battery current is lowered little by little, so that the motor gets weaker instead of stopping. Both have to be above **Minimum Input Voltage**.

They are the settings for the minimum battery voltage. **Minimum Input Voltage** only protects the controller, and can stay at its default.

The regen cutoff does the same for braking, when the battery is full. In the red parts there is a fault:

![The battery current between the lowest and the highest input voltage](img/battery-voltage.svg)

## Gate driver voltage

`GATE_DRIVER_OVER_VOLTAGE` and `GATE_DRIVER_UNDER_VOLTAGE`: the supply of the circuits that switch the MOSFETs is outside of its limits. No VESC Labs controller measures it, and only a few others. There is no setting for it, and it points to a problem in the hardware.

## Supply of the electronics

- `MCU_UNDER_VOLTAGE`: the 3.3 V supply of the processor fell below 2.9 V.
- `LV_OUTPUT_FAULT`: the protection of the low voltage output has tripped. No VESC Labs controller has it, and only a few others.

Disconnect everything that gets 3.3 V or 5 V from the controller, such as receivers, displays, lights and sensors, and connect them again one at a time. A short in a hall sensor or encoder cable also does this.
