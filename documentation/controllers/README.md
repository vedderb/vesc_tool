---
title: VESC Labs controllers
keywords: controllers, vesc labs, minim, classic, classic+, maxim, maxim+, pronto, duet, duet xs, which controller, differences, dual motor, sensor port
sources: bldc hwconf/vesc/minim/hw_minim_core.c hw-set-out, bldc hwconf/vesc/maxim/hw_maxim_core.c mux_thread, bldc hwconf/vesc/duet/hw_duet_core.h HW_HAS_DUAL_MOTORS
---

# VESC Labs controllers

Where the controllers of VESC Labs differ when they are set up:

- **VESC Minim**: one motor, with hall sensors or an ABI or AS5047 encoder. It has outputs for lights and an input for wheel speed, see [VESC Minim](minim.md).
- **VESC Classic and Classic+**: one motor, with hall sensors or an ABI, sin/cos or AS5047 encoder.
- **VESC Maxim and Maxim+**: as Classic, but the UART is on the same pins as the sensors. On the PH versions the [DRV fault](../faults/current.md#drv) has another meaning.
- **VESC Pronto**: as Classic, but the UART is on the same pins as the sensors.
- **VESC Duet and Duet XS**: two motors, with hall sensors only.

How to connect the sensors is in [encoder connections](../encoders/connections.md). The manual of each controller shows where the pins are.
