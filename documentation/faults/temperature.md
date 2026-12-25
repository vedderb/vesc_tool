---
title: Temperature faults, and less power when hot
keywords: over temperature, overheating, overheat, hot, gets hot, motor hot, power drops, loses power, weak when hot, throttling, thermal, mosfet temperature, motor temperature, temperature sensor, ntc, wrong temperature, no sensor, without sensor, motor without temperature sensor, estimate, estimated temperature, disabled, protect the motor, cooling, normal
sources: bldc motor/mc_interface.c l_temp_fet_start l_temp_motor_end l_temp_accel_dec FAULT_CODE_OVER_TEMP_FET m_temp_motor temp_est_min, bldc motor/foc_temp.c foc_temp_update, bldc conf_general.c foc_temp_comp_base_temp TEMP_SENSOR_ESTIMATE, res/config parameters_mcconf.xml l_temp_fet_end l_temp_motor_start l_temp_accel_dec m_motor_temp_sens_type
---

# Temperature

## Less power when hot is normal

The controller lowers the current when the motor or the MOSFETs get hot, so that they do not get hotter. The motor gets weaker, without a fault.

With the default settings, 85 °C as start, 100 °C as end and 0.15 for **Acceleration Temperature Decrease**:

![The current for acceleration and braking when it gets hot](img/temperature.svg)

| Temperature | What happens |
|---|---|
| Below 76 °C | Full current |
| 76 to 89 °C | Less and less current for acceleration |
| 85 to 100 °C | Also less and less current for braking |
| 89 °C | No acceleration |
| 100 °C | No current, and a fault |

The acceleration ends first so that there still is braking left. The table is the same for the MOSFETs and for the motor, and the hotter of the two in relation to its limits decides. With [Estimate](#motor-without-a-temperature-sensor) the motor temperature never takes away the last 10 % of the current, and there is no fault.

If this happens often, the current is higher than what the cooling can take. Lower **Motor Current Max**, use a lower gearing or improve the cooling. Hills and slow, heavy riding heat the most, as the heat grows with the square of the motor current.

**Do not raise the limits to get more power.** Magnets lose their strength when they get too hot, and that does not come back.

## Over temp FET

The MOSFETs reached **MOSFET Temp Cutoff End**. Let the controller cool down. Check that it has contact with a heat sink or gets air, and that it is not next to something hot.

If the controller is cold, its temperature sensor is faulty.

## Over temp motor

The motor reached **Motor Temp Cutoff End**. If the motor is hot, see above. If it is cold, the temperature is wrong:

1. Look at the motor temperature in [Realtime Data](../data-analysis/realtime-data.md).
2. Set **Motor Temperature Sensor Type** to the sensor of the motor. With the wrong type a cold motor can read over 100 °C.
3. If the motor has no sensor, set it to **Estimate**, see [below](#motor-without-a-temperature-sensor).
4. If the type is right, check the cable for a short or a loose contact.

A wrong sensor type also makes the motor detection fail, as there is too little current.

**Without a working sensor the motor is not protected.** When the reading makes no sense, the temperature shows as -100 °C and the motor keeps running.

## Motor without a temperature sensor

From firmware 8.00 the controller can estimate the temperature of the motor from the resistance of its windings, which rises when they get hot:

1. Let the motor cool down until it is as cold as the controller.
2. Set **Motor Temperature Sensor Type** in **Motor Settings > General > Temperature** to **Estimate**, and write the motor configuration.
3. Run **Setup Motors FOC**, as the estimate starts from the resistance that the detection measures. With a warm motor the temperature reads too low afterwards.
4. Check that the type still is **Estimate**. It goes back to a sensor if you let the wizard load the default configuration. Then set it again.

Good to know:

- The motor gets weaker when it is hot, with the same limits as with a sensor. The current does not go below 10 %, and there is no fault.
- The temperature is measured while driving, and starts at that of the controller when the power is turned on.
- It is a careful value on the low side, so the motor is most likely hotter than it shows. Do not raise the limits because of that.
- The controller learns how the motor heats up and cools down, and remembers it when the power is off. After a new detection it starts over.

With **Disabled** the motor is not protected. In firmware older than 8.00 that is the only choice for a motor without a sensor, so keep **Motor Current Max** at what the motor can take for a long time.
