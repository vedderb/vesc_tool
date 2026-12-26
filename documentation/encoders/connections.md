---
title: Encoder connections
keywords: encoder wiring, connect encoder, maxim, pronto, classic, duet, minim adc1 adc2, sensor port, uart shared, encoder pinout, pins, hall port, hall sensor port, comm port, spi, sck, miso, cs, nss, hall1, hall2, hall3, 5v, 3.3v, supply, shielded cable, rs485, rs422, adc1, adc2, sin, cos, index, a b i z, abi encoder pwm, pwm + abi, pwm and abi, ppm input, cold start, pwm inverted, pwm wrong direction, swap a and b, qs motor, mt6816, wire colors, cable colors, red, black, yellow, green, blue, white, orange, brown, qs128, qs138, qs155, qs165, qs180, sia155, pin order, pin numbers, pin 1, where is the sensor port, encoder as hall sensors, hall sensor mode, hall mode, hall emulation, mt6701, dual motor controller, duet encoder, pole pairs, i2c
sources: bldc encoder/encoder_cfg.c encoder_cfg_as504x encoder_cfg_amt22 encoder_cfg_ABI encoder_cfg_mt6816 encoder_cfg_bissc encoder_cfg_TS5700N8501, bldc encoder/encoder.c SENSOR_PORT_3V3 SENSOR_PORT_5V APP_ADC_UART, bldc hwconf/hw.h ENCODER_SIN_VOLTS HW_SPI_PORT_SCK, bldc hwconf/vesc/maxim/hw_maxim_core.c SENSOR_PORT_MODE_SINCOS HW_ADC_EXT3_PIN, bldc hwconf/vesc/classic/hw_classic_core.c SENSOR_PORT_MODE_SINCOS, bldc hwconf/vesc/minim/hw_minim_core.h HW_ADC_EXT2_PIN, bldc encoder/enc_pwm.c HW_ICU_DEV servodec_stop m_update_abi, bldc encoder/encoder.c ENCODER_TYPE_PWM_ABI SENSOR_PORT_MODE_PWM_ABI_INVERTED, res/config parameters_mcconf.xml m_sensor_port_mode, vesc_pkg mt6701_config/main.lisp connect-encoder config-encoder conf-basics, vesc_pkg mt6701_config/ui.qml polePairs, bldc lispBM/lispif_vesc_extensions.c ext_i2c_start, bldc hwconf/vesc/duet/hw_duet_core.h HW_HALL_ENC_PIN1 HW_UART_RX_PIN
---

# Encoder connections

Which wire of the encoder goes to which pin, and which apps have to be off. The manual of the controller shows where the pins are.

The numbers in the pictures are the pins on VESC Labs controllers. Other controllers can have another order.

## Pins of the VESC Labs sensor port

![The pins of the sensor port, and where it is on each controller](img/sensor-port.svg)

VESC Minim, Classic, Classic+, Duet and Duet XS have a sensor port with 6 pins in the same order. The picture shows the controllers from above, with the pins in their colors. Pin 1 is GND.

VESC Maxim, Maxim+ and Pronto have the same signals in the [39-pin connector](../controllers/39-pin-connector.md):

| Signal | Sensor port | 39-pin connector |
|---|---|---|
| GND | 1 | 10, 23 or 36 |
| Hall 3 | 2 | 34 |
| Hall 2 | 3 | 21 |
| Hall 1 | 4 | 8 |
| Temp | 5 | 7 |
| 5 V | 6 | 20 or 33 |

- **PPM input:** pin 1 is GND, pin 2 is 5 V and pin 3 is the signal. On VESC Minim the signal is on pin 8 of the IO connector, and in the 39-pin connector on pin 35.
- Older datasheets of VESC Classic+ count the pins of the sensor port from the other end, with 5 V as pin 1. The order is the same.

## Hall sensors

![Hall sensors on the sensor port](img/hall-sensors.svg)

Hall sensors go on the sensor port with 5 V, GND and three signals. The order of the three signals does not matter, as the detection of the motor finds it. The temperature sensor of the motor is connected between its pin and GND. In some motors one side of it is on the shared GND already.

## VESC Labs controllers: ABI, sin/cos, AS5047

On VESC Labs controllers the encoder goes on the sensor port, on the same pins as hall sensors:

| Encoder | Hall 1 | Hall 2 | Hall 3 |
|---|---|---|---|
| ABI Encoder | A | B | Index (I or Z) |
| Sin/Cos Encoder, not on Minim | Sin | Cos | Not used |
| PWM + ABI | A | B | Index, and PWM on the PPM input |
| AS5047 Encoder | SCK | MISO | CS |

The supply is 5 V and GND from the same port. The AS5047 has a MOSI pin too, which the controller does not use here. It has to be connected to the supply of the AS5047, unless the board that the AS5047 is on does that already.

![Sin/cos encoder on the sensor port](img/sin-cos.svg)

![AS5047 on the sensor port](img/as5047.svg)

- **ABI:** connect the PWM signal of the encoder too when it has one, see [ABI encoder with PWM](#abi-encoder-with-pwm).
- **VESC Minim** differs from the others, see [below](#vesc-minim).
- **VESC Duet and Duet XS** only support hall sensors. The ABI encoder of VESC Labs works there [as hall sensors](#vesc-labs-abi-encoder-as-hall-sensors).
- **VESC Maxim, Maxim+ and Pronto** share the sensor pins with the UART. From firmware 7.00 the UART pins are released by themselves when a sensor is used, and before that the UART app has to be turned off. For AMT22 and TLE5012 this works from firmware 8.00. The buttons for reverse and cruise control in the ADC app are on the same pins, so they cannot be used together with a sensor.
- **VESC Pronto shipped until 2026-03-15**, with a green board: A and I of the ABI encoder are swapped on the board. Swap the two wires of the encoder. Later boards are black and correct.
- **SPI encoders for the COMM port**, such as AS5X47U, MT6816, MT6835, MA782 and BiSS-C, do not work on VESC Labs controllers, as there is no SPI clock on a pin that the firmware can use for them. From firmware 8.00 they give the fault `ENCODER_SPI`. Use one of the types in the table.

## ABI encoder with PWM

If the ABI encoder has a PWM signal too, you almost always want to use it. A and B only tell how far the motor has turned. Without PWM the encoder does not help after power on until the index pulse has come, which can take one turn of the motor. With PWM the controller knows the angle at once.

![ABI encoder on the sensor port, with its PWM signal on the PPM input](img/abi.svg)

1. Connect PWM to the PPM input, and the other wires to the sensor port.
2. Turn off the PPM app, as it uses the same input.
3. Set **Sensor Port Mode** to **PWM + ABI**. The controller takes the angle from PWM at the start, and then uses ABI. If the angle is wrong after power on, see [Inverted PWM](#inverted-pwm).
4. Set **Encoder counts**. The ABI encoder of VESC Labs has 1024 counts. QS motors usually have 1024 pulses, which is 4096 counts, see [Encoder counts](setup.md#encoder-counts).

The ABI encoder of VESC Labs has PWM. For an encoder without it, use **ABI Encoder**.

## VESC Labs ABI encoder as hall sensors

The ABI encoder of VESC Labs can send the signals of hall sensors too. That way it works with controllers that do not support ABI, such as VESC Duet and Duet XS. The position is less exact than with ABI at low speed, but better than with normal hall sensors, as the signals change at the right angles.

You need to know how many poles the motor has, which is the number of magnets. The setting is the number of pole pairs, which is half of that. The encoder supports up to 16 pole pairs, so the motor can have at most 32 poles.

First set the number of pole pairs. This is done once, and the encoder remembers it:

![7-pin connector of the ABI encoder on the UART pins of the controller](img/abi-i2c.svg)

1. Set the switch on the encoder to I2C.
2. Connect the 7-pin connector of the encoder as in the picture. The connector is called AUX on VESC Duet, and IO on Duet XS, Classic and Classic+. On VESC Maxim, Maxim+ and Pronto connect A to Hall 1 and B to Hall 2 instead.
3. Install **VL ABI Encoder Config** from **VESC Packages** on the controller.
4. Open the tab **AppUi** on the page **Welcome & Wizards**, select the number of **Pole Pairs** and press **Write**. It is done when it says `Done!`. If it says `No response from encoder`, check the switch and the wires.
5. Set the switch back to ABI.

Then use the 6-pin connector of the encoder instead:

![6-pin hall sensor connector of the ABI encoder on the sensor port](img/abi-hall.svg)

1. Connect it to the sensor port, from pin 1 to pin 1, pin 2 to pin 2 and so on. Hall 1 and Hall 3 change places that way, which does not matter for hall sensors. PWM is not needed.
2. Set **Sensor Port Mode** to **Hall Sensors**.
3. Run **Setup Motors FOC**, which finds the hall sensors.

- The temperature sensor of the motor can be connected to the 2-pin connector of the encoder. It then goes to Temp on the sensor port.
- The setup over RX and TX turns off the UART app. Turn it on again if you use it.
- For two motors, set up both encoders one after the other on the same connector. The package can be removed afterwards.

## Inverted PWM

With some ABI encoders the angle from PWM goes down when the angle from A and B goes up. There is no convention for this, so encoders differ, and VESC Tool calls it inverted. QS motors often have it that way, for example QS165 V3 and QS155, and so do encoders with the chip MT6816. The angle is then wrong after power on, and the motor starts badly or not at all. To see it:

1. Set **Sensor Port Mode** to **PWM** and write the motor configuration.
2. Select **Encoder** under **Rotor Position** in [Realtime Data](../data-analysis/realtime-data.md). Turn the motor by hand and see if the angle goes up or down.
3. Do the same with **ABI Encoder**, and turn the motor in the same direction.

If one goes up and the other down, use **PWM + ABI Inverted**, which firmware 8.00 and later have. Or swap the wires A and B, which works with all firmware. Then run the [encoder detection](setup.md) again.

## Wire colors of QS motors

QS128, QS155 and QS165 V3 with an ABI encoder have these wires. Other QS motors can have other colors.

| Color | Signal | Connect to |
|---|---|---|
| Red | 5 V | 5 V |
| Black | GND | GND |
| Yellow | A | Hall 1 |
| Green | B | Hall 2 |
| Blue | Z, the index | Hall 3 |
| White | PWM | Signal of the PPM input |
| Orange | Temp. sensor, T+ | Temp |
| Brown | Temp. sensor, T- | GND |

## VESC Minim

- **ABI** goes on the sensor port, with A on Hall 1, B on Hall 2 and the index on Hall 3. [PWM](#abi-encoder-with-pwm) goes on the PPM input.
- **AS5047** goes on the sensor port too, with SCK on Hall 1, MISO on Hall 2 and CS on Hall 3.
- The UART is on the connector for the display and not on the sensor pins, so a display can be used together with the encoder.
- **Sin/cos** is not on the sensor port. The firmware reads sin on ADC1 and cos on ADC2, which are the inputs for throttle and brake on the connector for the display. They are not made for an encoder, and the ADC app cannot be used at the same time. Use an ABI or AS5047 encoder instead.

## Sin/cos

The sin/cos encoder needs 4 wires: 5 V, GND, sin and cos. On VESC Classic, Classic+, Maxim, Maxim+ and Pronto sin is on Hall 1 and cos on Hall 2. VESC Minim has sin on ADC1 and cos on ADC2 instead, which is not recommended, see [VESC Minim](#vesc-minim). If the two are swapped, the encoder counts in the other direction, and the detection takes care of it with **Encoder Inverted**.

The offset and amplitude settings are in **Motor Settings > General > Sensors**: **Sine Offset**, **Sine Amplitude**, **Cosine Offset** and **Cosine Amplitude**. They are the voltages that the processor sees. The inputs have voltage dividers, so **the voltage at the connector is higher and cannot be used for the settings**. See [sin/cos settings](setup.md#sincos-settings) for how to find them. The default is a signal around 1.65 V that goes 1 V up and down.

## Other controllers: sensor port

ABI, AS5047 and PWM + ABI are connected as in the table above. These use the same pins:

| Encoder | Hall 1 | Hall 2 | Hall 3 |
|---|---|---|---|
| AMT22 (SW SPI) | SCK | MISO | CS |
| TLE5012 Encoder (SSC SW) | SCK | DATA | CS |

- AMT22: connect MOSI of the encoder to GND.
- Turn off the UART app for them on controllers where the UART is on the same pins.
- Sin and cos are on pins of their own on some controllers, and on ADC1 (sin) and ADC2 (cos) on the rest. The ADC app cannot use the same pins then.
- Older controllers often have filters on the hall sensor inputs. They are good for hall sensors, but can be too slow for these signals, also for ABI at high speed.
- Controllers that can switch the voltage of the sensor port give 3.3 V for AS5047, AS5X47U and MA782, and 5 V for the others. Check that the encoder can take the voltage.

## Other controllers: COMM port

These need a controller with SPI on the COMM port.

| Encoder | Pins | Apps that have to be off |
|---|---|---|
| AS5X47U, MT6816, MT6835, MA782 | SCK, MISO, MOSI, NSS (CS) | ADC, UART and I2C |
| AD2S1205 | SCK, MISO, NSS (CS) | ADC, UART and I2C |
| BISSC | CLK on SCK and data on MISO, through an RS422 transceiver such as MAX490 | ADC, UART and I2C |
| TLE5012 (SSC HW) | SCK, data on MOSI, NSS (CS) | ADC, UART and I2C |
| TS5700N8501 | TX and RX, through an RS485 transceiver such as ADM485, with ADC1 as direction | UART and ADC. The controller turns them off by itself. |

On most of them SCK is the same pin as ADC1, MISO is ADC2, and NSS is either a pin of its own or RX.

## PWM

This is for encoders that only have PWM. With A and B too, use [PWM + ABI](#abi-encoder-with-pwm).

Connect the signal to the PPM input. The width of the pulse in relation to its period is the angle. The PPM app has to be off.

## Cable

- Keep it short, and away from the motor wires. SPI is made for some centimeters on a board, not for long cables.
- Use a shielded cable, with the shield connected to GND at the controller only.
- For longer cables ABI, sin/cos, BiSS-C and RS485 are better.
