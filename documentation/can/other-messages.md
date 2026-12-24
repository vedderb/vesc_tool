---
title: Other CAN messages
keywords: ping, scan, find devices, boot, current limits, battery cutoff, foc detection, gnss, gps, io board, power switch, antispark, shutdown, encoder position, change baud rate, hardware type
sources: bldc comm/comm_can.c decode_msg comm_can_ping comm_can_conf_current_limits comm_can_detect_apply_all_foc comm_can_send_update_baud comm_can_psw_switch comm_can_io_board_set_output_pwm, bldc main.c, vesc_express main/comm_can.c decode_msg status_task
---

# Other CAN messages

The CAN ID is `(command << 8) | device ID`, see [frame format](setup.md).

## Finding devices

### CAN_PACKET_PING (17)

Sent to the device that should answer.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | ID of the sender, where the answer goes | uint8 | 1 | |

### CAN_PACKET_PONG (18)

The answer.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | ID of the device that answers | uint8 | 1 | |
| B1 | Type: 0 motor controller, 1 BMS, 2 other module such as VESC Express | uint8 | 1 | |

To find all devices, ping the IDs 0 to 254 one after the other. The motor controller waits 10 ms for each answer. A device of your own is found by the scan in VESC Tool when it answers pings. To be usable there it also has to answer requests for its firmware version, which are [long packets](long-packets.md).

### CAN_PACKET_NOTIFY_BOOT (57)

A motor controller in CAN mode VESC sends this once when it has started, with its own ID. The data is the hardware name as text, cut off after 8 characters.

## Changing settings

These commands go to the ID of the controller. Those with `STORE` in the name also write the setting to the flash memory, which wears out, so never send them again and again. The others last until the controller restarts.

### CAN_PACKET_CONF_CURRENT_LIMITS (21) and CAN_PACKET_CONF_STORE_CURRENT_LIMITS (22)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Motor Current Max Brake, negative | int32 | 1000 | A |
| B4 - B7 | Motor Current Max | int32 | 1000 | A |

### CAN_PACKET_CONF_CURRENT_LIMITS_IN (23) and CAN_PACKET_CONF_STORE_CURRENT_LIMITS_IN (24)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Battery Current Max Regen, negative | int32 | 1000 | A |
| B4 - B7 | Battery Current Max | int32 | 1000 | A |

### CAN_PACKET_CONF_FOC_ERPMS (25) and CAN_PACKET_CONF_STORE_FOC_ERPMS (26)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Openloop ERPM | int32 | 1000 | ERPM |
| B4 - B7 | Sensorless ERPM | int32 | 1000 | ERPM |

### CAN_PACKET_CONF_BATTERY_CUT (29) and CAN_PACKET_CONF_STORE_BATTERY_CUT (30)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Battery Voltage Cutoff Start | int32 | 1000 | V |
| B4 - B7 | Battery Voltage Cutoff End | int32 | 1000 | V |

### CAN_PACKET_UPDATE_PID_POS_OFFSET (55)

Tells the controller which angle the motor has now.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | The angle now | int32 | 10000 | Degrees |
| B4 | 1 stores the offset, 0 does not | uint8 | 1 | |

### CAN_PACKET_UPDATE_BAUD (63)

Changes the baud rate of **every device on the bus** and stores it. The ID in the CAN ID does not matter.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B1 | 10, 20, 50, 75, 100, 125, 250, 500 or 1000 | int16 | 1 | kbit/s |
| B2 - B3 | Time to wait with CAN off before the change | int16 | 1 | ms |

Devices that miss this message cannot be reached until their baud rate is changed in another way.

## Motor detection

### CAN_PACKET_DETECT_APPLY_ALL_FOC (19)

Measures the motor and applies the settings. **The motor turns.**

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | ID of the sender, where the result goes | uint8 | 1 | |
| B1 | 1 also turns on status messages 1 to 4 at rate 1 | uint8 | 1 | |
| B2 - B5 | Largest power loss in the motor | int32 | 1000 | W |

### CAN_PACKET_DETECT_APPLY_ALL_FOC_RES (20)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | Result, negative when it failed | int8 | 1 | |

## Position sensors

### CAN_PACKET_POLL_ROTOR_POS (56)

Send it without data. The controller answers with the same command and **its own** ID.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Encoder angle | int32 | 100000 | Degrees |

### CAN_PACKET_POLL_TS5700N8501_STATUS (28)

Works in the same way. The answer is the 8 raw status bytes of a TS5700N8501 encoder.

Controllers with two motors do not send these two answers in firmware up to 7.00.

## Power

### CAN_PACKET_SHUTDOWN (31)

No data. Turns the controller off, if its hardware can turn itself off. Otherwise nothing happens.

### CAN_PACKET_PSW_STAT (46)

Sent by a power switch, with its own ID.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B1 | Input voltage | int16 | 10 | V |
| B2 - B3 | Output voltage | int16 | 10 | V |
| B4 - B5 | Temperature | int16 | 10 | Degrees C |
| B6 | Bit 0 output on, bit 1 precharge on, bit 2 discharge on | uint8 | | |

### CAN_PACKET_PSW_SWITCH (47)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | 1 on, 0 off | uint8 | 1 | |
| B1 | 1 plots the switching in VESC Tool, 0 does not | uint8 | 1 | |

## GNSS

VESC Express with a GNSS receiver sends these, at most at the **Status Message Rate** in its settings. Motor controllers and other VESC Express use them as if they had a receiver of their own.

### CAN_PACKET_GNSS_TIME (59)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Time of day, UTC | int32 | 1 | ms |
| B4 - B5 | Year | int16 | 1 | |
| B6 | Month | uint8 | 1 | |
| B7 | Day | uint8 | 1 | |

### CAN_PACKET_GNSS_LAT (60)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B7 | Latitude | int64 | 10^16 | Degrees |

### CAN_PACKET_GNSS_LON (61)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B7 | Longitude | int64 | 10^16 | Degrees |

### CAN_PACKET_GNSS_ALT_SPEED_HDOP (62)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Height | float32 | | m |
| B4 - B5 | Speed | int16 | 100 | m/s |
| B6 - B7 | HDOP | int16 | 100 | |

## IO boards

### CAN_PACKET_IO_BOARD_ADC_1_TO_4 (32) and CAN_PACKET_IO_BOARD_ADC_5_TO_8 (33)

Sent by the board, with its own ID.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B1 | Channel 1 or 5 | int16 | 100 | V |
| B2 - B3 | Channel 2 or 6 | int16 | 100 | V |
| B4 - B5 | Channel 3 or 7 | int16 | 100 | V |
| B6 - B7 | Channel 4 or 8 | int16 | 100 | V |

### CAN_PACKET_IO_BOARD_DIGITAL_IN (35)

Sent by the board. One bit per input, up to 8 bytes. The first input is the lowest bit of B0.

### CAN_PACKET_IO_BOARD_SET_OUTPUT_DIGITAL (36)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | Channel | uint8 | 1 | |
| B1 | Always 1 | uint8 | 1 | |
| B2 | 1 on, 0 off | uint8 | 1 | |

### CAN_PACKET_IO_BOARD_SET_OUTPUT_PWM (37)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | Channel | uint8 | 1 | |
| B1 - B2 | Duty cycle | int16 | 1000 | 0.0 to 1.0 |
