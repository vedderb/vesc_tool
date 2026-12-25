---
title: Log Analysis
keywords: log analysis, open log, csv, map, gps, gnss, trip, statistics, wh per km, efficiency, consumption, average speed, distance, sd card log, vesc express log, logui, replay, export, own log format, local logs
sources: vesc_tool pages/pageloganalysis.cpp, pages/pageloganalysis.h updateInds, vescinterface.cpp parseRtLogFile, bldc lispBM README log-start log-config-field log-send-f32, vesc_pkg logui
---

# Log Analysis

Shows a recorded log with plots, statistics and, when the log has positions, a map.

## Opening a log

Choose where it is on the **Source** tab:

| Tab | Logs |
|---|---|
| Connected Device | On the SD card of a VESC Express. **Save as...** copies the selected files to the computer. |
| Filesystem | CSV files on the computer. **Browse...** chooses a file, and its folder is listed after that. |
| Realtime | **Open current** opens the latest log from [Realtime Data](realtime-data.md) |
| Local Logs | Logs that a LispBM script sent to VESC Tool |

Double-click a file to open it. Reading a log from the device takes a while, and copying it first is best if you want to open it more than once.

## Plotting

1. Go to the **Data** tab. It opens by itself when nothing is plotted yet.
2. Click a series in the lower list to plot it. Click it again to remove it.
3. In the upper list, set **Scale** to make a small value visible next to a large one, or choose **Right** to give it the axis on the right.

Click in the plot, or on a point on the map, to see all values at that moment. The play button runs through the log at the speed it was recorded.

To look at a part of the log, drag the ends of the slider under the plot, or turn the mouse wheel over the plot. Hold **Shift** to zoom and move the vertical axis instead.

The series that you plot stay chosen when you open another log with the same names.

## Statistics

The **Stats** tab is for the part between the ends of the slider, so you can get the consumption of a single hill.

| Name | How it is calculated |
|---|---|
| Distance | From the motor, where backwards counts as negative |
| Distance ABS | From the motor, where backwards also counts up |
| Distance GNSS | From the positions |
| Wh, Wh Charged | Energy from and back to the battery |
| Avg Speed | Distance ABS divided by the total time, stops included |
| Efficiency | (Wh - Wh Charged) divided by Distance ABS, in Wh/km |
| Efficiency GNSS | The same with Distance GNSS |

If **Distance ABS** and **Distance GNSS** differ by a fixed factor, the wheel diameter, the gear ratio or the number of motor poles is wrong in **Motor Settings > Additional Info > Setup**.

## Map

The map only shows when the log has positions.

- **Filter Outliers** removes positions with a worse accuracy than 20 m, or more than 50 km from the best position. Make the distance larger for long trips, or a part of the trip is missing. The log has to be opened again for **Distance GNSS** to follow.
- **AutoZoom** zooms the map to the part that you choose with the slider.
- **Poll GNSS** shows the position of the connected device now. The device needs a GNSS receiver. **Follow** keeps it in the middle.

## Recording logs

- **With a computer**: press **Log** on [Realtime Data](realtime-data.md).
- **Without a computer**: use a VESC Express with an SD card, and install the **LogUI** package on the motor controller. It records the controller, other devices on the CAN-bus, a BMS and the position. If the position is chosen, the log does not start until the receiver has found it.
- **From your own script**: use `log-config-field`, `log-start` and `log-send-f32`. With the ID -1 the log goes to this page while it is recorded. When the script ends it with `log-stop`, it is saved in the folder in **Edit > Preferences > Paths > Local Logs**. VESC Tool creates the folder if needed. A log with fewer than 5 samples is not saved.

## Export

On the **Export** tab you can save the map and the plot as PDF or PNG, and **All Data** as CSV. The CSV has the whole log, not only the chosen part.

## Making your own log files

Any program can write logs that open here. The file is text with semicolons between the columns. The first row describes them:

```
key:name:unit:precision:relative:timestamp
```

`precision` is the number of decimals. `relative` is 1 to show the change since the start of the chosen part instead of the value, and `timestamp` is 1 to show seconds as a time. For example:

```
t_day:Time:s:3:0:1;kmh_vesc:Speed:km/h:2:0:0;v_in:Input Voltage:V:2:0:0
36000.0;0.0;50.4
36000.1;1.2;50.3
36000.2;;50.3
```

An empty value repeats the previous one. A row with another number of columns is skipped.

Some keys have a meaning:

| Key | Used for |
|---|---|
| `t_day` | Time in seconds since midnight. Without it the samples are numbered instead. |
| `gnss_lat`, `gnss_lon`, `gnss_alt` | The map. Degrees and m. |
| `gnss_h_acc`, `t_day_pos` | Accuracy in m and time of the position, for filtering. A position with the accuracy 0, or with the same time as the one before, is left out. |
| `trip_vesc`, `trip_vesc_abs`, `trip_gnss` | Distances in the statistics, in m. `trip_gnss` is calculated when it is missing. |
| `cnt_wh`, `cnt_wh_chg`, `cnt_ah`, `cnt_ah_chg` | Energy in the statistics |
| `roll`, `pitch`, `yaw` | The **IMU** tab, in radians |
| `fault` | Shown as the name of the fault |

## Problems

- **Connected Device is empty**: motor controllers have no log files. Connect to the VESC Express, or select it under **CAN DEVICES**. Only folders and CSV files are listed.
- **The map does not show**: the log has no positions, or all were removed by **Filter Outliers**.
- **Wh and distances are 0 in the statistics**: the log has no column with the keys above.
