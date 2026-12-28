void main(void) {
    while (1) {
        lbm_value rpy = get_imu_rpy(); // Roll, pitch and yaw in radians, which rad2deg makes degrees of
        float roll = rad2deg(rpy[0]);
        float pitch = rad2deg(rpy[1]);
        if (fabsf(pitch) > 30.0) {
            printf("Pitch %.1f and roll %.1f degrees\n", pitch, roll);
        }
        sleep(0.05);
    }
}
