---
title: IMU Data
keywords: imu, roll, pitch, yaw, accelerometer, gyro, magnetometer, orientation, balance, tilt, 3d, drift, yaw drift, calibration, imu not working
sources: vesc_tool pages/pageimu.cpp, bldc comm/commands.c COMM_GET_IMU_DATA, bldc imu/imu.c
---

# IMU Data

Shows the angles and sensors of the IMU, which measures how the controller is tilted and turned. Use it to check the IMU before running anything that balances or reacts to tilt.

## How to use it

1. Set up the IMU, either with **Setup IMU** on the **Welcome & Wizards** page, which also calibrates it, or with **App Settings > IMU > IMU Type**.
2. Turn on **IMU** at **LIVE** in the toolbar on the right.
3. Tilt the device and watch the plots.

The plots keep the latest 500 readings and always fit themselves to the data.

## The tabs

| Tab | Shows |
|---|---|
| Roll/Pitch/Yaw | The calculated angles in degrees |
| Accel/Gyro/Mag | The sensors: acceleration in G, turning speed in degrees per second, and magnetic field in µT |
| 3D Plot | A model that turns with the device |

Yaw has no fixed reference, so it slowly drifts. That is normal. The model only follows the yaw when **Use Yaw (will drift)** is turned on.

## Checking the IMU

With the device flat and still:

- **Acc Z** is close to 1 G, and **Acc X** and **Acc Y** are close to 0.
- All three gyro values are close to 0.
- **Roll** and **Pitch** are close to 0.

Then tilt the device and look at the 3D model. It should follow in the same direction. If it moves the wrong way, or another axis moves, set **Imu Rotation Roll**, **Imu Rotation Pitch** and **Imu Rotation Yaw** in **App Settings > IMU** to how the controller is mounted.

## Problems

- **Nothing shows**: **IMU** is off in the toolbar.
- **All values are 0**: **IMU Type** is off, or it is set to a sensor that is not there. Not all hardware has an IMU.
- **The angles move while the device is still**: the gyro offsets are wrong. Run **Setup IMU** again and keep the device still during the calibration.
- **The angles are wrong when accelerating**: the acceleration of the vehicle looks like tilt to the sensor. **Accelerometer Confidence Decay** sets how much the acceleration is trusted.
- **Mag stays at 0**: most IMUs have no magnetometer, and those in VESC Labs controllers have none. With an MPU9150 or MPU9250, **Use magnetometer** must be on. The angles do not use it.
