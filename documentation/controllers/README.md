---
title: VESC Labs controllers
keywords: controllers, vesc labs, minim, classic, classic+, maxim, maxim+, pronto, duet, duet xs, which controller, which one, compare, differences, specifications, specs, data, dual motor, voltage, cells, battery, current, continuous, burst, power, kw, size, weight, dimensions, wi-fi, bluetooth, express, connector, 39-pin, 5 v, 12 v, hardware name
sources: bldc hwconf/vesc/minim/hw_minim_core.h HW_LIM_VIN, bldc hwconf/vesc/classic/hw_classic_core.h HW_LIM_VIN, bldc hwconf/vesc/classicp/hw_classicp_core.h HW_LIM_VIN, bldc hwconf/vesc/maxim/hw_maxim_core.h HW_LIM_VIN, bldc hwconf/vesc/maximp/hw_maximp_core.h HW_LIM_VIN, bldc hwconf/vesc/pronto/hw_pronto_core.h HW_LIM_VIN, bldc hwconf/vesc/duet/hw_duet_core.h HW_HAS_DUAL_MOTORS, bldc hwconf/vesc/duet_xs/hw_duet_xs_core.h HW_LIM_VIN
---

# VESC Labs controllers

VESC Labs makes several motor controllers, from the small Minim to the Maxim+. Here is what each of them takes and has: battery, current, encoders, outputs and connectors. The data is from [vesclabs.com](https://www.vesclabs.com/product-category/motor-controllers/) in December 2026, where the datasheets are too.

To see which one is connected, look for **Hardware** on the **Firmware** page and find that name in the [second table](#name-and-voltage-limit).

## Battery and current

How many cells in series the battery can have, the motor current that the controller can keep up, and the motor current for up to 1 minute:

| Type | Cells | Motor | 1 min |
|---|---|---|---|
| [Minim](#vesc-minim) | 4-22S | 50 A | 65 A |
| [Classic](#vesc-classic-and-classic) | 4-22S | 160 A | 200 A |
| [Classic+](#vesc-classic-and-classic) | 4-22S | 300 A | 400 A |
| [Pronto](#vesc-pronto) | 8-22S | 150 A | 200 A |
| [Maxim 120V](#vesc-maxim-and-maxim) | 8-26S | 400 A | 600 A |
| [Maxim 150V](#vesc-maxim-and-maxim) | 8-32S | 250 A | 400 A |
| [Maxim+ 120V](#vesc-maxim-and-maxim) | 6-26S | 660 A | 1000 A |
| [Maxim+ 150V](#vesc-maxim-and-maxim) | 6-32S | 420 A | 660 A |
| [Duet XS 60V](#vesc-duet-xs) | 6-13S | 2 x 80 A | 2 x 100 A |
| [Duet XS 100V](#vesc-duet-xs) | 6-22S | 2 x 50 A | 2 x 65 A |
| [Duet](#vesc-duet) | 6-22S | 2 x 140 A | 2 x 200 A |

- These are motor currents. The battery current is lower, and what the [XT90 battery connector](xt90.md) takes can limit it.
- The currents need good cooling. Without a heat sink or water cooling the controller gets hot after a short time, and [lowers the current by itself](../faults/temperature.md).
- The number of cells is for lithium cells with 4.2 V when full. 22S is 92.4 V then.

## Name and voltage limit

The name that VESC Tool shows, and the highest voltage that the firmware accepts for **Maximum Input Voltage**:

| Type | Name | Limit |
|---|---|---|
| Minim | Minim | 94 V |
| Classic | Classic | 97 V |
| Classic+ | Classicp | 97 V |
| Pronto | Pronto | 97 V |
| Maxim 120V | Maxim_120 | 115 V |
| Maxim 150V | Maxim_150 | 145 V |
| Maxim+ 120V | Maximp_120 | 115 V |
| Maxim+ 150V | Maximp_150 | 145 V |
| Duet XS 60V | DUET XS60 | 57 V |
| Duet XS 100V | DUET XS100 | 94 V |
| Duet | DUET | 94 V |

- Above the limit that is set there is an [over voltage fault](../faults/voltage.md).
- Maxim and Maxim+ also exist with PH at the end of the name, such as Maxim_120_PH. The [DRV fault](../faults/current.md#drv) has another meaning on them.

## All of them

- USB, CAN, UART, I2C, and inputs for ADC and PPM
- CAN termination inside, so [do not add resistors](../can/setup.md#wiring-and-termination) to the bus
- A motion sensor (IMU) with 6 axes
- Phase filters, which some of the FOC features need
- Inputs for hall sensors. The other encoders are listed for each controller, and [encoder connections](../encoders/connections.md) shows the pins.

## Wi-Fi and Bluetooth

- **VESC Maxim, Maxim+, Pronto and Duet** have Wi-Fi and Bluetooth built in, as there is a VESC Express in them.
- **VESC Minim, Classic, Classic+ and Duet XS** do not. They can get it with the VESC Nanolog, which also adds storage for logs.

A VESC Express also runs scripts of its own, which can use its pins for sensors, switches and more. The page about the [pins of the VESC Express](vesc-express-pins.md) shows which are free and how to use them.

## VESC Minim

- One motor, 50 A, and 65 A for 1 minute. Up to 3 kW.
- Battery with 4-22S, rated for 12 to 100 V
- 72 x 43 x 23 mm, 115 g
- Encoders: ABI and AS5047
- 5 V output with 2 A
- Three outputs for lights and other loads, 1.5 A each, and an input for wheel speed. How to use them is on the page about the [VESC Minim](minim.md).
- XT60 for the battery, 4 mm bullet connectors for the motor and JST-PH for the rest
- Power button included

## VESC Classic and Classic+

- Classic: one motor, 160 A, and 200 A for 1 minute. Up to 10 kW.
- Classic+: one motor, 300 A, and 400 A for 1 minute. Up to 20 kW.
- Battery with 4-22S, rated for 12 to 100 V. The firmware needs at least 14 V.
- Classic: 100 x 48 x 19 mm, 153 g
- Classic+: 107 x 72 x 19 mm, 306 g
- Encoders: ABI, sin/cos and AS5047
- 5 V output with 1 A, and a 12 V output with 0.5 A that can be switched
- [XT90](xt90.md) for the battery, two of them on the Classic+, and JST-GH for the rest. The bullet connectors for the motor are 5.5 mm on the Classic and 8 mm on the Classic+.
- Power button included

## VESC Pronto

- One motor, 150 A, and 200 A for 1 minute. Up to 10 kW.
- Battery with 8-22S, rated for 30 to 100 V
- 121 x 47 x 27 mm, 365 g, potted against water and dust
- Encoders: ABI, sin/cos and AS5047
- VESC Express built in, with Wi-Fi, Bluetooth and storage for logs
- 5 V output with 2 A, and a 12 V output with 5 A that can be switched
- [XT90](xt90.md) for the battery, 5.5 mm bullet connectors for the motor and one [connector with 39 pins](39-pin-connector.md) for the rest
- Inputs for switches and outputs for lights on that connector, which a script uses with the [library IO 39P](39-pin-connector.md#vl-io-39p-and-the-library-io-39p)
- The UART is on the same pins as the sensors

## VESC Maxim and Maxim+

- Maxim 120V: one motor, 400 A, and 600 A for 1 minute. Up to 30 kW. Battery with 8-26S, rated for 30 to 120 V.
- Maxim 150V: one motor, 250 A, and 400 A for 1 minute. Up to 30 kW. Battery with 8-32S, rated for 30 to 150 V.
- Maxim+ 120V: one motor, 660 A, and 1000 A for 1 minute. Up to 50 kW. Battery with 6-26S, rated for 20 to 120 V.
- Maxim+ 150V: one motor, 420 A, and 660 A for 1 minute. Up to 50 kW. Battery with 6-32S, rated for 20 to 150 V.
- Maxim: 126 x 117 x 37 mm, 713 g
- Maxim+: 183 x 132 x 37 mm, 1120 g
- Potted against water and dust
- Encoders: ABI, sin/cos and AS5047
- VESC Express built in, with Wi-Fi, Bluetooth and 512 MB for logs
- 5 V output with 2 A, and a 12 V output with 5 A that can be switched
- M6 screws for the battery and the motor, and one [connector with 39 pins](39-pin-connector.md) for the rest
- Inputs for switches and outputs for lights on that connector, which a script uses with the [library IO 39P](39-pin-connector.md#vl-io-39p-and-the-library-io-39p)
- A fuse is installed, 250 A in the Maxim 150V and 350 A in the others
- The UART is on the same pins as the sensors

## VESC Duet

- Two motors with 140 A each, and 200 A each for 1 minute. Up to 8 kW together.
- Battery with 6-22S, rated for 15 to 100 V
- 134 x 70 x 24 mm, 418 g
- Hall sensors only. The ABI encoder of VESC Labs works [as hall sensors](../encoders/connections.md#vesc-labs-abi-encoder-as-hall-sensors).
- VESC Express built in, with Wi-Fi, Bluetooth and 512 MB for logs
- 5 V output with 1 A, and a 12 V output with 0.8 A that can be switched
- [XT90](xt90.md) for the battery, 5.5 mm bullet connectors for the motors and JST-PH for the rest
- Power button included

## VESC Duet XS

- Duet XS 60V: two motors with 80 A each, and 100 A each for 1 minute. Up to 5 kW together. Battery with 6-13S, rated for 15 to 60 V.
- Duet XS 100V: two motors with 50 A each, and 65 A each for 1 minute. Up to 6 kW together. Battery with 6-22S, rated for 15 to 100 V.
- 87 x 54 x 18 mm, 163 g
- Hall sensors only. The ABI encoder of VESC Labs works [as hall sensors](../encoders/connections.md#vesc-labs-abi-encoder-as-hall-sensors).
- 5 V output with 1 A, and a 12 V output with 0.5 A that can be switched
- XT90 for the battery, 4 mm bullet connectors for the motors and JST-GH for the rest
- Power button included
