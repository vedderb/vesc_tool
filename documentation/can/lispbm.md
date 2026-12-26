---
title: CAN in LispBM scripts
keywords: lispbm, lisp, script, receive can, receive a frame, print can message, message with id, read can, listen, decode, can sniffer, send can, own protocol, other brand, j1939, standard id, extended id, 11 bit, 29 bit, u32, event-can-sid, event-can-eid, event handler, can-send-sid, can-send-eid, bufget-u8, bufget-i16, bufset-i16, little endian, canget-rpm, canget-vin, canset-current, can-msg-age, second controller
sources: bldc lispBM/lispif_vesc_extensions.c ext_can_send lispif_process_can ext_can_msg_age ext_can_get_vin, bldc comm/comm_can.c process_frame_vesc cancom_process_thread, vesc_express main/lispif_vesc_extensions.c lispif_process_can, bldc lispBM/lispBM/src/eval_cps.c TOKTYPEI
---

# CAN in LispBM scripts

A script on a motor controller or a VESC Express can send and receive any CAN frame, for example to use a display, a sensor or a BMS of another brand. The examples here run on both.

## Print a CAN message when it arrives

This prints all frames with the standard ID 0x123. A frame with the bytes 1, 2 and 3 is printed as `(291i32 [1 2 3])`, as 0x123 is 291:

```clj
(defun proc-sid (id data)
    (if (= id 0x123) (print (list id data)))
)

(defun event-handler ()
    (loopwhile t
        (recv
            ((event-can-sid . ((? id) . (? data))) (proc-sid id data))
            (_ nil) ; Other events
)))

(event-register-handler (spawn 150 event-handler))
(event-enable 'event-can-sid)
```

- **Extended IDs** (29 bits): write `event-can-eid` instead of `event-can-sid` in both places. Before firmware 8.00, long IDs need `u32` at the end, such as `0x18FF03F1u32`.
- **All frames:** leave out the `if`. A busy bus can have thousands of frames per second, which are too many to print.
- A script can only have one event handler, so other events go in the same `recv`. With the library for the [39-pin connector](../controllers/39-pin-connector.md#events-and-can-frames-in-the-script) use its `io-set-handler`.
- With **CAN Mode** on **UAVCAN** a motor controller does not give frames to scripts.

### Standard and extended IDs together

Each kind has an event of its own, and both have to be enabled. This prints the frames with the standard ID 0x123 and those with the extended ID 0x18FF03F1:

```clj
(defun proc-sid (id data)
    (if (= id 0x123) (print (list "Standard" id data)))
)

(defun proc-eid (id data)
    (if (= id 0x18FF03F1) (print (list "Extended" id data)))
)

(defun event-handler ()
    (loopwhile t
        (recv
            ((event-can-sid . ((? id) . (? data))) (proc-sid id data))
            ((event-can-eid . ((? id) . (? data))) (proc-eid id data))
            (_ nil) ; Other events
)))

(event-register-handler (spawn 150 event-handler))
(event-enable 'event-can-sid)
(event-enable 'event-can-eid)
```

The messages of the VESC protocol have extended IDs, so `proc-eid` gets those too.

## Use the values in a CAN message

`data` is an array with the bytes of the frame. The functions `bufget` read numbers from it, where the last argument is the first byte:

| In the frame | In the script |
|---|---|
| 1 byte | `(bufget-u8 data 0)`, or `bufget-i8` when it can be negative |
| 2 bytes | `(bufget-u16 data 0)`, or `bufget-i16` when it can be negative |
| 4 bytes | `(bufget-u32 data 0)`, or `bufget-i32` when it can be negative |
| 4 bytes, float | `(bufget-f32 data 0)` |

They take the highest byte first. Many devices send the lowest byte first. For them, add `'little-endian`, as in `(bufget-u16 data 0 'little-endian)`.

Here a battery sends its voltage in steps of 0.1 V in bytes 0 and 1, and the state of charge (SOC) in percent in byte 2:

![The bytes of the frame with voltage and charge](img/lispbm-frame.svg)

```clj
(def volts 0.0)
(def charge 0)

(defun proc-sid (id data)
    (if (= id 0x123) {
        (setq volts (* (bufget-u16 data 0) 0.1))
        (setq charge (bufget-u8 data 2))
    })
)

(defun event-handler ()
    (loopwhile t
        (recv
            ((event-can-sid . ((? id) . (? data))) (proc-sid id data))
            (_ nil)
)))

(event-register-handler (spawn 150 event-handler))
(event-enable 'event-can-sid)

(loopwhile-thd 150 t {
    (print (list volts charge))
    (sleep 1.0)
})
```

The variables keep the last value when the device stops sending. When that matters, save `(systime)` with each frame and check how old it is with `secs-since`.

## Send a CAN message

`(can-send-sid 0x123 '(1 2 3))` sends one frame with three bytes, and `can-send-eid` does the same with an extended ID. A frame has at most 8 bytes.

This sends the motor temperature in steps of 0.1 °C and the input voltage in steps of 0.1 V, 10 times per second. It runs on a motor controller:

```clj
(def tx (bufcreate 4))

(loopwhile-thd 150 t {
    (bufset-i16 tx 0 (* (get-temp-mot) 10.0)) ; Bytes 0 and 1
    (bufset-i16 tx 2 (* (get-vin) 10.0)) ; Bytes 2 and 3
    (can-send-sid 0x124 tx)
    (sleep 0.1)
})
```

Standard IDs are best for your own messages, as the VESC protocol only uses extended ones. Some packages use standard IDs too, such as VL IO 39P with 390 and 391.

## Values of another motor controller

No frames have to be decoded for that. The functions that start with `canget` have the latest values from the [status messages](status-messages.md), which have to be selected on the other controller:

| Function | Value | Status message |
|---|---|---|
| `(canget-rpm id)` | Speed in ERPM | 1 |
| `(canget-current id)` | Motor current in A | 1 |
| `(canget-duty id)` | Duty cycle | 1 |
| `(canget-current-in id)` | Input current in A | 4 |
| `(canget-temp-fet id)`, `(canget-temp-motor id)` | Temperatures in °C | 4 |
| `(canget-vin id)` | Input voltage in V | 5 |
| `(canget-adc id 0)` | Voltage on ADC1 | 6 |

They return 0 when nothing has come, and the last value when the controller stops sending. `(can-msg-age id 1)` is how many seconds ago status message 1 came, or `nil` when it never did:

```clj
(def other-id 23) ; VESC ID of the other controller

(loopwhile-thd 150 t {
    (var age (can-msg-age other-id 1))
    (if (and age (< age 1.0))
        (print (list (canget-rpm other-id) (canget-vin other-id)))
        (print "Not connected")
    )
    (sleep 0.5)
})
```

To run the motor of another controller, use `(canset-current-rel 23 0.2)` and the others that start with `canset`. They send the [motor commands](motor-control.md) once, so the script has to repeat them before the timeout of 1 second.
