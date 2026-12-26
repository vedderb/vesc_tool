---
title: Encoder troubleshooting
keywords: encoder fault, encoder error, encoder not working, encoder spi, no magnet, magnet too strong, sincos, below min amplitude, above max amplitude, resolver lot, resolver dos, resolver los, encoder slip, jerky start, jerks, cogging, motor vibrates, motor locks, wrong direction, detection fails, index not found, noise, interference, hall sensor error, hall sensor fault
sources: bldc encoder/encoder.c encoder_check_faults encoder_index_found terminal_encoder, bldc encoder/enc_abi.c bad_pulses, bldc encoder/enc_sincos.c SINCOS_MIN_AMPLITUDE SINCOS_MAX_AMPLITUDE, bldc encoder/enc_as504x.c data_last_invalid_counter, bldc driver/spi_bb.c spi_bb_check_parity, bldc motor/foc_math.c foc_hall_invalid, bldc motor/mcpwm_foc.c mcpwm_foc_encoder_detect, res/config parameters_mcconf.xml l_additional_faults
---

# Encoder troubleshooting

## Find out if it is the encoder

1. Set **Sensor Mode** to **Sensorless**. If the motor runs well then, the problem is in the encoder or its settings.
2. Select **Encoder** under **Rotor Position** in [Realtime Data](../data-analysis/realtime-data.md) and turn the motor by hand. Look for jumps, a still line or the wrong number of turns.
3. Select **Obs vs Enc** and run the motor with a little throttle. It should stay close to 0.
4. Type `encoder` in the terminal. It shows the errors for most types.

## The motor jerks, vibrates or locks at the start

- **The offset or ratio is wrong.** Run the [detection](setup.md) again. The ratio has to be the number of pole pairs.
- **The encoder or magnet has moved** since the detection.
- **Two motor wires were changed** after the detection.
- **ABI: Encoder counts is wrong.** The angle is then wrong in a part of each turn, and the detection gives a wrong ratio.
- **ABI on a VESC Pronto with a green board:** A and I are swapped, see [connections](connections.md).
- **Sin/cos without a correction table:** see [sin/cos settings](setup.md#sincos-settings).
- **ABI, only at the first start after power on:** the encoder does not help before the index pulse. If it has a PWM signal, use [PWM + ABI](connections.md#abi-encoder-with-pwm). If it is used already, see if [PWM is inverted](connections.md#inverted-pwm).
- **ABI: the index pulse is missing.** The motor turns in open loop without strength. `encoder` shows `Index found: 0` after a full turn.

## It gets worse with current

Noise from the motor wires reaches the encoder signals. If the error rate in `encoder` or the number of jumps grows with the current:

- Move the cable away from the motor wires, make it shorter and use a shielded one.
- Check the GND wire of the encoder.
- For sin/cos, lower **Sin/Cos Filter Constant**.
- Change to a type that is less sensitive, such as ABI.

## The detection fails

- **"Encoder support is not enabled"**: **Sensor Port Mode** is on **Hall Sensors**, was not written to the controller, or needs pins that the controller does not have.
- **Sensor Mode is not on Encoder**: many VESC Labs controllers only prepare the sensor pins for the encoder with that. Write the motor configuration after changing it.
- **A fault stopped the detection**: the message has the name of the fault, and **Terminal > Print Faults** has more about it. Firmware before 8.00 does not send the fault, and the ratio is 0 then. VESC Tool before 8.00 shows the message about encoder support instead.
- **Another ratio each time**: the current is too low to turn the motor, the motor is loaded, or the encoder signal is bad.

## Which faults each type can give

| Sensor Port Mode | Faults |
|---|---|
| AS5047 Encoder | `ENCODER_SPI` |
| AS5X47U Encoder (SPI) | `ENCODER_SPI`, `ENCODER_NO_MAGNET`, `ENCODER_MAGNET_TOO_STRONG`, `ENCODER_FAULT` |
| MT6816 Encoder (SPI) | `ENCODER_SPI`, `ENCODER_NO_MAGNET` |
| MT6835 Encoder (SPI) | `ENCODER_SPI` |
| AMT22 (SW SPI) | `ENCODER_SPI` |
| TLE5012 Encoder (SSC SW), (SSC HW) | `ENCODER_FAULT` |
| Sin/Cos Encoder | `ENCODER_SINCOS_BELOW_MIN_AMPLITUDE`, `ENCODER_SINCOS_ABOVE_MAX_AMPLITUDE` |
| AD2S1205 Resolver | `RESOLVER_LOT`, `RESOLVER_DOS`, `RESOLVER_LOS`, `ENCODER_SPI` |
| BISSC Encoder (SPI) | `ENCODER_SPI`, `RESOLVER_LOT` |
| Custom Encoder | `ENCODER_FAULT`, if the native library checks for it |
| ABI, PWM, PWM + ABI, MA782, TS5700N8501 | None |

- Most of them come when about 5 % of the readings are bad, so single errors do no harm.
- They only come while the encoder is used, which is below **Sensorless ERPM**.
- **No fault does not mean that the encoder is right.** With ABI and PWM a broken wire is not noticed. Before firmware 8.00 an AS5047 that is disconnected can also read as a constant angle without a fault. In `encoder` the value is then always 0 or 65535.
- **Encoder Slip** can be turned on for all types and finds many of these cases, see below.

## Encoder SPI

The readings from the encoder are missing or damaged. Check the wires, the supply, that **Sensor Port Mode** is the right type, and that no app uses the same pins. If it comes with high current, see the part about noise.

On VESC Labs controllers it also comes when **Sensor Port Mode** is set to a type for the COMM port, such as AS5X47U or BiSS-C. Those do not work there, see [connections](connections.md).

## No magnet and magnet too strong

The magnet has to be centered in front of the chip, at the distance in its data sheet, and magnetized across its diameter, with north and south side by side. With `ENCODER_NO_MAGNET` it is too far away, weak or gone. With `ENCODER_MAGNET_TOO_STRONG` it is too close.

## Sin cos amplitude

The controller calculates the strength of the two signals together, which should be 1. Below 0.7 and above 1.3 the reading is bad.

- Both faults: the amplitude or offset settings do not fit the encoder. See [sin/cos settings](setup.md#sincos-settings) for how to find them.
- Below: a wire is broken, the encoder has no supply, or the magnet is too far away.

## Resolver faults

- `RESOLVER_LOS`: the signal is gone. Check that the resolver is connected.
- `RESOLVER_DOS`: the signal is weak or disturbed. Check the wires and the shield.
- `RESOLVER_LOT`: the chip lost track of the angle, for example from noise or a very fast change.

With a BiSS-C encoder, `RESOLVER_LOT` means that the checksum of the data was wrong. Check **Encoder counts**, the transceiver and the cable.

## Encoder fault

The encoder reports a problem by itself, or too many readings of a TLE5012 were bad. Type `encoder` in the terminal for the details. Check the supply, the wires and the magnet.

## Encoder slip

The angle of the encoder and the one that is calculated from the motor differed by more than 15 degrees for more than 0.5 s. The encoder or its magnet slips on the shaft, or the offset is wrong.

It is off by default. Turn it on with **Encoder Slip** in **Motor Settings > General > Advanced > Additional Faults**. It is only checked above 1.1 times **Openloop ERPM**, and only while the encoder is used, so **Sensorless ERPM** has to be higher than that.

## Hall sensors

**There is no fault for hall sensors.** When a sensor or wire is broken, the controller sees impossible values and starts the motor as without sensors, or the motor jerks at the start.

1. Run the hall sensor detection in **Motor Settings > FOC > Hall Sensors**. If it fails, a sensor or wire is broken, or the port has no supply.
2. The table should have six values between 0 and 200, and 255 at the first and last place. More places with 255 mean that a sensor does not change.
3. Until it is repaired, set **Sensor Mode** to **Sensorless**. The motor then runs, with a weaker start.
