---
title: The 39-pin connector of VESC Maxim, Maxim+ and Pronto
hardware: Maxim, Maximp, Pronto, STR365 IO
keywords: 39-pin, 39 pin, 39p, connector, pinout, maxim, maxim+, pronto, str365 io, tca9535, io expander, expander, switch inputs, indicator, blinker, turn signal, hazard, high beam, headlight, lights, lamp, brake light, brake switch, horn, sidestand, kickstand, park switch, 12 v, 12v, aux output, set-aux, output 1, output 2, output 3, output 4, hw-reg-v, hw-reg-i, hw-reg-t, hw-reg5-v, hw-reg5-en, 5 v supply, 5 v output, 5v, maximum current, how many amps, current rating, fade, vl bike, vl io 39p, lib_io_39p, io-39p, io-init, io-read, io-write, io-pwm, io-stream, io-age, event handler, event-register-handler, event-can-sid, io-set-handler, io-set-state-handler, dim, pwm, noise
sources: bldc hwconf/vesc/maxim/hw_maxim_core.h AUX_ON AUX2_ON ADC_IND_EXT5 HW_ADC_EXT2_PIN HW_UART_RX_PIN HW_I2C_SDA_PIN HW_HALL_ENC_PIN1 HW_ICU_PIN, bldc hwconf/vesc/maxim/hw_maxim_core.c hw-reg-v hw-reg-i hw-reg-t hw-reg5-v, bldc hwconf/vesc/maximp/hw_maximp_core.c hw-reg5-en REG_5V_ON, bldc hwconf/vesc/pronto/hw_pronto_core.c hw-reg-t, bldc lispBM/lispif_vesc_extensions.c ext_get_adc ext_set_aux OUT_AUX_MODE_UNUSED, vesc_express main/hwconf/vesc/hw_str365.h HW_NAME, vesc_express main/lispif_vesc_extensions.c ext_pwm_start ext_i2c_start, vesc_pkg lib_io_39p/io_39p.lisp io-bits io-outs io-init io-read io-write io-pwm io-stream io-age io-set-handler io-set-state-handler io-proc-sid 390 391 get-ppm hw-reg5-en, vesc_pkg vl_io_39p/io_39p_esp.lbm io-read-inputs io-set-output io-start io-inputs io-rate io-set-handler io-proc-sid 390 391, vesc_pkg vl_io_39p/pkgdesc.qml pkgName, vesc_pkg vl_bike_39p/pkgdesc.qml pkgName, vesc_pkg lib_tca9535/tca9535.lisp tca9535-read-pins
---

# The 39-pin connector of VESC Maxim, Maxim+ and Pronto

The Maxim, Maxim+ and Pronto have one 39-pin connector for everything but the battery and the motor phases: throttle, brake, motor sensors, switches, lights, supply for accessories, CAN and USB.

Two processors share the pins. One is the motor controller. The other is a VESC Express that is built in, which VESC Tool shows as a device of its own on the CAN-bus with the hardware name STR365 IO. The switch inputs and outputs 1 to 4 belong to the Express, and most of the other signals to the motor controller.

With the package **VL IO 39P** on the Express and the library IO 39P in a script on the motor controller, one script uses all of them by the number of the pin on the connector:

```clj
; Runs on the motor controller
(import "pkg@://vesc_packages/lib_io_39p/io_39p.vescpkg" 'io-39p)
(read-eval-program io-39p)

(io-init 2)    ; CAN ID of the Express that is built in
(io-stream 50) ; It sends the state of its pins 50 times per second

(io-write 18 1)      ; Output 1 on pin 18 on
(sleep 0.1)          ; Until the first state has come
(print (io-read 26)) ; 1 when the switch on pin 26 is closed
```

## Pins in order

![The pins of the 39-pin connector on the controller](img/39-pin-map.svg)

The picture shows the connector on the controller from the front, with the tabs at the top. Pin 1 is at the top right.

1 SWCLK, 2 SWDIO, 3 GND, 4 CAN H, 5 CAN L, 6 switched output AUX 2, 7 motor temperature sensor, 8 Hall 1, 9 ADC1, 10 GND, 11 right indicator switch, 12 left indicator switch, 13 hazard button, 14 USB D+, 15 USB D-, 16 GND, 17 12 V out, 18 output 1, 19 output 2, 20 5 V out, 21 Hall 2, 22 ADC2, 23 GND, 24 neutral or park switch, 25 cruise button, 26 sidestand switch, 27 pin 9 of the Express, 28 power switch, 29 battery plus for the power switch, 30 12 V out, 31 output 3, 32 output 4, 33 5 V out, 34 Hall 3, 35 servo input, 36 GND, 37 reverse switch, 38 mode switch, 39 high beam switch.

Every signal is on the same pin on the Maxim, Maxim+ and Pronto. The datasheet of the controller shows what each pin can take.

## What the pins are meant for

The names of the pins are from the datasheet and only a convention. Nothing in the firmware ties a switch input or an output to its name, so a script can use them for anything that fits what the pin can do. With the library IO 39P:

| Pin | Meant for | In a script |
|---|---|---|
| 11 | Right indicator switch | `(io-read 11)`, 1 when closed |
| 12 | Left indicator switch | `(io-read 12)` |
| 13 | Hazard button | `(io-read 13)` |
| 24 | Neutral or park switch | `(io-read 24)` |
| 25 | Cruise button | `(io-read 25)` |
| 26 | Sidestand switch | `(io-read 26)` |
| 37 | Reverse switch | `(io-read 37)` |
| 38 | Mode switch | `(io-read 38)` |
| 39 | High beam switch | `(io-read 39)` |
| 18, 19, 31, 32 | Output 1, 2, 3, 4 for lights | `(io-write 18 1)`, `(io-pwm 18 500 0.3)` |
| 9 | ADC1, throttle | `(io-read 9)` in V |
| 22 | ADC2, brake | `(io-read 22)` in V |
| 7 | Motor temperature | `(io-read 7)` in °C |
| 8, 21, 34 | Hall 1, 2, 3 | `(io-read 8)`, 1 when connected to GND |
| 35 | Servo input | `(io-read 35)`, -1.0 to 1.0 from a PPM signal |
| 2 | SWDIO | `(io-read 2)` in V |
| 1 | SWCLK | `(io-read 1)`, 1 when connected to GND |
| 6 | AUX 2 | `(io-write 6 1)` |
| 17, 30 | 12 V out | `(io-write 17 1)`, `(io-read 17)` in V |
| 20, 33 | 5 V out | `(io-read 20)` in V, [not on all](#how-the-three-controllers-differ) |

- There is no input that is only for a brake switch. Use one of the switch inputs that is free.
- Pins 1, 2 and 35 can be outputs too, with `io-write`, and pin 35 also with `io-pwm`. They are signals of the processor with 3.3 V, so they cannot drive a load.
- The apps of the firmware use pins 9, 22, 35 and the motor sensors without a script, for example the ADC app for a throttle on ADC1.

## VL IO 39P and the library IO 39P

1. Press **Update Archive** on the page **VESC Packages**. VESC Tool has its own copy of all packages and libraries, which is only updated then, so do this each time you start to develop something. Without the library in it the upload of a script stops with the message `Imported file not found`.
2. Connect to the Express, which is the device STR365 IO in the list of CAN devices, and install the package **VL IO 39P** from **VESC Packages**. Nothing else has to be done on the Express. A package that was installed there before is replaced.
3. Write the script on the motor controller, with the two lines that load the library and `io-init` with the CAN ID of the Express.

After `io-stream` the Express sends the state of its pins over the CAN-bus all the time, so reading does not wait. Writing does not wait either: the new value is sent at once, and the library repeats all outputs 10 times per second in case a frame is lost. The pins of the motor controller are read and written directly. The motor controller and the Express both need firmware 7.00 or later.

### io-init

`(io-init 2)` turns on the 12 V on pins 17 and 30, which the switches use, turns outputs 1 to 4 off and starts the communication with the Express that has CAN ID 2. It does not wait for the Express, which can start later than the script.

### io-stream

`(io-stream 50)` lets the Express send the state of its pins 50 times per second. It can be 1 to 200, and 0 stops it. The Express takes about 140 samples per second, so with 200 it sends after every sample. It is off after `io-init`, and has to be on to read the switch inputs and outputs 1 to 4. The first state comes some ms after the call.

### io-read

`(io-read 26)` reads pin 26. What a pin returns is in the [table](#what-the-pins-are-meant-for). The switch inputs and outputs 1 to 4 are from the last state that the Express sent, or -1 when nothing has come yet, as without `io-stream`. When the Express stops they stay as they were, so a script has to check `io-age`.

### io-age

`(io-age)` is how many seconds ago the last state came from the Express. It is normally below 0.03 with `(io-stream 50)`.

### io-write

`(io-write 18 1)` turns on pin 18 and `(io-write 18 0)` turns it off.

### io-pwm

`(io-pwm 31 500 0.3)` switches pin 31 on and off with 500 Hz, where it is on 30 % of the time. Outputs 1 to 4 can have 10 to 8000 Hz, each with its own frequency and duty cycle.

## Switch inputs

A switch connects its pin to 12 V or to GND. Both work on all nine switch inputs, and `io-read` is 1 when the switch is closed and 0 when it is open:

![A switch to 12 V and a switch to GND](img/39-pin-switches.svg)

- The inputs take at most 12 V, for example from pins 17 and 30 of the connector.
- There is almost always noise on the wires. The Express samples the inputs all the time and uses what at least two of the last three samples say, so a script does not have to filter. With `(io-stream 50)` a change is seen after about 22 ms on average and 40 ms at most, and with `(io-stream 200)` after 16 ms and 25 ms.
- If the switch also powers a lamp, `io-read` can be 1 with the switch open. For a switch to 12 V, the lamp then connects the pin to GND, which also counts as closed. Write which side the switch goes to, and only that side counts: `(io-read 13 'high)` for a switch to 12 V and `(io-read 13 'low)` for a switch to GND.

### Example: no throttle while the sidestand is down

The switch of the sidestand is on pin 26 of the 39-pin connector and closed while the stand is down. The throttle of the ADC app does nothing then, and also not when nothing has come from the Express for 0.2 s:

```clj
; Runs on the motor controller
(import "pkg@://vesc_packages/lib_io_39p/io_39p.vescpkg" 'io-39p)
(read-eval-program io-39p)

(io-init 2)    ; CAN ID of the Express that is built in
(io-stream 50) ; It sends the state of its pins 50 times per second

(loopwhile-thd 150 t {
    ; 0 is up, 1 is down and -1 is not known. The apps get no output for the next 0.1 s.
    (if (or (!= (io-read 26) 0) (> (io-age) 0.2)) (app-disable-output 100))
    (sleep 0.01)
})
```

### Example: high beam directly with the switch

A loop reads a switch only when it is its turn, which adds to the delay. The function that is given with `io-set-state-handler` is called each time a new state has come from the Express, and reads the pins with `io-read`. Here the high beam on output 1 follows its switch on pin 39:

```clj
; Runs on the motor controller
(import "pkg@://vesc_packages/lib_io_39p/io_39p.vescpkg" 'io-39p)
(read-eval-program io-39p)

(def beam -1) ; Last state of the high beam switch, -1 is not known

(defun on-state () {
    (var new (io-read 39))
    (if (!= new beam) {
        (setq beam new)
        (io-write 18 (if (= new 1) 1 0))
    })
})

(io-init 2) ; CAN ID of the Express that is built in
(io-set-state-handler on-state)
(io-stream 200) ; The Express sends after every sample
```

- The function is not called when the Express stops. What has to be safe then, such as the sidestand, also needs a loop that checks `io-age`.
- The function should not wait, and only write when something has changed. An error in it is printed and does not stop the library.

## Outputs for lights

Outputs 1 to 4 on pins 18, 19, 31 and 32 switch 12 V to loads such as lights and a horn, with up to 2 A each. A load is connected between the output and GND.

![Lights on outputs 1 to 4](img/39-pin-lights.svg)

`(io-read 18)` is 1 when there is voltage on output 1, so a script can check it. That is of no use while the output has PWM, as it changes all the time.

### Example: indicator, dimmed light and brake light

The left indicator on output 2 blinks while its switch on pin 12 is closed. Output 3 is a light at 30 %, and output 4 is the brake light, which is on while the brake on ADC2 is above 1 V:

```clj
; Runs on the motor controller
(import "pkg@://vesc_packages/lib_io_39p/io_39p.vescpkg" 'io-39p)
(read-eval-program io-39p)

(io-init 2)    ; CAN ID of the Express that is built in
(io-stream 50) ; It sends the state of its pins 50 times per second

(io-pwm 31 500 0.3) ; Output 3 at 30 % with 500 Hz

(loopwhile-thd 150 t {
    (if (= (io-read 12) 1) {
        (io-write 19 1)
        (sleep 0.4)
    })
    (io-write 19 0)
    (sleep 0.4)
})

(loopwhile-thd 150 t {
    (io-write 32 (if (> (io-read 22) 1.0) 1 0))
    (sleep 0.02)
})
```

### Example: fade a light up and down

Output 1 on pin 18 goes from 0 to 100 % in one second and back in the next one, over and over:

```clj
; Runs on the motor controller
(import "pkg@://vesc_packages/lib_io_39p/io_39p.vescpkg" 'io-39p)
(read-eval-program io-39p)

(io-init 2) ; CAN ID of the Express that is built in

(def start (systime))

(loopwhile-thd 150 t {
    (var pos (mod (secs-since start) 2.0)) ; 0.0 to 2.0
    (io-pwm 18 500 (if (< pos 1.0) pos (- 2.0 pos)))
    (sleep 0.02)
})
```

## When the Express or the script stops

- The Express stops: its pins read as they were last, and `io-age` goes up. A script should do what is safe then, as in the example with the sidestand. `io-write` and `io-pwm` do not tell that it is gone.
- The Express was restarted, or starts later than the script: it gets the state of the outputs and the rate of `io-stream` within about 0.1 s.
- A CAN frame is lost: an output changes about 0.1 s later.
- The script on the motor controller stops: outputs 1 to 4 stay as they are, and the Express goes on sending the state of its pins. `io-init` turns both off, so they are off when the script starts again.

The library repeats the outputs by itself, so a script only has to call `io-write` and `io-pwm` when something changes.

## Several controllers on one CAN-bus

Each Express needs its own CAN ID, and so does each motor controller. The script on each motor controller calls `io-init` with the ID of the Express in the same controller.

## CAN frames of the library

The library and the package use the standard IDs 390 for the commands to the Express and 391 for the state of its pins, so other scripts and devices on the bus should not use them. What the frames have in them is described in the package VL IO 39P.

## Events and CAN frames in the script

LispBM has one event handler, and `io-init` registers it for the CAN frames of the library. Everything else that comes to it can go to a function in the script, which is given with `io-set-handler`. This one uses the frames with ID 201 and the data from custom apps:

```clj
; Runs on the motor controller
(import "pkg@://vesc_packages/lib_io_39p/io_39p.vescpkg" 'io-39p)
(read-eval-program io-39p)

(defun my-handler (event)
    (match event
        ((event-can-sid . ((? id) . (? data)))
            (if (= id 201) (print (list "Byte 0 is" (bufget-u8 data 0))))
        )
        ((event-data-rx . (? data)) (print data))
        (_ nil)
))

(io-init 2) ; CAN ID of the Express that is built in
(io-set-handler my-handler)
(event-enable 'event-data-rx) ; Data from custom apps
```

- `io-init` has enabled `event-can-sid` already. Other events have to be enabled with `event-enable`.
- An error in the function is printed and does not stop the library. The function should not wait, as the library gets no CAN frames while it runs.
- Do not use `event-register-handler` or `can-recv-sid` in the same script, as they take the CAN frames from the library.
- The package VL IO 39P has `io-set-handler` too, for a script on the Express that uses it as a library.

## Throttle, brake and motor sensors

A throttle on ADC1 and a brake on ADC2, both with 5 V and GND from the connector. The signals can be 0 to 5 V, and any of the 5 V and GND pins can be used:

![Throttle and brake on the 39-pin connector](img/39-pin-throttle.svg)

Hall sensors and the temperature sensor of the motor:

![Hall sensors and temperature sensor on the 39-pin connector](img/39-pin-sensors.svg)

### Shared pins of the motor controller

On the 39-pin connector the UART and I2C of the motor controller are on the pins of Hall 1 and Hall 2, pins 8 and 21, so they cannot be used together with hall sensors or an encoder. How to connect an encoder is in [encoder connections](../encoders/connections.md). For an ABI encoder on a VESC Pronto with a green board, A and I have to be swapped.

### Names of the pins in LispBM

The pins of the motor controller can be used without the library, with the functions of LispBM:

| Pin | Signal | In a script on the motor controller |
|---|---|---|
| 9 | ADC1 | `(get-adc 0)` |
| 22 | ADC2 | `(get-adc 1)` |
| 35 | Servo | `(get-ppm)`, `'pin-ppm` |
| 8 | Hall 1, also UART RX and I2C SDA | `'pin-hall1`, `'pin-rx`, `(get-adc 4)` |
| 21 | Hall 2, also UART TX and I2C SCL | `'pin-hall2`, `'pin-tx`, `(get-adc 2)` |
| 34 | Hall 3 | `'pin-hall3` |
| 7 | Motor temperature sensor | `(get-temp-mot)`, `(get-adc 3)` |
| 2 | SWDIO | `'pin-swdio`, `(get-adc 5)` |
| 1 | SWCLK | `'pin-swclk` |
| 17, 30 | 12 V out | `(set-aux 1 1)` |
| 6 | AUX 2 | `(set-aux 2 1)` |

SWDIO on pin 2 is an analog input after `(gpio-configure 'pin-swdio 'pin-mode-in)`.

## Maximum current of the 5 V, 12 V and light outputs

The same on the Maxim, Maxim+ and Pronto:

| Output | Pins | Maximum current |
|---|---|---|
| 5 V out | 20, 33 | 2 A |
| 12 V out | 17, 30 | 5 A |
| Outputs 1 to 4 | 18, 19, 31, 32 | 2 A each |

The two pins of a supply share its current. `(hw-reg-i)` shows the current of the 12 V supply.

## 12 V and 5 V for accessories

Pins 17 and 30 are 12 V outputs, for lights, a display or a relay. The 12 V is off when the controller starts. `io-init` turns it on. Without the library it is switched on with **Auxiliary Output Mode** in **Motor Settings > General > Advanced**, for example On after 2 seconds, or with `(set-aux 1 1)` in a script on the motor controller. From firmware 6.05 `set-aux` sets the mode to Unused by itself, so that the firmware does not switch the output back.

Pins 20 and 33 are 5 V outputs, for a throttle, hall sensors or a GNSS receiver.

Pin 6 is a second switched output of the motor controller, AUX 2. It switches to GND, so a load is connected between battery plus and pin 6, and has to be made for the voltage of the battery. `(io-write 6 1)` or `(set-aux 2 1)` turns it on. No setting uses it.

12 V on for a display, from a script on the motor controller without the library:

```clj
; Runs on the motor controller
(set-aux 1 1) ; 12 V on pins 17 and 30
(sleep 1.0)
(print (list (hw-reg-v) (hw-reg-i))) ; Voltage in V and current in A of the 12 V supply
```

### hw-reg-v

| Platforms | Firmware |
|---|---|
| ESC | 6.05+ |

```clj
(hw-reg-v)
```

Only on VESC Maxim, Maxim+ and Pronto. Returns the voltage of the 12 V supply for accessories in V.

### hw-reg-i

| Platforms | Firmware |
|---|---|
| ESC | 6.05+ |

```clj
(hw-reg-i)
```

Only on VESC Maxim, Maxim+ and Pronto. Returns the current of the 12 V supply for accessories in A.

### hw-reg-t

| Platforms | Firmware |
|---|---|
| ESC | 6.05+ |

```clj
(hw-reg-t)
```

Only on VESC Maxim, Maxim+ and Pronto. Returns the temperature of the 12 V supply for accessories in °C.

### hw-reg5-v

| Platforms | Firmware |
|---|---|
| ESC | 6.05+ |

```clj
(hw-reg5-v)
```

Only on VESC Maxim, and on Maxim+ without PH in the hardware name. Returns the voltage of the 5 V supply in V. The Pronto does not have it.

### hw-reg5-en

| Platforms | Firmware |
|---|---|
| ESC | 6.06+ |

```clj
(hw-reg5-en state)
```

Only on VESC Maxim+ without PH in the hardware name. Turns the 5 V supply on pins 20 and 33 off with 0 and on with another number. It is on when the controller starts.

## USB, CAN and the other pins

- Pins 14 and 15 are the USB of the Express, which VESC Tool connects through. They are its pins 19 and 18.
- Pins 4 and 5 are the CAN-bus that the motor controller and the Express are both on. A display, a BMS and other controllers connect here.
- Pin 27 is pin 9 of the Express, and the library does not use it. A script on the Express can use it as an input or output. It is also the boot pin of the ESP32-C3, so nothing may pull it low when the controller is switched on.
- Pins 28 and 29 are for the power switch. The controller is on while they are connected. Pin 29 has the full voltage of the battery. How it turns off is set with **Shutdown Mode** in **App Settings > General**.
- Pins 3, 10, 16, 23 and 36 are GND.

## Your own script on the Express

Most things can be done from the motor controller, and the Express is left alone with the package on it. A script on the Express is only needed for what the Express itself does, such as Wi-Fi, Bluetooth, logging or pin 27.

Such a script takes the place of the package. To keep the library on the motor controller working, it loads the package as a library and calls `io-start`:

```clj
; Runs on the Express (STR365 IO)
(import "pkg::io-39p-esp@://vesc_packages/vl_io_39p/vl_io_39p.vescpkg" 'io-39p-esp)
(read-eval-program io-39p-esp)

(io-start) ; Does all that the package does

; Your own code here. This prints 1 while pin 26 of the connector has 12 V.
(loopwhile-thd 150 t {
    (print (bits-dec-int io-inputs 31 1))
    (sleep 0.5)
})
```

### How the pins are connected to the Express

This is what the package uses, for a script on the Express that does everything by itself.

Outputs 1 to 4 on pins 18, 19, 31 and 32 of the 39-pin connector are pins 0, 1, 2 and 3 of the Express. `(gpio-write 0 1)` turns output 1 on after `(gpio-configure 0 'pin-mode-out)`, and with `pwm-start` an output is dimmed.

The switches are read by a TCA9535 IO expander, which the Express reaches over I2C: SDA on its pin 21, SCL on its pin 20, address 0x20. So `gpio-read` does not see them. The library `lib_tca9535`, which is among the packages in VESC Tool, drives it. Its pins are numbered 0 to 7 and 10 to 17:

| Pin of the connector | Pin of the TCA9535 |
|---|---|
| 12, left indicator switch | 2 |
| 11, right indicator switch | 3 |
| 39, high beam switch | 4 |
| 26, sidestand switch | 7 |
| 13, hazard button | 10 |
| 25, cruise button | 12 |
| 24, neutral or park switch | 13 |
| 38, mode switch | 15 |
| 37, reverse switch | 16 |
| 18, 19, 31, 32, outputs 1 to 4 | 0, 1, 5, 6 |

Pin 17 of the TCA9535 is an output that sets how all the switch inputs are pulled. At 0 they are pulled down, so a switch to 12 V reads 1 when it is closed. At 1 they are pulled up, so a switch to GND reads 0 when it is closed. A script with both kinds of switches sets pin 17 before it reads each kind.

### Example for reading the switches on the Express

The indicator and high beam switches of the 39-pin connector are read 5 times in 50 ms, and what most of the reads say counts, as there is almost always noise on the wires. This does not use the package VL IO 39P:

```clj
; Runs on the Express (STR365 IO)
(import "pkg@://vesc_packages/lib_tca9535/tca9535.vescpkg" 'tca9535)
(read-eval-program tca9535)

(tca9535-init 0x20 'rate-100k 21 20) ; Address, rate, SDA and SCL
(tca9535-set-dir '(17 out))
(tca9535-write-pins '(17 0)) ; Inputs pulled down, so a closed switch to 12 V reads 1

; A list with 1 for each switch that was closed in at least 3 of 5 reads
(defun read-switches () {
    (var sums '(0 0 0)) ; One number for each pin
    (looprange i 0 5 {
        (setq sums (zipwith + sums (tca9535-read-pins 2 3 4)))
        (sleep 0.01)
    })
    (map (fn (s) (if (> s 2) 1 0)) sums)
})

(loopwhile-thd 150 t {
    ; Left indicator, right indicator and high beam as a list such as (1 0 0)
    (print (read-switches))
    (sleep 0.1)
})
```

## How the three controllers differ

The pins, the Express and the library are the same on all three. They differ in this:

- The voltage of the 5 V supply, `(io-read 20)` or `(hw-reg5-v)`, can be read on the Maxim and on the Maxim+ without PH in the hardware name. The Pronto and the Maxim+ with PH do not have it.
- The 5 V supply can only be turned off on the Maxim+ without PH in the hardware name, with `(io-write 20 0)` or `(hw-reg5-en 0)`.
- The Maxim+ without PH in the hardware name is on exactly while the power switch is closed. The others can keep themselves on, which **Shutdown Mode** sets.

## Packages and examples for electric motorcycles

The package VL Bike 39P for the motor controller is a complete solution for an electric motorcycle that uses this connector, together with a display. It needs VL IO 39P on the Express, as the scripts on this page do.

The **Examples** tab of the Lisp page has drive modes as scripts to start from: `drive_modes_39pin.lbm` takes the mode from switches of the 39-pin connector, `drive_modes_button.lbm` steps through the modes with a button on ADC2, and `drive_modes_can.lbm` takes the mode from a display or another device on the CAN-bus.
