---
title: Sampled Data
keywords: sampled data, oscilloscope, scope, phase current, phase voltage, back emf, bemf, trigger, fault, over current, absolute maximum current, fft, spectrum, filter, noise, sampling, getting samples timed out, package, current ripple
sources: vesc_tool pages/pagesampleddata.cpp, vesc_pkg sampled_data/sample_lib/code.c pwm_cb start, bldc motor/mc_interface.c (firmware 7.00: mc_interface_sample_print_data)
---

# Sampled Data

Works like an oscilloscope inside the controller. It records the phase currents and voltages at the full rate of the control loop, and sends them to VESC Tool afterwards. Use it to see what happens in a few milliseconds: noise, distorted currents, or what led to a fault.

## How to use it

1. Connect to the controller.
2. Set **Samp** (number of samples, up to 1000) and **Dec**. With **Dec** at 1 every sample is kept, at 2 every second one, and so on.
3. Press one of the buttons below.
4. Wait until the bar reaches 100 %. The plot shows then.

**Firmware 8 needs the Sampled Data package.** VESC Tool offers to install it when you press a button. It replaces the package or script that is on the controller now, so save your script first. Firmware up to 7.00 needs no package.

The time that fits is the number of samples times **Dec** divided by the control rate. That is half of **Zero Vector Frequency** in **Motor Settings > FOC > Advanced**, or all of it when **Control Sample Mode** is **V0 and V7** on a controller with current sensors in the phases. With the default settings of most VESC Labs controllers it is 15 kHz, so 600 samples are 40 ms, and with **Dec** at 10 they are 400 ms. VESC Duet and Duet XS have 11.5 kHz by default.

## The buttons

| Button | Starts | Sends |
|---|---|---|
| Now | At once | **Samp** samples |
| Start | When the motor starts | **Samp** samples |
| T Start | When the motor starts, with samples from before it. Shortcut: P. | 1000 samples |
| T Fault | When there is a fault, with samples from before it | 1000 samples |
| TN Start, TN Fault | As T Start and T Fault | Nothing. The samples stay in the controller until you press **Read last**. |
| Read last | | The latest recording |
| Stop | Stops waiting. A recording that was not read is lost. | |

The letters T and TN are part of the icon. These buttons record all the time and stop after the trigger. **Samp** is then the number of samples **before** the trigger, and the rest of the 1000 come after it. With 600, the fault is at sample 600. Use at most 999, as with 1000 all samples come after the trigger.

![600 samples before the trigger and 400 after it](img/sampled-trigger.svg)

**To catch a fault while riding:** press **TN Fault**, disconnect, and ride. After the fault, connect again without turning off the power and press **Read last**. The samples are lost when the power goes off.

## The plots

**Current** tab:

- **Phase 1 to 3 Current**. With FOC they should be three smooth sine waves of the same height.
- **Total current filtered by MC**: the motor current that the controller works with.
- **FOC motor phase**: the angle the controller uses, on the right axis. At constant speed it is an even saw tooth.
- **Current position**: the step in BLDC mode. It is always 0 with the package for firmware 8.

**BEMF** tab:

- **Phase 1 to 3 voltage**, measured from their average, which is **Virtual ground**. While the motor coasts, this is the voltage that the motor makes.
- **Hall position**: the state of the hall sensors. It is always 0 with the package for firmware 8.
- **Truncate** hides the phases that conduct. It is for BLDC mode.

Press a name above the plot to hide that line.

What to look for:

- One phase that is much smaller than the others, or always 0: a loose phase wire or a broken current sensor.
- Currents that are not centered around 0: the current offsets are wrong.
- Spikes that are not in the other phases: noise in the measurement.
- An angle that jumps before a fault: the encoder, the hall sensors or the observer lost the position.

**Raw** shows the numbers from the ADC instead of ampere. Up to firmware 7.00 the voltages are raw too.

## Frequencies (FFT Plot)

Choose **FFT Plot** on the **Current** tab to see which frequencies are in the currents.

**Fs** is the sample rate for the frequency axis. VESC Tool sets it from the samples when they arrive or are loaded from a file, so there is no need to change it. Up to VESC Tool 7.00 it has to be set by hand to the rate of the control loop, which is half of **Zero Vector Frequency**: 15000 with the default of most VESC Labs controllers.

Half of **Fs** is the highest frequency that can be seen. A large **Dec** makes it lower, and faster signals then show up at a wrong, lower frequency.

## Filters

**FIR Filter** and **Mean Filter** smooth the three phase currents in the plot. They only change what you see, not what the controller does.

- **Taps** sets the length: 6 means 2^6 = 64 samples.
- **F_St** is the frequency where the FIR filter stops, as a part of the sample rate. 0.05 at 15 kHz is 750 Hz.
- **Delay Comp** moves the filtered line back, so that it is not late.
- **Filter Plot** shows the filter itself and what it does to each frequency.

## Saving

The buttons at the top right load and save a CSV file with semicolons between the columns: `T;I1;I2;I3;V1;V2;V3;I_tot;V_zero;Phase;Status`. The time is in seconds.

## Problems

- **Getting samples timed out** after **Read last**: VESC Tool waits for 1000 samples then. **Read last** is for the T and TN buttons. After **Now** or **Start** it works only if **Samp** was 1000.
- **Nothing happens after Start or T Fault**: it waits for the motor to start, or for a fault. Press **Stop** to end it.
- **Sampling does not start with firmware 8**: the recording takes up to 16 kB of lisp memory. If there is no room, the package says so on the LispBM Scripting page.
- **Another package stops working while sampling**: only one package at a time can use the control loop. Do not sample while a package such as MTPA and Saturation runs.
