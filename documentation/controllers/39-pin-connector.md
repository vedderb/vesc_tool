---
title: The 39-pin connector of VESC Maxim, Maxim+ and Pronto
hardware: Maxim, Maximp, Pronto, STR365 IO
keywords: 39-pin, 39 pin, 39p, connector, pinout, maxim, maxim+, pronto, str365 io, tca9535, io expander, expander, switch inputs, indicator, blinker, turn signal, hazard, high beam, headlight, lights, lamp, brake light, brake switch, horn, sidestand, kickstand, park switch, 12 v, 12v, aux output, set-aux, output 1, output 2, output 3, output 4, hw-reg-v, hw-reg-i, hw-reg-t, hw-reg5-v, hw-reg5-en, 5 v supply, 5 v output, vl bike
sources: bldc hwconf/vesc/maxim/hw_maxim_core.h AUX_ON AUX2_ON ADC_IND_EXT5 HW_ADC_EXT2_PIN HW_UART_RX_PIN HW_I2C_SDA_PIN HW_HALL_ENC_PIN1 HW_ICU_PIN, bldc hwconf/vesc/maxim/hw_maxim_core.c hw-reg-v hw-reg-i hw-reg-t hw-reg5-v, bldc hwconf/vesc/maximp/hw_maximp_core.c hw-reg5-en REG_5V_ON, bldc hwconf/vesc/pronto/hw_pronto_core.c hw-reg-t, bldc lispBM/lispif_vesc_extensions.c ext_get_adc ext_set_aux OUT_AUX_MODE_UNUSED, vesc_express main/hwconf/vesc/hw_str365.h HW_NAME, vesc_express main/lispif_vesc_extensions.c ext_pwm_start ext_i2c_start, vesc_pkg vl_bike_39p/code_esp.lbm io-pin-sidestand pin-brake-light tca9535-init, vesc_pkg vl_bike_39p/code_stm.lbm set-aux pin-swdio l-current-max-scale, vesc_pkg lib_tca9535/tca9535.lisp tca9535-read-pins
---

# The 39-pin connector of VESC Maxim, Maxim+ and Pronto

The Maxim, Maxim+ and Pronto have one 39-pin connector for everything but the battery and the motor phases: throttle, brake, motor sensors, switches, lights, supply for accessories, CAN and USB.

Two processors share the pins. One is the motor controller. The other is a VESC Express that is built in, which VESC Tool shows as a device of its own on the CAN-bus with the hardware name STR365 IO. Each runs its own LispBM script, and a script only reaches the pins of the processor that it runs on. The two talk over the CAN-bus.

The datasheet of the controller shows what each pin can take. Every signal is on the same pin on the Maxim, Maxim+ and Pronto.

## Pins in order

![The pins of the 39-pin connector on the controller](img/39-pin-map.svg)

The picture shows the connector on the controller from the front, with the tabs at the top. Pin 1 is at the top right.

1 SWCLK, 2 SWDIO, 3 GND, 4 CAN H, 5 CAN L, 6 switched output AUX 2, 7 motor temperature sensor, 8 Hall 1, 9 ADC1, 10 GND, 11 right indicator switch, 12 left indicator switch, 13 hazard button, 14 USB D+, 15 USB D-, 16 GND, 17 12 V out, 18 output 1, 19 output 2, 20 5 V out, 21 Hall 2, 22 ADC2, 23 GND, 24 neutral or park switch, 25 cruise button, 26 sidestand switch, 27 pin 9 of the Express, 28 power switch, 29 battery plus for the power switch, 30 12 V out, 31 output 3, 32 output 4, 33 5 V out, 34 Hall 3, 35 servo input, 36 GND, 37 reverse switch, 38 mode switch, 39 high beam switch.

The names of the switches are what they are meant for. A script can use the switch inputs and outputs for anything.

## Pins of the motor controller

A script on the motor controller reads and sets these pins. The apps of the firmware use them too, for example the ADC app for a throttle on ADC1.

| Pin | Signal | In a script on the motor controller |
|---|---|---|
| 9 | ADC1, the throttle of the ADC app | `(get-adc 0)` |
| 22 | ADC2, the brake of the ADC app | `(get-adc 1)` |
| 35 | Servo, the input of the PPM app | `(get-ppm)`, `'pin-ppm` |
| 8 | Hall 1, also UART RX and I2C SDA | `'pin-hall1`, `'pin-rx`, `(get-adc 4)` |
| 21 | Hall 2, also UART TX and I2C SCL | `'pin-hall2`, `'pin-tx`, `(get-adc 2)` |
| 34 | Hall 3 | `'pin-hall3` |
| 7 | Motor temperature sensor | `(get-temp-mot)`, `(get-adc 3)` |
| 2 | SWDIO | `'pin-swdio`, `(get-adc 5)` |
| 1 | SWCLK | `'pin-swclk` |
| 17, 30 | 12 V out | `(set-aux 1 1)` |
| 6 | Switched output AUX 2 | `(set-aux 2 1)` |

### Throttle, brake and motor sensors

A throttle on ADC1 and a brake on ADC2, both with 5 V and GND from the connector. The signals can be 0 to 5 V, and any of the 5 V and GND pins can be used:

![Throttle and brake on the 39-pin connector](img/39-pin-throttle.svg)

Hall sensors and the temperature sensor of the motor:

![Hall sensors and temperature sensor on the 39-pin connector](img/39-pin-sensors.svg)

### Shared pins of the motor controller

On the 39-pin connector the UART and I2C of the motor controller are on the pins of Hall 1 and Hall 2, pins 8 and 21, so they cannot be used together with hall sensors or an encoder. How to connect an encoder is in [encoder connections](../encoders/connections.md). For an ABI encoder on a VESC Pronto with a green board, A and I have to be swapped.

SWDIO on pin 2 is an analog input too. After `(gpio-configure 'pin-swdio 'pin-mode-in)` its voltage is `(get-adc 5)`. The VL Bike package has a temperature sensor there.

## 12 V and 5 V for accessories

Pins 17 and 30 are 12 V outputs, for lights, a display or a relay. The 12 V is off when the controller starts. It is switched on with **Auxiliary Output Mode** in **Motor Settings > General > Advanced**, for example On after 2 seconds, or by a script on the motor controller with `(set-aux 1 1)`. From firmware 6.05 `set-aux` sets the mode to Unused by itself, so that the firmware does not switch the output back.

Pins 20 and 33 are 5 V outputs, for a throttle, hall sensors or a GNSS receiver.

Pin 6 is a second switched output of the motor controller. It switches to GND, so a load is connected between battery plus and pin 6, and has to be made for the voltage of the battery. `(set-aux 2 1)` turns it on and `(set-aux 2 0)` off. No setting uses it.

12 V on for a display, from a script on the motor controller:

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

## Outputs for lights on the Express

Outputs 1 to 4 on pins 18, 19, 31 and 32 switch 12 V to loads such as lights and a horn, with up to 2 A each. A load is connected between the output and GND. They belong to the Express, as its pins 0, 1, 2 and 3, so only a script on the Express switches them.

| Pin | Output | Pin of the Express | Use in the VL Bike package |
|---|---|---|---|
| 18 | Output 1 | 0 | Light |
| 19 | Output 2 | 1 | Left indicator |
| 31 | Output 3 | 2 | Right indicator |
| 32 | Output 4 | 3 | Brake light |

![Lights on outputs 1 to 4](img/39-pin-lights.svg)

`(gpio-write 0 1)` turns output 1 on after `(gpio-configure 0 'pin-mode-out)`. With `pwm-start` an output is dimmed.

### Examples for the outputs on the Express

Outputs 1 to 4 of the 39-pin connector are pins 0 to 3 of the Express. Output 1 on, and output 2 blinking as an indicator, from a script on the Express:

```clj
; Runs on the Express (STR365 IO)
(gpio-configure 0 'pin-mode-out)
(gpio-configure 1 'pin-mode-out)
(gpio-write 0 1) ; Output 1 on pin 18 on

(loopwhile-thd 150 t {
    (gpio-write 1 1) ; Output 2 on pin 19
    (sleep 0.4)
    (gpio-write 1 0)
    (sleep 0.4)
})
```

Output 3 at 30 % as a dimmed light, from a script on the Express:

```clj
; Runs on the Express (STR365 IO)
(pwm-start 500 0.0 0 2) ; 500 Hz, off, PWM channel 0 on pin 2, which is output 3
(pwm-set-duty 0.3 0)    ; 30 % on channel 0
```

## Switch inputs through the TCA9535

The switches on the handlebar are read by a TCA9535 IO expander, which the Express reaches over I2C: SDA on its pin 21, SCL on its pin 20, address 0x20. The switch inputs are not on pins of the Express itself, so `gpio-read` does not see them. The library `lib_tca9535`, which is among the packages in VESC Tool, drives the TCA9535. Its pins are numbered 0 to 7 and 10 to 17.

| Pin | Pin of the TCA9535 | Use in the VL Bike package |
|---|---|---|
| 12 | 2 | Left indicator switch |
| 11 | 3 | Right indicator switch |
| 39 | 4 | High beam switch |
| 26 | 7 | Sidestand switch |
| 13 | 10 | Hazard button |
| 25 | 12 | Cruise button |
| 24 | 13 | Park switch |
| 38 | 15 | Not used |
| 37 | 16 | Not used |

### Pull-up or pull-down for the switch inputs

Pin 17 of the TCA9535 is an output that sets how all the switch inputs of the 39-pin connector are pulled. With `(tca9535-write-pins '(17 0))` they are pulled down, so a switch to 12 V reads 1 when it is closed. With `(tca9535-write-pins '(17 1))` they are pulled up, so a switch to GND reads 0 when it is closed. A script with both kinds of switches sets pin 17 before it reads each kind. The inputs take at most 12 V, for example from pins 17 and 30 of the connector, where the 12 V has to be [turned on](#12-v-and-5-v-for-accessories).

![A switch to 12 V and a switch to GND](img/39-pin-switches.svg)

There is no input that is only for a brake switch, so connect it to one of the switch inputs that is not used. In the VL Bike package that is pin 25 of the connector, the cruise button, which also turns the brake light on.

Pins 0, 1, 5 and 6 of the TCA9535 read outputs 1, 2, 3 and 4, so a script can check whether they are on.

### Example for reading the switches on the Express

The switches of the 39-pin connector are read through the TCA9535 with the library `lib_tca9535`. The indicator and high beam switches printed every 0.1 s, from a script on the Express:

```clj
; Runs on the Express (STR365 IO)
(import "pkg@://vesc_packages/lib_tca9535/tca9535.vescpkg" 'tca9535)
(read-eval-program tca9535)

(tca9535-init 0x20 'rate-100k 21 20) ; Address, rate, SDA and SCL
(tca9535-set-dir '(17 out))
(tca9535-write-pins '(17 0)) ; Inputs pulled down, so a closed switch to 12 V reads 1

(loopwhile-thd 150 t {
    ; Left indicator, right indicator and high beam as a list such as (1 0 0)
    (print (tca9535-read-pins 2 3 4))
    (sleep 0.1)
})
```

### Example for switches with noise on their wires

In practice there is almost always noise on the switch inputs of the 39-pin connector, so a script should not trust a single read. Here the indicator and high beam switches are read 5 times in 50 ms, and what most of the reads say counts, from a script on the Express:

```clj
; Runs on the Express (STR365 IO)
(import "pkg@://vesc_packages/lib_tca9535/tca9535.vescpkg" 'tca9535)
(read-eval-program tca9535)

(tca9535-init 0x20 'rate-100k 21 20)
(tca9535-set-dir '(17 out))
(tca9535-write-pins '(17 0))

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
    (print (read-switches))
    (sleep 0.1)
})
```

### Example for an indicator that blinks while its switch is closed

The left indicator on output 2 of the 39-pin connector, which is pin 1 of the Express, blinks while the left indicator switch is closed. The switch is read with `tca9535-read-pins` on pin 2 of the TCA9535, from a script on the Express:

```clj
; Runs on the Express (STR365 IO)
(import "pkg@://vesc_packages/lib_tca9535/tca9535.vescpkg" 'tca9535)
(read-eval-program tca9535)

(tca9535-init 0x20 'rate-100k 21 20)
(tca9535-set-dir '(17 out))
(tca9535-write-pins '(17 0))
(gpio-configure 1 'pin-mode-out)

(loopwhile-thd 150 t {
    (if (= (tca9535-read-pins 2) 1) {
        (gpio-write 1 1)
        (sleep 0.4)
    })
    (gpio-write 1 0)
    (sleep 0.4)
})
```

## USB, CAN and the other pins

- Pins 14 and 15 are the USB of the Express, which VESC Tool connects through. They are its pins 19 and 18.
- Pins 4 and 5 are the CAN-bus that the motor controller and the Express are both on. A display, a BMS and other controllers connect here.
- Pin 27 is pin 9 of the Express. A script on the Express can use it as an input or output. It is also the boot pin of the ESP32-C3, so nothing may pull it low when the controller is switched on.
- Pins 28 and 29 are for the power switch. The controller is on while they are connected. Pin 29 has the full voltage of the battery. How it turns off is set with **Shutdown Mode** in **App Settings > General**.
- Pins 3, 10, 16, 23 and 36 are GND.

## From a switch on the Express to the motor controller

A switch of the 39-pin connector is read on the Express, and the motor is controlled on the motor controller. The script on the Express sends what it reads over the CAN-bus, and the script on the motor controller receives it. The VL Bike package does it this way, with one script for each processor.

The sidestand switch sent five times per second, from a script on the Express:

```clj
; Runs on the Express (STR365 IO)
(import "pkg@://vesc_packages/lib_tca9535/tca9535.vescpkg" 'tca9535)
(read-eval-program tca9535)

(tca9535-init 0x20 'rate-100k 21 20)
(tca9535-set-dir '(17 out))
(tca9535-write-pins '(17 0))

(def buf (bufcreate 1))

(loopwhile-thd 150 t {
    (bufset-u8 buf 0 (tca9535-read-pins 7)) ; 1 when the sidestand switch is closed
    (can-send-sid 31 buf)
    (sleep 0.2)
})
```

### Example for receiving a switch on the motor controller

The Express sends the sidestand switch in CAN frame 31, as above. The throttle does nothing while the switch is closed, or when the frames stop, from a script on the motor controller:

```clj
; Runs on the motor controller
(def stand-down t)       ; Stays t until a frame says otherwise
(def stand-time (systime))

(defun proc-sid (id data)
    (if (= id 31) {
        (setq stand-down (= (bufget-u8 data 0) 1))
        (setq stand-time (systime))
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
    ; The apps, such as the ADC app with the throttle, get no output for the next 0.1 s
    (if (or stand-down (> (secs-since stand-time) 1.0)) (app-disable-output 100))
    (sleep 0.02)
})
```

## How the three controllers differ

The firmware has the same pins on all three for the inputs, the sensors, the UART and the two AUX outputs, and the Express with its outputs and the TCA9535 is the same. The VL Bike package is one package for all of them. They differ in this:

- `hw-reg5-v` is on the Maxim and on the Maxim+ without PH in the hardware name. The Pronto and the Maxim+ with PH do not have it.
- `hw-reg5-en` is only on the Maxim+ without PH in the hardware name.
- The Maxim+ without PH in the hardware name is on exactly while the power switch is closed. The others can keep themselves on, which **Shutdown Mode** sets.

## The VL Bike package

The package VL Bike 39P uses the connector for an electric motorcycle. It has two parts: VL Bike 39P ESP goes on the Express and VL Bike 39P STM on the motor controller.

- The Express part reads the switches through the TCA9535, three times in a row to reject noise, and switches the light, the indicators and the brake light. It sends the state of the switches over the CAN-bus.
- The motor controller part turns the 12 V on, reads the throttle on ADC1 and the brake on ADC2, and sets the current scale and the top speed of the drive mode that a display sends: reverse, neutral or one of three modes for driving.

The **Examples** tab of the Lisp page has drive modes as scripts to start from: `drive_modes_button.lbm` steps through them with a button on ADC2, `drive_modes_can.lbm` takes the mode from the CAN-bus as the package does, and `drive_modes_express_39pin.lbm` sends it from switches of the 39-pin connector.
