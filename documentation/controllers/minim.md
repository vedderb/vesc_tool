---
title: VESC Minim
hardware: Minim
keywords: minim, outputs, output 1, output 2, output 3, light, lights, lamp, headlight, tail light, brake light, blinker, indicator, load, relay, switch on, connect a light, high side, gnd, battery plus, wiring, hw-set-out, wheel speed, speed sensor, reed, pulse, speed-last-time, speed-age, lispbm, script
sources: bldc hwconf/vesc/minim/hw_minim_core.c ext_basic_set_out ext_speed_last_time ext_speed_age sense_thread, bldc hwconf/vesc/minim/hw_minim_core.h OUT_1_ON
---

# VESC Minim

The Minim has three outputs that switch loads such as lights, and an input for a wheel speed sensor. A light is connected between an output and GND.

There are no settings for the outputs and the input. Both are used from a LispBM script, with functions that the other VESC Labs controllers do not have. The manual shows where the pins are.

How to connect an encoder is in [encoder connections](../encoders/connections.md#vesc-minim).

## Outputs

The outputs are numbered 1, 2 and 3. Each switches a load of up to 1.5 A with the full voltage of the battery, so the load has to be made for that voltage.

The outputs switch battery plus, so connect the load between the output and GND. A load between the output and battery plus does not work.

![Lights between the outputs of the Minim and GND](img/minim-outputs.svg)

In a script `(hw-set-out 1 1)` turns on a light on output 1, and `(hw-set-out 1 0)` turns it off. The outputs are off when the controller starts, and stay as they are when the script stops. `set-aux` does nothing on the Minim.

### hw-set-out

| Platforms | Firmware |
|---|---|
| ESC | 6.06+ |

```clj
(hw-set-out output state)
```

Only on VESC Minim. Switches output 1, 2 or 3 for a light or another load. state is a number, 1 for on and 0 for off. It cannot be t or nil, so use (if condition 1 0).

```clj
(hw-set-out 1 1) ; Output 1 on
(hw-set-out 1 0) ; Output 1 off
```

## Wheel speed sensor

The sensor pulls the input low once per pulse, for example a hall switch with one magnet on the wheel. Pulses that come less than 0.05 s after the last one are ignored.

### speed-last-time

| Platforms | Firmware |
|---|---|
| ESC | 7.00+ |

```clj
(speed-last-time)
```

Only on VESC Minim. Returns the time in seconds between the last two pulses of the wheel speed sensor. With one pulse per turn the wheel turns with 60 divided by it in rpm, and the speed in m/s is the circumference of the wheel in m divided by it. It is 0 before the first pulse. It keeps its value when the wheel slows down or stops, so use speed-age instead when that is longer.

### speed-age

| Platforms | Firmware |
|---|---|
| ESC | 7.00+ |

```clj
(speed-age)
```

Only on VESC Minim with a wheel speed sensor. Returns the time in seconds since the last pulse of the sensor. When it is longer than speed-last-time the wheel has slowed down, and with one pulse per turn it turns with at most 60 divided by it in rpm. The wheel stands still when it is long, such as 2 seconds. Without a sensor it says nothing, so use get-speed to see if the vehicle moves.

## Examples for lights on the Minim outputs

To switch on a light on output 1, run `(hw-set-out 1 1)` in a LispBM script, and `(hw-set-out 1 0)` to switch it off.

A light on output 1 that turns off when the vehicle has stood still for 60 seconds, and a brake light on output 2 that is on while the motor brakes with more than 2 A:

```clj
(def moved (systime)) ; When the vehicle moved last

(loopwhile-thd 150 t {
    (if (> (abs (get-speed)) 0.5) (setq moved (systime)))
    (hw-set-out 1 (if (< (secs-since moved) 60.0) 1 0))
    (hw-set-out 2 (if (< (get-current) -2.0) 1 0))
    (sleep 0.05)
})
```

A function that turns an indicator on output 3 on or off. The loop does the blinking:

```clj
(def indicator-on nil)

(defun set-indicator (on) (setq indicator-on on))

(loopwhile-thd 150 t {
    (hw-set-out 3 (if indicator-on 1 0))
    (sleep 0.35)
    (hw-set-out 3 0)
    (sleep 0.35)
})

(set-indicator t)
```

## Example for the wheel speed on the Minim

The rpm of the wheel and the speed in km/h from the wheel speed sensor, with one pulse per turn.

When the next pulse takes longer than the last one, the wheel has slowed down, and the time since the last pulse gives the highest speed that it can still have. So the speed drops slowly when no more pulses come, instead of staying the same or jumping to 0:

```clj
(def wheel-circ 1.6) ; Circumference of the wheel in m

(defun wheel-rpm () {
    (var dt (speed-last-time)) ; Between the last two pulses
    (var age (speed-age))      ; Since the last pulse
    (if (= dt 0.0)
        0.0 ; No pulse yet
        (/ 60.0 (if (> age dt) age dt)))
})

(defun wheel-kmh () (* (wheel-rpm) wheel-circ 0.06)) ; m per minute to km/h

(loopwhile-thd 150 t {
    (print (wheel-kmh))
    (sleep 0.2)
})
```

The speed gets close to 0 but never reaches it. To see if the wheel stands still, compare it with a low speed, such as 1 km/h.
