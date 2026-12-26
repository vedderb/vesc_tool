---
title: Encoder setup
keywords: encoder setup, sin cos setup, sin/cos calibration, sine offset, sine amplitude, correction table, encoder error, configure encoder, detect encoder, encoder detection, encoder offset, encoder ratio, encoder inverted, encoder counts, cpr, ppr, qs motor counts, resolution, pole pairs, sensor port mode, sensor mode, foc_encoder_detect, position control, servo, calibrate
sources: bldc motor/mcpwm_foc.c mcpwm_foc_encoder_detect it_rat, bldc terminal.c foc_encoder_detect, bldc encoder/enc_abi.c TIM_SetAutoreload, bldc lispBM enc-corr get-adc, bldc encoder/enc_sincos.c enc_corr_en, vesc_tool widgets/detectfocencoder.cpp measureEncoder, pages/pagefoc.cpp detectFocEncoder, res/config parameters_mcconf.xml m_encoder_counts foc_encoder_offset foc_encoder_ratio foc_encoder_inverted foc_sl_erpm p_pid_ang_div
---

# Encoder setup

The motor has to be able to turn freely. It turns slowly in both directions during the detection.

1. **Connect the encoder**, see [connections](connections.md).
2. **Set up the motor without the encoder first**, with **Setup Motors FOC**. The detection of the encoder needs a motor that is controlled well.
3. **Choose the type** in **Motor Settings > General > Sensors > Sensor Port Mode**. For an ABI encoder with a PWM signal use [PWM + ABI](connections.md#abi-encoder-with-pwm). For ABI and BiSS-C also set **Encoder counts**, see below. Set **Sensor Mode** in **Motor Settings > FOC > General** to **Encoder**, and write the motor configuration. Do not use the throttle until the detection is done. For sin/cos, find the [sin/cos settings](#sincos-settings) now.
4. **Check the signal.** Select **Encoder** under **Rotor Position** in [Realtime Data](../data-analysis/realtime-data.md) and turn the motor by hand. The line should go smoothly from 0 to 360 degrees once per turn.
5. **Detect.** Go to **Motor Settings > FOC > Encoder** and press **Start** under **Detect Encoder**. The current has to be high enough to turn the motor against its friction.
6. **Check the ratio.** It has to be the number of pole pairs, which is half the number of magnets, when the encoder is on the motor shaft. Then press **Apply**.
7. **Write the motor configuration.** Without that the result is not used.
8. **Test.** Give a little current and check that the motor starts smoothly in both directions, also when you hold it back a bit.

The setup finds an AS5047 on the hall sensor port by itself. For all other types follow the steps.

## Sin/cos settings

The controller needs the middle and the size of the two signals. Find them before the detection:

1. Set **Sensor Port Mode** to **Sin/Cos Encoder** and **Sensor Mode** to **Encoder**, and write the motor configuration. With **Sensor Mode** on **Hall Sensors** VESC Classic, Classic+, Maxim, Maxim+ and Pronto pull these inputs high, so the voltages are wrong.
2. Look at the voltages while you turn the motor slowly by hand, at least one full turn of the encoder. From firmware 6.06 a LispBM script reads them with `(get-adc 20)` for sin and `(get-adc 21)` for cos. The LispBM example `encoder_sincos_cal.lbm` does that and calculates the four values while it runs: `s-ofs`, `s-amp`, `c-ofs` and `c-amp`. The package **Oscilloscope** also shows the voltages.
3. Note the highest and the lowest voltage of each signal.
4. **Sine Offset** is the middle: (highest + lowest) / 2. **Sine Amplitude** is half of the difference: (highest - lowest) / 2. Do the same for cos.

Do not use voltages that are measured at the connector, as the inputs have voltage dividers.

**Correction table.** Sin/cos encoders are nearly always a bit off in a way that repeats each turn, which makes the motor noisy or uneven. From firmware 6.06 the controller can correct that. The LispBM example `test_encoder.lbm` measures the error with `test-encoder`, stores the table with `appy-error-map` and turns it on. The motor spins up several times for that and has to be free. Do it after the detection.

## The values

| Setting | What it is |
|---|---|
| **Encoder Offset** | Angle between the zero of the encoder and the zero of the motor, in electrical degrees. It changes when the encoder or its magnet is moved. |
| **Encoder Ratio** | Electrical turns of the motor for each turn of the encoder. A motor with 14 magnets and the encoder on its shaft has 7. |
| **Encoder Inverted** | The encoder counts down when the motor turns forward |
| **Sensorless ERPM** | Above this speed the encoder is not used, see the [overview](README.md) |

The detection rounds the ratio to a whole number.

Run the detection again after moving the encoder or its magnet, and after changing two motor wires. **Invert Motor Direction** does not need a new detection.

## Encoder counts

- **ABI, also with PWM:** the counts for one turn, which is the number of pulses times 4. An encoder with 1024 pulses per turn (PPR) has 4096 counts. Data sheets that say CPR sometimes mean pulses and sometimes counts. The ABI encoder of VESC Labs has 1024 counts, and QS motors usually have 4096.
- **BiSS-C:** the number of bits of the encoder, for example 22.
- Other types do not use it.

If the ABI value is wrong, the line in step 4 goes from 0 to 360 degrees more or less than once per turn, for example four times when the pulses were used instead of the counts. The detection then also gives a wrong ratio.

## In the terminal

- `foc_encoder_detect 10` runs the detection with 10 A and shows each step. It does not store the result.
- `encoder` shows the errors and the state of the encoder.

## Position control

The position controller uses the angle of the encoder. Its settings are in **Motor Settings > PID Controllers > General**. **Position Angle Division** divides the angle, for example to use several motor turns as one turn after a gearbox.

Check **PID Pos** in Realtime Data before the first test, and start with a low current limit. With the wrong direction or offset the motor runs away.
