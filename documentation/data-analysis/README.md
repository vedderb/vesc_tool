---
title: Data Analysis overview
keywords: data analysis, plot, graph, live data, telemetry, log, which page, streaming, no data, zoom, poll rate
sources: vesc_tool mainwindow.cpp mPollRtTimer mPollImuTimer mPollBmsTimer, pollmanager.cpp, preferences.cpp pollDefaults, res/config info.xml data_analysis_description
---

# Data Analysis

The pages under **Data Analysis** in the sidebar show what the controller measures, live or recorded.

| Page | Use it to |
|---|---|
| [Realtime Data](realtime-data.md) | See currents, speed, temperatures and faults while the motor runs, and record them |
| [Sampled Data](sampled-data.md) | See the phase currents and voltages at the full rate of the control loop, for example just before a fault |
| [Experiment Plot](experiment-plot.md) | See what a LispBM script or the firmware plots |
| [IMU Data](imu-data.md) | Check the mounting and calibration of the IMU |
| [BMS Data](bms-data.md) | See cells, balancing and temperatures of the battery |
| [Log Analysis](log-analysis.md) | Look at a recorded ride with map, plots and statistics |
| [Motor Analysis](motor-analysis.md) | Calculate efficiency, losses and speed of a motor, and compare two motors. Nothing runs. |

## Turning on live data

Realtime Data, IMU Data and BMS Data are empty until the data streams. Turn it on with the buttons at **LIVE** in the toolbar on the right:

| Button | Fills | Default rate |
|---|---|---|
| RT | Realtime Data | 50 Hz |
| IMU | IMU Data | 50 Hz |
| BMS | BMS Data | 10 Hz |

The rates are set in **Edit > Preferences > Data Polling**, from 0.1 to 200 Hz.

The real rate can be lower. VESC Tool sends at most 100 requests per second for all live data together, and RT uses three of them for each update. RT therefore never gives more than 33 updates per second, and about 25 with the default rate. A slow connection, such as Bluetooth or a device that is reached over CAN, also lowers it. Realtime Data shows the real rate at the top right.

The data comes from the device that is selected under **CAN DEVICES** in the sidebar, or from the connected one when none is selected.

## Plot buttons

| Button | What it does |
|---|---|
| Auto | Fits the plot to the data each time new data arrives |
| Horizontal arrows | The mouse wheel zooms the horizontal axis |
| Vertical arrows | The mouse wheel zooms the vertical axis |
| Diagonal arrow | Fits the plot to the data once |

Not every page has all of them. Drag the plot to move it. While data streams, turn off **Auto** first, or the plot jumps back at the next reading.
