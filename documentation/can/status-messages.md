---
title: CAN status messages
keywords: read rpm, read speed, telemetry, voltage, current, temperature, tachometer, distance, amp hours, watt hours, adc, ppm, status 1, status 5, display, dashboard, status rate, bus load
sources: bldc comm/comm_can.c comm_can_send_status1 comm_can_send_status2 comm_can_send_status3 comm_can_send_status4 comm_can_send_status5 comm_can_send_status6 send_can_status
---

# CAN status messages

A motor controller can send its values by itself at a fixed rate. This is the easiest way to read them: nothing has to be requested, and any number of devices can listen.

**No status messages are sent until they are selected.** In VESC Tool, go to **App Settings > General**, select the messages in **Can Messages Rate 1** or **Can Messages Rate 2**, and set the rates. The rates are 50 Hz and 5 Hz by default. Two rates make it possible to send speed and current often, and temperatures and energy rarely. The CAN mode has to be **VESC**.

The CAN ID is `(command << 8) | ID of the sender`. From VESC ID 23, status 1 has the CAN ID `0x00000917`. A LispBM script does not have to decode the messages, see [LispBM scripts](lispbm.md#values-of-another-motor-controller).

All of them from VESC ID 23, with the unit and the number to divide by:

![The bytes of the status messages 1 to 6](img/status-messages.svg)

### CAN_PACKET_STATUS (9)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Speed | int32 | 1 | ERPM |
| B4 - B5 | Motor current | int16 | 10 | A |
| B6 - B7 | Duty cycle | int16 | 1000 | -1.0 to 1.0 |

### CAN_PACKET_STATUS_2 (14)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Charge used | int32 | 10000 | Ah |
| B4 - B7 | Charge regenerated | int32 | 10000 | Ah |

### CAN_PACKET_STATUS_3 (15)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Energy used | int32 | 10000 | Wh |
| B4 - B7 | Energy regenerated | int32 | 10000 | Wh |

### CAN_PACKET_STATUS_4 (16)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B1 | MOSFET temperature | int16 | 10 | Degrees C |
| B2 - B3 | Motor temperature | int16 | 10 | Degrees C |
| B4 - B5 | Input current | int16 | 10 | A |
| B6 - B7 | PID position | int16 | 50 | Degrees |

### CAN_PACKET_STATUS_5 (27)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Tachometer | int32 | 1 | Steps, 6 per electrical revolution |
| B4 - B5 | Input voltage | int16 | 10 | V |
| B6 - B7 | Reserved | int16 | 1 | Always 0 |

### CAN_PACKET_STATUS_6 (58)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B1 | ADC1 | int16 | 1000 | V |
| B2 - B3 | ADC2 | int16 | 1000 | V |
| B4 - B5 | ADC3 | int16 | 1000 | V |
| B6 - B7 | PPM | int16 | 1000 | -1.0 to 1.0 |

## Example

CAN ID `0x00000917` with the data `00 00 1A F4 00 7B 01 C8` is status 1 from VESC ID 23:

- `00 00 1A F4` = 6900 ERPM
- `00 7B` = 123, so 12.3 A
- `01 C8` = 456, so a duty cycle of 0.456

## Speed and distance

- `RPM = ERPM / pole pairs`
- `wheel turns = tachometer / 6 / pole pairs / gear ratio`, where the gear ratio is motor turns per wheel turn
- `distance = wheel turns * wheel diameter * 3.1416`

The tachometer counts down in reverse and starts at 0 when the controller starts.

## The fault code is not here

No status message has the fault code. Read it with a [long packet](long-packets.md).

## How much fits on the bus

A frame with 8 bytes takes 131 to 160 bits. At 500 kbit/s that is about 3100 to 3800 frames per second. One controller that sends all six messages at 50 Hz uses 8 to 10 % of the bus.
