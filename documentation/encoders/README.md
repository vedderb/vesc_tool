---
title: Encoders overview
keywords: encoder, position sensor, rotor position, magnetic encoder, absolute encoder, which encoder, supported encoders, abi, sin cos, sincos, resolver, as5047, as5047p, as5147u, as5247u, mt6816, mt6835, ma782, amt22, tle5012, ts5700n8501, biss-c, bissc, mt6701, custom encoder, hall sensors, servo, position control, sensored
sources: bldc datatypes.h SENSOR_PORT_MODE_PWM_ABI_INVERTED, bldc encoder/encoder.c encoder_init encoder_index_found m_enc_custom_read_deg, bldc motor/foc_math.h foc_correct_encoder_sl, bldc motor/foc_math.c p_sl_rad_hi, bldc conf_general.c conf_general_autodetect_apply_sensors_foc, res/config parameters_mcconf.xml m_sensor_port_mode foc_sensor_mode foc_sl_erpm
---

# Encoders

An encoder measures the angle of the motor. With it the motor starts smoothly with full torque from standstill, and position control works.

| Page | What it has |
|---|---|
| [Setup](setup.md) | Settings, detection, and how to check that the encoder is right |
| [Connections](connections.md) | Where each type is connected, and which apps have to be off |
| [Troubleshooting](troubleshooting.md) | Encoder faults, jerky starts, noise |

## Do I need one?

- **Not for most vehicles.** Without a sensor the motor starts well as long as it can turn a little, and at higher speed the controller does not use the encoder anyway.
- **Hall sensors** are enough for a strong start from standstill. Many hub motors have them.
- **Position control, robots and machines** need an encoder, as does exact speed control close to standstill.

## Which type

VESC Labs makes two magnetic encoders, one with ABI and one with sin/cos signals. Both go on the sensor port of its controllers, except on VESC Minim, where only the ABI encoder does.

- **ABI** is digital and exact. It has a PWM signal too, which gives the angle at power on. Connect it and use [PWM + ABI](connections.md#abi-encoder-with-pwm).
- **Sin/cos** knows the angle at power on, needs only 4 wires and is robust against noise. It has to be calibrated, see [sin/cos settings](setup.md#sincos-settings).

## Supported types

Choose the type in **Motor Settings > General > Sensors > Sensor Port Mode**. These go on the sensor port and work on VESC Labs controllers with one motor:

| Sensor Port Mode | Knows the angle at power on | Notes |
|---|---|---|
| ABI Encoder | No, after the index pulse | Up to one turn in open loop to find it. For encoders without PWM. |
| Sin/Cos Encoder | Yes | Sin on Hall 1 and cos on Hall 2. Not for VESC Minim, see [connections](connections.md#vesc-minim). |
| PWM + ABI, PWM + ABI Inverted | Yes, from the PWM signal | Then as fast as ABI, and nearly always the better choice when the encoder has PWM. The PPM app has to be off. |
| PWM | Yes | Simple, but slower than the others. The PPM app has to be off. |
| AS5047 Encoder | Yes | The setup finds it by itself |
| AMT22 (SW SPI), TLE5012 Encoder (SSC SW) | Yes | Before firmware 8.00, turn off the UART app on VESC Maxim, Maxim+ and Pronto |
| Custom Encoder | Depends | The angle comes from a LispBM script with `set-encoder` or from a native library |

These need pins on the COMM port that VESC Labs controllers do not have, see [connections](connections.md):

| Sensor Port Mode | Knows the angle at power on | Notes |
|---|---|---|
| AS5X47U Encoder (SPI) | Yes | AS5147U and AS5247U, with checksum and diagnostics |
| MT6816 Encoder (SPI), MT6835 Encoder (SPI), MA782 | Yes | |
| BISSC Encoder (SPI) | Yes | Needs an RS422 transceiver |
| TLE5012 Encoder (SSC HW) | Yes | |
| AD2S1205 Resolver | Yes | A resolver with this chip in between |
| TS5700N8501 Encoder, also (Multiturn) | Yes | Needs an RS485 transceiver |

An encoder that is not in the list often has an ABI or PWM output that works.

**VESC Duet and Duet XS** only support hall sensors. The ABI encoder of VESC Labs works there [as hall sensors](connections.md#vesc-labs-abi-encoder-as-hall-sensors), for motors with at most 32 poles.

## When the encoder is used

With **Sensor Mode** set to **Encoder**, the encoder is used below **Sensorless ERPM**. Above it the angle comes from the voltages and currents of the motor, as without a sensor. The change is 5 % above that speed when accelerating and 5 % below when slowing down.

- An encoder fault only stops the motor while the encoder is used, so a broken encoder is often first noticed at low speed.
- For exact position control at all speeds, set **Sensorless ERPM** above the highest speed of the motor.

**AB Encoder (No Index Pulse)** is for ABI encoders without the index wire. The motor starts without a sensor, and the encoder is used after the motor has been above **Sensorless ERPM** once.
