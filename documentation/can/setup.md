---
title: CAN setup and frame format
keywords: can bus, can id, vesc id, controller id, extended id, 29 bit, baud rate, baudrate, bitrate, can speed, highest baud rate, maximum baud rate, fastest, 500k, 1 mbit, 1m, broadcast, 255, uavcan, dronecan, comm bridge, wiring, ground, gnd, ground loop, isolated, termination, terminating resistor, 120 ohm, dual motor
sources: bldc comm/comm_can.c decode_msg comm_can_transmit_eid_replace cancom_process_thread, bldc util/utils_sys.c utils_second_motor_id, vesc_express main/comm_can.c
---

# CAN setup and frame format

## Settings

These are in VESC Tool under **App Settings > General**.

| Setting | Default | Notes |
|---|---|---|
| VESC ID | Different for each controller | Every device on the bus needs its own ID. 255 means all devices, so do not use it as an ID. |
| CAN Baud Rate | 500 kbit/s | Must be the same on all devices, see [baud rate](#baud-rate). |
| CAN Mode | VESC | See below. |
| Can Messages Rate 1 and 2 | None selected | No [status messages](status-messages.md) are sent until some are selected here. |

| CAN mode | What it does |
|---|---|
| VESC | The protocol described here. Needed for reaching other devices from VESC Tool over CAN. |
| UAVCAN | UAVCAN (DroneCAN) for ESCs. The VESC protocol is off. |
| Comm Bridge | Received frames are passed on to VESC Tool, which makes the controller a general CAN interface. The VESC protocol is off. |
| Unused | The firmware does nothing with the frames. LispBM scripts and custom applications still get them. |
| UAVCAN and VESC | Experimental. Frames that are not UAVCAN are handled as VESC commands. The controller does not send status messages by itself in this mode. |

## Baud rate

The highest baud rate on the CAN-bus is **1000 kbit/s**, which is 1 Mbit/s. The default is 500 kbit/s. The choices are 10, 20, 50, 75, 100, 125, 250, 500 and 1000 kbit/s, on motor controllers and on VESC Express.

All devices on the bus need the same baud rate, or the bus stops working. There are two ways to change it:

- **One device at a time:** disconnect the CAN-bus, connect to each device over USB and set **CAN Baud Rate** in **App Settings > General**.
- **All devices at once:** run `(can-update-baud 1000)` in a LispBM script on one of them. All of them need firmware 6.06 or later. This is the better way for VESC Maxim, Maxim+, Pronto and Duet, as they have a motor controller and a VESC Express on the bus inside. A device that misses the change can only be reached in another way, such as USB.

## Wiring and termination

Connect CAN-H to CAN-H and CAN-L to CAN-L between the devices. In almost all cases that is everything.

![Several devices on the two wires of the CAN-bus](img/wiring.svg)

**Do not add a ground wire to the CAN-bus.** Devices on the same battery already share its ground, and another wire makes a ground loop. Devices on separate batteries do not need a ground wire either.

Ground only matters when the devices are at different levels of a battery stack by design, so that their grounds have different voltages, and their CAN is not isolated. Even then most transceivers can handle a large difference. Use devices with isolated CAN there, such as VESC Maxim, Maxim+ and the Harmony32 BMS. Never connect grounds that are at different levels, as that short-circuits the part of the stack between them.

**Normally do not add termination resistors.** All VESC Labs controllers, and most other VESC-based ones, already have a resistor of 200 Ohm to 1 kOhm between CAN-H and CAN-L inside. The buses they are used on are normally small, and about 2 to 20 devices can be connected together without worrying about termination.

A common mistake is to connect many devices that have termination inside and to add external resistors too, such as the 120 Ohm at each end that is usual for CAN. That lowers the resistance so much that the transceivers can no longer drive the bus, and it stops working. If a CAN adapter or another device has a 120 Ohm resistor that can be turned off, leave it off.

## Frame format

All frames have **29-bit extended IDs**. Frames with 11-bit standard IDs are not part of this protocol, but [LispBM scripts](lispbm.md) can send and receive them.

| Bits of the CAN ID | Content |
|---|---|
| 28 - 16 | Always 0. A command with any of these bits set is not recognized. |
| 15 - 8 | Command ID |
| 7 - 0 | Device ID |

So `CAN ID = (command << 8) | device ID`. For command 1 and device 23 it is `0x0117`:

![The parts of the CAN ID, and the data of a frame](img/frame-id.svg)

The device ID means different things depending on the message:

- **Commands** have the ID of the device that should **receive** them. 255 sends to all devices.
- **Status messages** (motor, BMS, GNSS, IO boards) have the ID of the device that **sends** them, and every device can listen.

Numbers with more than one byte are **big endian**, so the highest byte comes first. Most values are integers with a scale: the sender multiplies by the scale and the receiver divides by it. With scale 1000, 51 A is sent as 51000, which is `00 00 C7 38`. Negative numbers are two's complement.

## Two motors on one controller

Controllers with two motors use two IDs: the configured VESC ID for the first motor and the next number for the second one. With VESC ID 10, the second motor is 11, so no other device can use 11.
