---
title: BMS Data
keywords: bms, battery, cell voltage, cells, balancing, balance, soc, state of charge, soh, charge, charging, temperature, unbalanced, weak cell, no bms data, zero current offset, reset ah counter
sources: vesc_tool mobile/BMS.qml, vesc_tool pages/pagebms.cpp, bldc bms.c bms_process_cmd, vesc_express main/bms.c bms_process_cmd
---

# BMS Data

Shows the cells, temperatures and energy counters of a VESC-based BMS, and controls balancing and charging.

## How to use it

1. Connect to the BMS, or to a controller that has the BMS on its CAN-bus.
2. On a motor controller, set **BMS Type** in **Motor Settings > General > BMS** to **VESC BMS**.
3. Turn on **BMS** at **LIVE** in the toolbar on the right.

## At the top

| Value | Meaning |
|---|---|
| Pack | Voltage of the whole battery |
| Current | Current, negative while charging |
| SoC | State of charge |
| Min-Max | Difference between the highest and the lowest cell in mV |

A **Min-Max** of a few mV is good. A large one means that the battery is not balanced, or that a cell is weak. Look at it with no load, as the voltages also differ under load.

## Cells

- A striped cell with **BAL** is being balanced: some of its energy is removed until the others catch up.
- **MIN** marks the lowest cell when the difference is 50 mV or more.
- The scale goes from 3.0 to 4.2 V, or around the cells when they are outside of that.

If the same cell is the lowest when the battery is empty and the highest when it is full, that cell has less capacity than the others. Balancing does not help against that.

## Temperatures

Orange is from 45 °C and red from 55 °C. **N/A** is a sensor that is not connected.

## Other values

- **Input Current** is a second measurement of the current. Not every BMS has it, and it shows 0 then.
- **Charge Voltage** is the voltage at the charge port, so it is close to 0 without a charger.
- **Counters** are Ah and Wh since they were reset. **Charged Total** and **Discharged Total** cannot be reset from here.

## The buttons

They act at once, without asking.

| Button | What it does |
|---|---|
| Balance > Balance On, Balance Off | Allows or stops balancing. The BMS decides which cells need it. |
| Charging > Allow Charging, Disable Charging | Allows or blocks charging |
| ... > Reset Ah Counter, Reset Wh Counter | Sets the counter to 0 |
| ... > Zero Current Offset | Makes the current right now the new 0. Not every BMS has this. |

Only use **Zero Current Offset** when no current flows, with no load and no charger. Otherwise all currents, and the energy counters that come from them, are wrong afterwards.

## Problems

- **No Data**: **BMS** is off in the toolbar, or nothing is connected.
- **Pack shows 0 V and there are no cells**: the controller gets nothing from the BMS. Check **BMS Type**, the wiring and the baud rate, see [CAN troubleshooting](../can/troubleshooting.md).
- **The buttons do nothing**: a motor controller only passes them on when **BMS Type** is **VESC BMS** and it hears from the BMS.

Making your own BMS visible here is described in [BMS messages](../can/bms.md).
