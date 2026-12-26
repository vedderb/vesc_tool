---
title: Pins of the VESC Express
keywords: vesc express, express pins, nanolog, rmcore, wcore, vl link, duet expr, str365 io, connector, esp32, esp32-c3, esp32c3, devkit, gpio, pins, pinout, which pin, free pin, adc, analog input, analog sensor, read voltage, voltage divider, potentiometer, servo, servo signal, rc signal, pwm, fan, digital input, button, switch, transistor, pull-up, uart, gnss, gps, gps connector, i2c, sda, scl, sd card, memory card, usb, boot pin, bootloader, strapping, transceiver, addressable led, gpio-configure, gpio-read, gpio-write, get-adc, pwm-start, pwm-set-duty, pwm-stop, uart-start, i2c-start, can-start, f-connect, rgbled-init, main-init-done
sources: vesc_express main/lispif_vesc_extensions.c ext_get_adc ext_pwm_start ext_pwm_set_duty ext_pwm_stop ext_gpio_configure ext_uart_start ext_i2c_start ext_can_start ext_main_init_done, vesc_express main/adc.c adc_init, vesc_express main/hwconf/hw.h HW_ADC_CH0, vesc_express main/utils.c utils_gpio_is_valid, vesc_express main/main.c ublox_init lispif_init, vesc_express main/comm_wifi.c LED_RED_ON, vesc_express main/comm_ble.c LED_BLUE_ON, vesc_express main/hwconf/trampa/hw_xp_t.h SD_PIN_MOSI, vesc_express main/hwconf/vesc/nanolog/hw_nanolog.h SD_PIN_MOSI, vesc_express main/hwconf/vesc/duet/hw_duet.h SD_PIN_MOSI, vesc_express main/hwconf/vesc/link/hw_link.h SD_PIN_MOSI, vesc_express main/hwconf/vesc/rmcore/hw_rmcore.h CAN_TX_GPIO_NUM, vesc_express main/hwconf/vesc/wcore/hw_wcore.h CAN_TX_GPIO_NUM, vesc_express main/hwconf/vesc/hw_str365.h SD_PIN_MOSI, vesc_express main/hwconf/devkits/hw_devkit_c3.h HW_UART_COMM, vesc_express main/hwconf/seeed/hw_seeed_esp32c3.h CAN_TX_GPIO_NUM
---

# Pins of the VESC Express

A LispBM script on the VESC Express can use the pins of its processor directly, to read a voltage or a switch, to turn something on, or for PWM. In a script a pin is the number of its GPIO, such as 3 for GPIO 3.

Most hardware has the ESP32-C3, which this page is about. [Other processors](#other-processors) have other pins.

## What each pin can do

![The pins of the ESP32-C3 and what they can be used for](img/express-pins.svg)

| GPIO | What it can do |
|---|---|
| 0 to 4 | Digital inputs and outputs, PWM, UART, I2C, addressable LEDs and reading a voltage with the ADC |
| 5 to 8, 10 | The same, but not the ADC |
| 9 | As 5 to 8. It is also the boot pin: when it is low while the Express starts, the firmware does not start. |
| 11 to 17 | Nothing, as the flash memory is on them |
| 18, 19 | USB D- and D+. USB stops when a script uses them. |
| 20, 21 | RX and TX of the UART on hardware that has one, and otherwise as 5 to 8 |

The pins work with 3.3 V and are not made for 5 V.

## Pins on the connectors

These pins are on a connector of the hardware from VESC Labs. The name is the one that VESC Tool shows as **Hardware** on the **Firmware** page:

| Name | GPIO on a connector |
|---|---|
| Nanolog | 4, 9, 20, 21 |
| Duet Expr | 20, 21 |
| Rmcore | 0, 1, 3, 4, 5, 6, 7, 8 |
| Wcore | 0, 1, 3, 4, 5 |
| STR365 IO | 0, 1, 2, 3, 9 |

- **Nanolog**: the UART connector has GPIO 4, 3.3 V, TX (GPIO 21), RX (GPIO 20), GND and GPIO 9, in that order.
- **Duet Expr**, which is in the VESC Duet: the GPS connector has GND on pin 1, RX (GPIO 20) on pin 2, TX (GPIO 21) on pin 3 and 5 V on pin 4.
- **Rmcore**: In 1 to In 4 are GPIO 0, 1, 3 and 4. Pin 1 is 5 V, pin 2 the input and pin 3 GND. Out 1 to Out 4 are GPIO 5, 6, 7 and 8. When one is on, pin 1 is connected to GND. Pin 2 is the supply voltage, so a lamp goes between the two.
- **Wcore**: In 1 to In 3 are GPIO 0, 1 and 3, with the same three pins as on the Rmcore. In 4 and In 5 are GPIO 4 and 5 on pin 1, with GND on pin 2. They take 3.3 V and can be inputs or outputs. Each has a 10 kOhm pull-up to 3.3 V on the board.
- **STR365 IO** is in the Maxim, Maxim+ and Pronto. GPIO 0 to 3 are outputs 1 to 4 of the [39-pin connector](39-pin-connector.md), and GPIO 9 is its pin 27.

The 5 V on the inputs of the Rmcore and Wcore is off until a script turns it on, which also turns on the LEDs on the board:

```clj
; Runs on the Express (Rmcore or Wcore)
(gpio-configure 10 'pin-mode-out)
(gpio-write 10 1)
```

The VL Link uses all of its pins itself. For other hardware, look in its datasheet.

## Pins that are taken

CAN and the SD card already have some of the pins. A script gets no error when it uses one of them, but what is on that pin stops working.

| Name | CAN TX, RX | SD card MOSI, MISO, SCK, CS |
|---|---|---|
| Nanolog | 0, 1 | 7, 8, 6, 5 |
| Duet Expr | 8, 7 | 10, 5, 4, 6 |
| Rmcore | 21, 20 | none |
| Wcore | 21, 20 | none |
| STR365 IO | 8, 7 | 10, 5, 4, 6 |
| VL Link | 0, 1 | 5, 10, 4, 9 |
| VESC Express T | 1, 0 | 4, 6, 5, 7 |
| Devkit C3 | none | none |
| Seeed ESP32-C3 | 3, 2 | none |

- LEDs: the Rmcore and Wcore have two addressable LEDs on GPIO 2, and more can be connected to the LED connector of the Wcore. The VESC Express T has a red LED on GPIO 2 and a blue one on GPIO 3. The Duet has a blue one on GPIO 3.
- UART: the Nanolog, Duet, VESC Express T, Devkit C3 and Seeed ESP32-C3 have it on RX 20 and TX 21. The Devkit C3 has the VESC protocol on it, and the others look for a GNSS receiver when they start. How to use these pins for something else is [below](#uart-and-i2c).
- I2C: the battery gauge of the Wcore is on SDA 7 and SCL 8.
- Hardware without a CAN transceiver or an SD card can get one on any free pins. A script connects them with `(can-start tx rx)` and `(f-connect mosi miso sck cs)`.

## Analog inputs (ADC)

`(get-adc 4)` is the voltage on GPIO 4 in V. The number can be 0 to 4 and is the same as the GPIO. Nothing has to be set up before.

On the connectors, the Nanolog has one such pin, GPIO 4. The Rmcore and Wcore have four, In 1 to In 4. The Duet and the STR365 IO have none.

- It measures from 0 to 2.5 V. Above that it is less exact.
- For more than that use a voltage divider. Two equal resistors, such as 10 kOhm each, make 2.5 V of 5 V: one from the sensor to the pin and one from the pin to GND.
- In 1 to In 4 on the Rmcore and In 1 to In 3 on the Wcore already have such a divider on the board, so `get-adc` gives half of the voltage on the connector.
- In 4 on the Wcore has a pull-up instead, so a divider with 10 kOhm resistors gives wrong values there. Use In 1 to In 3 for a sensor with 0 to 5 V.
- When a script has used the pin for something else, `(gpio-configure 4 'pin-mode-analog)` makes it an analog input again.

This reads a sensor with 0 to 5 V through a divider on GPIO 4 of the Nanolog, and filters out noise. For In 1 on the Rmcore or Wcore, use `(get-adc 0)` and connect the sensor without a divider:

```clj
; Runs on the Express (Nanolog)
; GPIO 4 has half of the voltage of the sensor
(defun sensor-volts () (* 2.0 (get-adc 4)))
(def volts (sensor-volts))

(loopwhile-thd 150 t {
    ; 20 % of the new value each time
    (setq volts (+ (* 0.8 volts)
                   (* 0.2 (sensor-volts))))
    (sleep 0.01)
})
```

## PWM

`(pwm-start freq duty channel pin bits)` starts PWM on any pin that is not taken, without `gpio-configure`. There are four channels, 0 to 3, each with its own pin and frequency. The duty cycle is 0.0 to 1.0.

```clj
; Runs on the Express (Nanolog)
; 20 kHz, on 30 % of the time, channel 1, GPIO 4
(pwm-start 20000 0.3 1 4)
(sleep 5.0)
(pwm-set-duty 0.6 1) ; Now 60 %
(sleep 5.0)
(pwm-stop 1) ; The pin is low
```

- The number of bits is 2 to 14, and 10 when it is left out. More bits give finer steps, but a lower highest frequency: about 78 kHz with 10 bits, 19 kHz with 12 bits and 4.8 kHz with 14 bits. Above that `pwm-start` fails with `Invalid bit and frequency combination`.
- The same error comes when a channel with 50 Hz and 10 bits runs together with a faster one, as all channels share one clock. With 14 bits for the 50 Hz they work together.
- PWM goes on when the script stops. Use `pwm-stop` to turn it off.

### Example: servo

A servo takes a pulse every 20 ms, which is PWM with 50 Hz. A pulse of 1 ms is one end, 1.5 ms the middle and 2 ms the other end. The Express does not have `set-servo`, so a script calculates the duty cycle:

```clj
; Runs on the Express (Nanolog)
; The duty cycle for a pulse of ms every 20 ms
(defun servo-duty (ms) (/ ms 20.0))

; 50 Hz, channel 0, GPIO 4, 14 bits
(pwm-start 50 (servo-duty 1.5) 0 4 14)
(sleep 1.0)
; To one end
(pwm-set-duty (servo-duty 1.0) 0)
```

With 14 bits the servo moves in steps of about 0.001 ms, and with 10 bits only in steps of 0.02 ms. It needs a supply of its own, with GND connected to that of the Express.

## Read a button and turn something on

`gpio-configure` sets what a pin is, `gpio-read` reads 1 or 0, and `gpio-write` turns it on or off:

```clj
; Runs on the Express (Wcore, In 4 and In 5)
; A button from GPIO 4 to GND, with pull-up
(gpio-configure 4 'pin-mode-in-pu)
(gpio-configure 5 'pin-mode-out)

(loopwhile-thd 150 t {
    ; GPIO 5 is on while the button is pressed
    (var pressed (= (gpio-read 4) 0))
    (gpio-write 5 (if pressed 1 0))
    (sleep 0.02)
})
```

- Modes for inputs are `'pin-mode-in`, `'pin-mode-in-pu` with pull-up and `'pin-mode-in-pd` with pull-down.
- `'pin-mode-out` is a signal with 3.3 V. A lamp, a relay or a fan needs a transistor or a driver in between, which Out 1 to Out 4 of the Rmcore already have.
- The pin stays on or off when the script stops.
- Addressable LEDs, such as WS2812, can be on any pin that is not taken, with `(rgbled-init pin)`.

## UART and I2C

Both can be on any pins that are not taken. Always set the pins for I2C, as the default ones, SDA 7 and SCL 6, are taken on the VESC Express T, Nanolog, Duet and STR365 IO, and are outputs on the Rmcore:

```clj
; Runs on the Express (Nanolog)
; SDA on GPIO 4 and SCL on GPIO 9
(i2c-start 'rate-400k 4 9)
```

A UART is started with `(uart-start 1 rx tx baud)`.

On the Nanolog and the Duet, RX 20 and TX 21 can be used for something else when no GNSS receiver is connected. The firmware looks for a receiver after the script has started, so wait until that is done, which takes some seconds:

```clj
; Runs on the Express
(loopwhile (not (main-init-done))
    (sleep 0.1))
; UART 0 is the one for GNSS
(uart-start 1 20 21 115200)
```

After that `gpio-configure`, `pwm-start` and `i2c-start` can use the two pins too.

## Other processors

The firmware also runs on hardware with other processors, where the pins are:

| Chip | `get-adc` 0 to 4 | USB D-, D+ | UART TX, RX |
|---|---|---|---|
| ESP32-C3 | 0, 1, 2, 3, 4 | 18, 19 | 21, 20 |
| ESP32 | 36, 37, 38, 39, 32 | none | 1, 3 |
| ESP32-C6 | 0, 1, 2, 3, 4 | 12, 13 | 16, 17 |
| ESP32-S3 | 1, 2, 3, 4, 5 | 19, 20 | 43, 44 |

The UART is that of the devkits. The devkits with ESP32-S3 have CAN on TX 16 and RX 17, and the other devkits need `(can-start tx rx)`.
