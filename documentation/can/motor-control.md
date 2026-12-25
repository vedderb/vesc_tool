---
title: Controlling a motor over CAN
keywords: set current, throttle, brake, regen, duty cycle, set rpm, erpm, speed control, position control, servo, handbrake, timeout, motor stops, arduino, off delay, send command, relative current, percent of maximum current
sources: bldc comm/comm_can.c decode_msg comm_can_set_current comm_can_set_current_off_delay, bldc motor/mc_interface.c mc_interface_set_current_rel mc_interface_set_current_off_delay, bldc timeout.c
---

# Controlling a motor over CAN

Each command is one frame with a 32-bit signed integer. The CAN ID is `(command << 8) | VESC ID`, see [frame format](setup.md#frame-format). This is a motor current of 10 A and of -10 A for VESC ID 23:

![The bytes of the motor command for 10 A and for -10 A](img/motor-command.svg)

| ID | Command | Type | Scale | Unit | Range |
|---|---|---|---|---|---|
| 0 | CAN_PACKET_SET_DUTY | int32 | 100000 | Duty cycle | -1.0 to 1.0 |
| 1 | CAN_PACKET_SET_CURRENT | int32 | 1000 | A | Motor current limits |
| 2 | CAN_PACKET_SET_CURRENT_BRAKE | int32 | 1000 | A | 0 to the braking current limit |
| 3 | CAN_PACKET_SET_RPM | int32 | 1 | **ERPM** | ERPM limits |
| 4 | CAN_PACKET_SET_POS | int32 | 1000000 | Degrees | 0 to 360 |
| 10 | CAN_PACKET_SET_CURRENT_REL | int32 | 100000 | Part of the limit | -1.0 to 1.0 |
| 11 | CAN_PACKET_SET_CURRENT_BRAKE_REL | int32 | 100000 | Part of the limit | 0.0 to 1.0 |
| 12 | CAN_PACKET_SET_CURRENT_HANDBRAKE | int32 | 1000 | A | 0 to the braking current limit |
| 13 | CAN_PACKET_SET_CURRENT_HANDBRAKE_REL | int32 | 100000 | Part of the limit | 0.0 to 1.0 |

Values outside the limits in the motor settings are reduced to the limit.

## Examples for VESC ID 23

| Command | CAN ID | Data |
|---|---|---|
| 10 A | `0x00000117` | `00 00 27 10` |
| -10 A | `0x00000117` | `FF FF D8 F0` |
| Brake with 5 A | `0x00000217` | `00 00 13 88` |
| Duty cycle 0.2 | `0x00000017` | `00 00 4E 20` |
| 3000 ERPM | `0x00000317` | `00 00 0B B8` |
| 90 degrees | `0x00000417` | `05 5D 4A 80` |
| Half of the maximum current | `0x00000A17` | `00 00 C3 50` |

## Keep sending: the timeout

The motor is switched off when no command has arrived for the time in **App Settings > General > Timeout**, which is **1 second** by default. Send the command again and again, for example 50 times per second, also when the value does not change. The **Timeout Brake Current** brakes after a timeout instead of letting the motor roll.

VESC Tool sends alive packets while **Send Alive Commands** is on in its toolbar, which also prevents the timeout. The buttons that run the motor from VESC Tool turn it on. A program that sends too rarely can therefore seem to work until VESC Tool disconnects.

## ERPM is not RPM

Speeds are electrical: `ERPM = RPM * pole pairs`. A motor with 14 magnets has 7 pole pairs, so 500 RPM is 3500 ERPM.

## Which command to use

- **Current** is torque. Use it for throttles, as it feels natural and several motors share the load. Negative current pulls backwards and also runs the motor in reverse.
- **Brake current** always works against the rotation and never starts the motor in reverse.
- **Relative current** uses the limits in the settings, so the sender does not have to know them. In the direction of the rotation it is a part of the maximum current, and against it a part of the maximum braking current.
- **Handbrake** holds a motor that stands still. It is not for slowing down.
- **ERPM** and **position** use the PID controllers in the motor settings, which must be tuned first.

## Off delay

When the current is set to a value below the minimum current in the settings, the controller stops modulating. The off delay keeps it running for a while longer, which avoids small jerks when the current often passes zero. `CAN_PACKET_SET_CURRENT` and `CAN_PACKET_SET_CURRENT_REL` take it as two extra bytes:

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Current | int32 | As above | As above |
| B4 - B5 | Off delay, at most 5 s | int16 | 1000 | s |

> **Warning: do not send `CAN_PACKET_SET_CURRENT` with 6 bytes to firmware 6.00 to 7.00.** These versions read the two values in the wrong order. A request for 10 A with a delay of 0.5 s is read as 655,360 A, which is reduced to the **maximum motor current**. This also applies to `(canset-current id current off-delay)` in LispBM. Use the version with 4 bytes, or `CAN_PACKET_SET_CURRENT_REL`, which is correct with 6 bytes too.
