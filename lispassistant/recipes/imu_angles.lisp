; Angles from the IMU in degrees
; when: \b(imu|pitch|yaw|lean\w*|tilt\w*|gyro\w*|accelerometer|wheelie)\b|\broll (angle|and pitch)\b

(loopwhile t {
    (var rpy (get-imu-rpy)) ; Roll, pitch and yaw in radians, which rad2deg makes degrees of
    (var roll (rad2deg (ix rpy 0)))
    (var pitch (rad2deg (ix rpy 1)))
    (if (> (abs pitch) 30.0)
        (print (str-merge "Pitch " (str-from-n pitch "%.1f") " and roll " (str-from-n roll "%.1f") " degrees"))
    )
    (sleep 0.05)
})
