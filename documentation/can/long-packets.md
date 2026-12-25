---
title: Long packets over CAN
keywords: fault code, get values, comm_get_values, commands over can, fragments, multi frame, fill rx buffer, process rx buffer, short buffer, crc16, checksum, forward can, python, terminal, configuration
sources: bldc comm/comm_can.c comm_can_send_buffer decode_msg, bldc comm/commands.c commands_process_packet, bldc util/crc.c crc16, bldc comm/packet.h PACKET_MAX_PL_LEN
---

# Long packets over CAN

VESC Tool uses a large set of commands over USB, UART and Bluetooth, for example for reading all values, the configuration and the terminal. The same commands work over CAN. The payload starts with the command byte (`COMM_...` in `datatypes.h` of the firmware), and it is the same payload as over UART, but without the start byte, length, checksum and stop byte that UART adds around it.

A payload can have up to 512 bytes.

## Up to 6 bytes: one frame

### CAN_PACKET_PROCESS_SHORT_BUFFER (8)

| Bytes | Content |
|---|---|
| B0 | ID of the sender, where the reply goes |
| B1 | Mode: what to do with the packet, see below |
| B2 - B7 | Payload, 1 to 6 bytes |

| Mode | Meaning |
|---|---|
| 0 | Handle the packet and send the reply to the ID in B0. Use this for requests. |
| 1 | This is a reply. |
| 2 | Handle the packet and do not reply. |
| 3 | As 0, but the reply has mode 0 instead of 1. |

This is the request in the [example](#example-speed-voltage-and-fault-code) below:

![The bytes of a short packet](img/short-packet.svg)

## More than 6 bytes: several frames

1. Send the payload in pieces of 7 bytes with CAN_PACKET_FILL_RX_BUFFER, as long as the position is at most 255.
2. Send the rest in pieces of 6 bytes with CAN_PACKET_FILL_RX_BUFFER_LONG. That is from position 259.
3. Finish with CAN_PACKET_PROCESS_RX_BUFFER.

The reply in the example below has 12 bytes, which are sent in two pieces and a frame that ends the packet:

![A payload of 12 bytes in three frames](img/split-packet.svg)

### CAN_PACKET_FILL_RX_BUFFER (5)

| Bytes | Content |
|---|---|
| B0 | Position in the payload |
| B1 - B7 | Up to 7 bytes of the payload |

### CAN_PACKET_FILL_RX_BUFFER_LONG (6)

| Bytes | Content |
|---|---|
| B0 - B1 | Position in the payload |
| B2 - B7 | Up to 6 bytes of the payload |

### CAN_PACKET_PROCESS_RX_BUFFER (7)

| Bytes | Content |
|---|---|
| B0 | ID of the sender, where the reply goes |
| B1 | Mode, as for the short packet |
| B2 - B3 | Length of the payload |
| B4 - B5 | CRC16 of the payload |

The CRC is CRC-16/XMODEM: polynomial 0x1021, start value 0. The pieces must be sent in order. A packet with a missing piece or a wrong checksum is dropped without an answer, so try again after a timeout.

The reply comes in the same way, with the ID of the requester in the CAN ID. A device that asks for values therefore needs an ID of its own that nothing else on the bus uses, and it has to put the reply together from the pieces.

## Example: speed, voltage and fault code

`COMM_GET_VALUES_SELECTIVE` (50 = `0x32`) returns only the selected values. The mask is 32 bits. Bit 7 is the speed, bit 8 the input voltage and bit 15 the fault code, which makes `0x00008180`.

A device with ID 42 (`0x2A`) asks VESC ID 23 (`0x17`):

| CAN ID | Data |
|---|---|
| `0x00000817` | `2A 00 32 00 00 81 80` |

The reply when the motor runs at 3000 ERPM with 48.2 V and no fault:

| CAN ID | Data |
|---|---|
| `0x0000052A` | `00 32 00 00 81 80 00 00` |
| `0x0000052A` | `07 0B B8 01 E2 00` |
| `0x0000072A` | `17 01 00 0C 2F 07` |

The payload is `32 00 00 81 80 00 00 0B B8 01 E2 00`: the command, the mask, 3000 as int32 (scale 1), 482 as int16 (scale 10) and fault code 0.

## The values

`COMM_GET_VALUES` (4) returns all of them in this order after the command byte. `COMM_GET_VALUES_SELECTIVE` (50) returns the mask and then the selected ones in the same order.

| Bit | Content | Type | Scale | Unit |
|---|---|---|---|---|
| 0 | MOSFET temperature | int16 | 10 | Degrees C |
| 1 | Motor temperature | int16 | 10 | Degrees C |
| 2 | Motor current, average | int32 | 100 | A |
| 3 | Input current, average | int32 | 100 | A |
| 4 | D axis current, average | int32 | 100 | A |
| 5 | Q axis current, average | int32 | 100 | A |
| 6 | Duty cycle | int16 | 1000 | -1.0 to 1.0 |
| 7 | Speed | int32 | 1 | ERPM |
| 8 | Input voltage | int16 | 10 | V |
| 9 | Charge used | int32 | 10000 | Ah |
| 10 | Charge regenerated | int32 | 10000 | Ah |
| 11 | Energy used | int32 | 10000 | Wh |
| 12 | Energy regenerated | int32 | 10000 | Wh |
| 13 | Tachometer | int32 | 1 | Steps, 6 per electrical revolution |
| 14 | Tachometer, both directions count up | int32 | 1 | Steps |
| 15 | Fault code | uint8 | 1 | 0 is no fault |
| 16 | PID position | int32 | 1000000 | Degrees |
| 17 | VESC ID | uint8 | 1 | |
| 18 | Temperature of MOSFET 1, 2 and 3 | 3 x int16 | 10 | Degrees C |
| 19 | D axis voltage, average | int32 | 1000 | V |
| 20 | Q axis voltage, average | int32 | 1000 | V |
| 21 | Status: bit 0 timeout, bit 1 kill switch | uint8 | 1 | |

The averages are since the last time they were read, by anyone. With two devices that read them, for example VESC Tool and a display, each one gets the average since the other one read.

## Python example

This works with the `python-can` package. The motor controller answers to ID 42.

```python
import struct, time

def crc16(data):
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc

def make_frames(vesc_id, own_id, payload, mode=0):
    """The frames for a payload, as (CAN ID, data)"""
    if len(payload) <= 6:
        return [(8 << 8 | vesc_id, bytes([own_id, mode]) + payload)]
    frames, pos = [], 0
    while pos < len(payload):
        if pos <= 255:
            frames.append((5 << 8 | vesc_id, bytes([pos]) + payload[pos:pos + 7]))
            pos += 7
        else:
            frames.append((6 << 8 | vesc_id, struct.pack(">H", pos) + payload[pos:pos + 6]))
            pos += 6
    end = struct.pack(">BBHH", own_id, mode, len(payload), crc16(payload))
    return frames + [(7 << 8 | vesc_id, end)]

class Receiver:
    """Puts packets for own_id together. Returns (sender, payload) when one is complete."""
    def __init__(self, own_id):
        self.own_id, self.buffer = own_id, bytearray()

    def frame(self, can_id, data):
        command, target = can_id >> 8, can_id & 0xFF
        if target != self.own_id:
            return None
        if command == 8:
            return data[0], bytes(data[2:])
        if command in (5, 6):
            size = 1 if command == 5 else 2
            pos = int.from_bytes(data[:size], "big")
            if pos == 0:
                self.buffer = bytearray()
            if pos == len(self.buffer):
                self.buffer += data[size:]
        elif command == 7:
            sender, _, length, crc = struct.unpack(">BBHH", data[:6])
            payload, self.buffer = bytes(self.buffer), bytearray()
            if len(payload) == length and crc16(payload) == crc:
                return sender, payload
        return None

def read_speed_voltage_fault(bus, vesc_id, own_id=42):
    import can
    mask = 1 << 7 | 1 << 8 | 1 << 15
    for can_id, data in make_frames(vesc_id, own_id, struct.pack(">BI", 50, mask)):
        bus.send(can.Message(arbitration_id=can_id, data=data, is_extended_id=True))
    receiver, end = Receiver(own_id), time.time() + 0.2
    while time.time() < end:
        msg = bus.recv(0.05)
        if msg and msg.is_extended_id:
            packet = receiver.frame(msg.arbitration_id, msg.data)
            if packet and packet[0] == vesc_id and packet[1][0] == 50:
                erpm, voltage, fault = struct.unpack(">ihB", packet[1][5:12])
                return erpm, voltage / 10, fault
    return None
```

With a bus from `python-can`, for example `bus = can.Bus(interface="socketcan", channel="can0")`, `read_speed_voltage_fault(bus, 23)` returns the ERPM, the voltage and the fault code of VESC ID 23, or `None` when no answer came.

This receiver handles one packet at a time. If several devices answer the same ID at the same time, their pieces mix, so ask one device after the other.
