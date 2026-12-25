---
title: CAN troubleshooting
keywords: can not working, no messages, nothing received, motor stops after one second, wrong values, full throttle, runs at full current, scan finds nothing, bus off, lost packets, wrong speed, termination, 120 ohm
sources: bldc comm/comm_can.c send_can_status cancom_status_thread decode_msg comm_can_ping, bldc timeout.c
---

# CAN troubleshooting

## I do not receive anything

1. **No status messages are selected.** This is the default. Select them in VESC Tool under **App Settings > General > Can Messages Rate 1**.
2. **The CAN mode is not VESC.** In all other modes the controller sends no status messages by itself.
3. **The baud rate is different.** The default is 500 kbit/s, and all devices must have the same.
4. **The receiver only takes 11-bit IDs.** All frames have 29-bit extended IDs. Many CAN libraries need a setting or another filter for them.
5. **The wiring.** Check that CAN-H and CAN-L are not swapped, and that the devices have a common ground.
6. **Added termination resistors.** Remove them, and turn off the 120 Ohm resistor of a CAN adapter. Most controllers have [termination inside](setup.md#wiring-and-termination). With external resistors too, the resistance can get so low that the transceivers can no longer drive the bus.
7. **There is only one device.** A CAN frame has to be acknowledged by another device on the bus. A CAN adapter in listen-only mode does not do that.

## The motor does not react to commands

- The ID in the CAN ID must be the **VESC ID** of the receiver, or 255.
- The frame must have a 29-bit ID with bits 16 to 28 at 0.
- Numbers are big endian. With the bytes in the wrong order, 1 A is read as a very large current.
- The CAN mode must be **VESC**, or the experimental **UAVCAN and VESC**.

## The motor runs for a second and stops

This is the [timeout](motor-control.md). Send the command continuously, for example 50 times per second. If it only happens when VESC Tool is not connected, it is the same problem, as VESC Tool keeps the controller alive while **Send Alive Commands** is on.

## The motor gets full current from a small request

- `CAN_PACKET_SET_CURRENT` with 6 bytes does this in firmware 6.00 to 7.00. See the warning about the [off delay](motor-control.md).
- Little endian numbers also do this, see above.

## The speed is wrong by a fixed factor

The speed is in ERPM. Divide it by the number of pole pairs, which is half the number of magnets, to get RPM.

## The scan in VESC Tool does not find a device

- Two devices with the same ID look like one, or give errors. Give each its own ID by connecting to them one at a time over USB.
- On controllers with two motors, the second motor uses the ID after the configured one. No other device can use it.
- The controller that VESC Tool is connected to must have the CAN mode **VESC** to scan.

## Long packets get lost

- The pieces must come in order, and the length and the checksum must be right. A bad packet is dropped without an answer.
- The receiver can put together three packets at the same time, which it only tells apart by their position. Wait for the answer before sending the next one, and avoid that several devices send long packets to the same ID at the same time.
- Check how busy the bus is. Status messages from many devices at high rates leave little room, see [status messages](status-messages.md).
