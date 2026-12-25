---
title: CAN-bus overview
keywords: can bus, can protocol, command id, packet id, comm_can, all commands, documentation
sources: bldc datatypes.h CAN_PACKET_ID, vesc_express main/datatypes.h CAN_PACKET_ID
---

# VESC CAN-bus

How VESC-based devices talk over CAN: motor controllers, BMS, VESC Express and other modules.

| Page | About |
|---|---|
| [Setup and frame format](setup.md) | CAN mode, baud rate, wiring and termination, IDs, how a frame is built |
| [Controlling a motor](motor-control.md) | Current, brake, duty cycle, speed, position, handbrake and the timeout |
| [Status messages](status-messages.md) | Reading speed, current, voltage, temperatures and energy |
| [Long packets](long-packets.md) | Everything that does not fit in one frame, such as reading all values or the fault code |
| [BMS messages](bms.md) | Cell voltages, state of charge, balancing and temperatures |
| [Other messages](other-messages.md) | Finding devices, limits, detection, GNSS, IO boards, power switches, baud rate |
| [LispBM scripts](lispbm.md) | Receiving, printing and sending CAN messages with a script, values of another controller |
| [Troubleshooting](troubleshooting.md) | Nothing is received, the motor stops, values are wrong |

## All commands

The command ID is bits 8 to 15 of the 29-bit CAN ID. The IDs are the same in the motor controller firmware (`bldc`) and in VESC Express.

| ID | Command | Page |
|---|---|---|
| 0 | CAN_PACKET_SET_DUTY | [Motor](motor-control.md) |
| 1 | CAN_PACKET_SET_CURRENT | [Motor](motor-control.md) |
| 2 | CAN_PACKET_SET_CURRENT_BRAKE | [Motor](motor-control.md) |
| 3 | CAN_PACKET_SET_RPM | [Motor](motor-control.md) |
| 4 | CAN_PACKET_SET_POS | [Motor](motor-control.md) |
| 5 | CAN_PACKET_FILL_RX_BUFFER | [Long packets](long-packets.md) |
| 6 | CAN_PACKET_FILL_RX_BUFFER_LONG | [Long packets](long-packets.md) |
| 7 | CAN_PACKET_PROCESS_RX_BUFFER | [Long packets](long-packets.md) |
| 8 | CAN_PACKET_PROCESS_SHORT_BUFFER | [Long packets](long-packets.md) |
| 9 | CAN_PACKET_STATUS | [Status](status-messages.md) |
| 10 | CAN_PACKET_SET_CURRENT_REL | [Motor](motor-control.md) |
| 11 | CAN_PACKET_SET_CURRENT_BRAKE_REL | [Motor](motor-control.md) |
| 12 | CAN_PACKET_SET_CURRENT_HANDBRAKE | [Motor](motor-control.md) |
| 13 | CAN_PACKET_SET_CURRENT_HANDBRAKE_REL | [Motor](motor-control.md) |
| 14 | CAN_PACKET_STATUS_2 | [Status](status-messages.md) |
| 15 | CAN_PACKET_STATUS_3 | [Status](status-messages.md) |
| 16 | CAN_PACKET_STATUS_4 | [Status](status-messages.md) |
| 17 | CAN_PACKET_PING | [Other](other-messages.md) |
| 18 | CAN_PACKET_PONG | [Other](other-messages.md) |
| 19 | CAN_PACKET_DETECT_APPLY_ALL_FOC | [Other](other-messages.md) |
| 20 | CAN_PACKET_DETECT_APPLY_ALL_FOC_RES | [Other](other-messages.md) |
| 21 | CAN_PACKET_CONF_CURRENT_LIMITS | [Other](other-messages.md) |
| 22 | CAN_PACKET_CONF_STORE_CURRENT_LIMITS | [Other](other-messages.md) |
| 23 | CAN_PACKET_CONF_CURRENT_LIMITS_IN | [Other](other-messages.md) |
| 24 | CAN_PACKET_CONF_STORE_CURRENT_LIMITS_IN | [Other](other-messages.md) |
| 25 | CAN_PACKET_CONF_FOC_ERPMS | [Other](other-messages.md) |
| 26 | CAN_PACKET_CONF_STORE_FOC_ERPMS | [Other](other-messages.md) |
| 27 | CAN_PACKET_STATUS_5 | [Status](status-messages.md) |
| 28 | CAN_PACKET_POLL_TS5700N8501_STATUS | [Other](other-messages.md) |
| 29 | CAN_PACKET_CONF_BATTERY_CUT | [Other](other-messages.md) |
| 30 | CAN_PACKET_CONF_STORE_BATTERY_CUT | [Other](other-messages.md) |
| 31 | CAN_PACKET_SHUTDOWN | [Other](other-messages.md) |
| 32 | CAN_PACKET_IO_BOARD_ADC_1_TO_4 | [Other](other-messages.md) |
| 33 | CAN_PACKET_IO_BOARD_ADC_5_TO_8 | [Other](other-messages.md) |
| 34 | CAN_PACKET_IO_BOARD_ADC_9_TO_12 | Has an ID, but neither firmware sends or decodes it |
| 35 | CAN_PACKET_IO_BOARD_DIGITAL_IN | [Other](other-messages.md) |
| 36 | CAN_PACKET_IO_BOARD_SET_OUTPUT_DIGITAL | [Other](other-messages.md) |
| 37 | CAN_PACKET_IO_BOARD_SET_OUTPUT_PWM | [Other](other-messages.md) |
| 38 | CAN_PACKET_BMS_V_TOT | [BMS](bms.md) |
| 39 | CAN_PACKET_BMS_I | [BMS](bms.md) |
| 40 | CAN_PACKET_BMS_AH_WH | [BMS](bms.md) |
| 41 | CAN_PACKET_BMS_V_CELL | [BMS](bms.md) |
| 42 | CAN_PACKET_BMS_BAL | [BMS](bms.md) |
| 43 | CAN_PACKET_BMS_TEMPS | [BMS](bms.md) |
| 44 | CAN_PACKET_BMS_HUM | [BMS](bms.md) |
| 45 | CAN_PACKET_BMS_SOC_SOH_TEMP_STAT | [BMS](bms.md) |
| 46 | CAN_PACKET_PSW_STAT | [Other](other-messages.md) |
| 47 | CAN_PACKET_PSW_SWITCH | [Other](other-messages.md) |
| 48 | CAN_PACKET_BMS_HW_DATA_1 | Has an ID, but neither firmware sends or decodes it |
| 49 | CAN_PACKET_BMS_HW_DATA_2 | Has an ID, but neither firmware sends or decodes it |
| 50 | CAN_PACKET_BMS_HW_DATA_3 | Has an ID, but neither firmware sends or decodes it |
| 51 | CAN_PACKET_BMS_HW_DATA_4 | Has an ID, but neither firmware sends or decodes it |
| 52 | CAN_PACKET_BMS_HW_DATA_5 | Has an ID, but neither firmware sends or decodes it |
| 53 | CAN_PACKET_BMS_AH_WH_CHG_TOTAL | [BMS](bms.md) |
| 54 | CAN_PACKET_BMS_AH_WH_DIS_TOTAL | [BMS](bms.md) |
| 55 | CAN_PACKET_UPDATE_PID_POS_OFFSET | [Other](other-messages.md) |
| 56 | CAN_PACKET_POLL_ROTOR_POS | [Other](other-messages.md) |
| 57 | CAN_PACKET_NOTIFY_BOOT | [Other](other-messages.md) |
| 58 | CAN_PACKET_STATUS_6 | [Status](status-messages.md) |
| 59 | CAN_PACKET_GNSS_TIME | [Other](other-messages.md) |
| 60 | CAN_PACKET_GNSS_LAT | [Other](other-messages.md) |
| 61 | CAN_PACKET_GNSS_LON | [Other](other-messages.md) |
| 62 | CAN_PACKET_GNSS_ALT_SPEED_HDOP | [Other](other-messages.md) |
| 63 | CAN_PACKET_UPDATE_BAUD | [Other](other-messages.md) |
| 64 | CAN_PACKET_BMS_STATUS_1 | [BMS](bms.md) |
| 65 | CAN_PACKET_BMS_STATUS_2 | [BMS](bms.md) |
| 66 | CAN_PACKET_BMS_STATUS_3 | [BMS](bms.md) |
| 67 | CAN_PACKET_BMS_STATUS_4 | [BMS](bms.md) |
| 68 | CAN_PACKET_BMS_STATUS_5 | [BMS](bms.md) |
