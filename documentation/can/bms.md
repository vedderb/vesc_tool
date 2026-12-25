---
title: BMS messages on the CAN-bus
keywords: bms, battery, cell voltage, state of charge, soc, soh, balancing, charge, custom bms, jbd, daly, battery temperature, humidity
sources: bldc bms.c bms_process_can_frame bms_send_status_can, vesc_express main/bms.c bms_process_can_frame bms_send_status_can
---

# BMS messages on the CAN-bus

A VESC-based BMS sends its values to all devices. The CAN ID is `(command << 8) | ID of the BMS`. A motor controller uses them for the BMS limits, and VESC Tool shows them on the BMS page.

**float32** here is a normal 32-bit IEEE 754 float, big endian and without a scale.

### CAN_PACKET_BMS_V_TOT (38)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Total voltage | float32 | | V |
| B4 - B7 | Charge input voltage | float32 | | V |

### CAN_PACKET_BMS_I (39)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Current | float32 | | A, negative while charging |
| B4 - B7 | Current measured by the BMS chip | float32 | | A, negative while charging |

### CAN_PACKET_BMS_AH_WH (40)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Amp hour counter | float32 | | Ah |
| B4 - B7 | Watt hour counter | float32 | | Wh |

### CAN_PACKET_BMS_V_CELL (41)

Up to three cells per frame. The BMS sends as many frames as needed, starting with cell 0. With 16 cells (`0x10`) and VESC ID 10:

![The bytes of the frames with the cell voltages](img/bms-cells.svg)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | Number of the first cell in this frame, from 0 | uint8 | 1 | |
| B1 | Number of cells in the battery, at most 50 | uint8 | 1 | |
| B2 - B3 | Voltage of the first cell | int16 | 1000 | V |
| B4 - B5 | Voltage of the next cell, if there is one | int16 | 1000 | V |
| B6 - B7 | Voltage of the one after that, if there is one | int16 | 1000 | V |

### CAN_PACKET_BMS_BAL (42)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | Number of cells | uint8 | 1 | |
| B1 - B7 | One bit per cell that is balancing. Cell 0 is the lowest bit of B7. | 56 bits | | |

### CAN_PACKET_BMS_TEMPS (43)

As for the cells, with up to three sensors per frame.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 | Number of the first sensor in this frame, from 0 | uint8 | 1 | |
| B1 | Number of sensors, at most 50 | uint8 | 1 | |
| B2 - B3 | Temperature of the first sensor | int16 | 100 | Degrees C |
| B4 - B5 | Temperature of the next sensor, if there is one | int16 | 100 | Degrees C |
| B6 - B7 | Temperature of the one after that, if there is one | int16 | 100 | Degrees C |

When the data version (see below) is 1, sensor 0 is the balancing chip, 1 the coldest cell, 2 the warmest cell and 3 the switch MOSFETs. Below -280 degrees means that the BMS does not have that sensor.

### CAN_PACKET_BMS_HUM (44)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B1 | Temperature of the humidity sensor | int16 | 100 | Degrees C |
| B2 - B3 | Humidity | int16 | 100 | % |
| B4 - B5 | Temperature of the balancing chip | int16 | 100 | Degrees C |
| B6 - B7 | Pressure, only in frames with 8 bytes | int16 | 0.1 | Pa |

### CAN_PACKET_BMS_SOC_SOH_TEMP_STAT (45)

The most important one: the limits in the motor controller use it.

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B1 | Lowest cell voltage | int16 | 1000 | V |
| B2 - B3 | Highest cell voltage | int16 | 1000 | V |
| B4 | State of charge | uint8 | 255 | 0.0 to 1.0 |
| B5 | State of health | uint8 | 255 | 0.0 to 1.0 |
| B6 | Highest cell temperature | int8 | 1 | Degrees C |
| B7 | Bit 0 charging, bit 1 balancing, bit 2 charging allowed, bits 4 - 7 data version | uint8 | | |

### CAN_PACKET_BMS_AH_WH_CHG_TOTAL (53)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Charged in total | float32 | | Ah |
| B4 - B7 | Charged in total | float32 | | Wh |

### CAN_PACKET_BMS_AH_WH_DIS_TOTAL (54)

| Bytes | Content | Type | Scale | Unit |
|---|---|---|---|---|
| B0 - B3 | Discharged in total | float32 | | Ah |
| B4 - B7 | Discharged in total | float32 | | Wh |

### CAN_PACKET_BMS_STATUS_1 to 5 (64 - 68)

A text of up to 40 characters, with 8 characters in each of the five messages.

## Using another BMS

Send the messages above with an ID that no other device has, or let a LispBM script on a motor controller or a VESC Express read the other BMS, set the values with `set-bms-val` and send them with `send-bms-can`.

- **BMS Type** in the motor settings has to be **VESC BMS**, which is the default. With **None** the messages are ignored.
- Send at least once per second. Values that are older than 2 seconds count as old.
- With several BMS, the limits use the worst values of all of them: the highest temperature, the lowest state of charge, and the lowest and highest cell voltage. The other values come from one BMS. The controller only changes to another one when the first has been quiet for 2 seconds.
