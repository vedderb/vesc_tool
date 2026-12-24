---
title: Speed, throttle, memory and restart faults
keywords: watchdog, restarts by itself, reboots, booting from watchdog reset, crash, script crash, flash corruption, settings lost, settings gone, default settings, overspeed, underspeed, max erpm, throttle range, throttle fault, adc out of range, broken throttle wire, redundant throttle, red led blinks fast, firmware broken
sources: bldc timeout.c timeout_had_IWDG_reset, bldc motor/mcpwm_foc.c FAULT_CODE_BOOTING_FROM_WATCHDOG_RESET, bldc lispBM/lispif.c CRASH_STREAK_LIMIT, bldc main.c flash_helper_verify_flash_memory, bldc conf_general.c FAULT_CODE_FLASH_CORRUPTION_MC_CFG, bldc motor/mc_interface.c FAULT_CODE_ABS_OVERSPEED, bldc applications/app_adc.c FAULT_CODE_THROTTLE_RANGE redundant_throttle_diff
---

# Speed, throttle, memory and restart faults

## Booting from watchdog reset

The controller was restarted by its watchdog, which does that when the firmware stops responding.

**Once after a firmware update or a restart from VESC Tool it is normal**, as they use the watchdog to restart.

If it comes by itself, the firmware crashed or hung:

- From firmware 8.00, type `crash_diag` in the terminal. It shows if the firmware crashed before the restart, and why.
- A LispBM script or a package with native code can be the reason. Remove it and see if the restarts end.
- Update the firmware.

**Scripts after the restart.** Up to firmware 7.00 LispBM scripts are not started after this fault, until the controller is restarted normally. From 8.00 they start again, unless three starts in a row crashed.

## Flash corruption

The firmware in the memory is damaged, for example after an update that was interrupted. The controller checks this when it starts and all the time while it runs.

At the start it does not run anything then, and the red LED blinks fast. VESC Tool cannot connect, so there is no fault to read. The firmware has to be written again over SWD. On VESC Maxim and Pronto the blue LED can flash instead, and the FAQ has an entry about how to recover them.

## Settings lost (flash corruption APP CFG and MC CFG)

The stored app settings (`APP_CFG`) or motor settings (`MC_CFG`) were damaged, and the controller **uses the default settings instead**. The motor is not stopped, and the fault is only in the list of **Terminal > Print Faults**.

Do not run the motor with the default settings. Restore a backup, or run the motor setup and the input setup again.

This can happen when the power is lost while settings are written.

## Overspeed, underspeed and ABS overspeed

| Fault | When it comes | Name in **Additional Faults** |
|---|---|---|
| `OVERSPEED` | Above **Max ERPM** | **Overspeed** |
| `UNDERSPEED` | Faster in reverse than **Max ERPM Reverse** | **Underspeed** |
| `ABS_OVERSPEED` | Above **ERPM ABS Overspeed** in any direction | **Absolute Overspeed** |

They are off by default and are turned on in **Motor Settings > General > Advanced**. Without them the controller only takes away the current near the limit, which does not stop a motor that is driven by something else, such as a vehicle that rolls downhill.

The motor rolls freely after the fault, so this does not brake, unless **Short Phases on Fault** is set for overspeed.

## Throttle range

The throttle of the ADC app gave an impossible value:

- The voltage was below **ADC1 Abs Min Voltage** or above **ADC1 Abs Max Voltage**. A broken wire or a short in the throttle does this.
- With two throttle signals, they differed by more than **Redundant Throttle Max Diff**.

Look at the voltage in **App Settings > ADC > Mapping** while you move the throttle and its cable. If the voltage is right but goes slightly outside at the ends, change the limits a little. Leave enough margin so that a broken wire is still found.
