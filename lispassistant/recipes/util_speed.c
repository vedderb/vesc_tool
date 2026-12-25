// ERPM is the RPM of the motor times its pole pairs. The speed in m/s is
// ERPM / pole pairs / gear ratio / 60 * wheel diameter * pi.
float erpm_to_ms(float erpm) {
    float pole_pairs = conf_get(SI_MOTOR_POLES) / 2.0;
    return erpm * conf_get(SI_WHEEL_DIAMETER) * 3.14159 / (pole_pairs * conf_get(SI_GEAR_RATIO) * 60.0);
}

float ms_to_erpm(float speed) {
    float pole_pairs = conf_get(SI_MOTOR_POLES) / 2.0;
    return speed * pole_pairs * conf_get(SI_GEAR_RATIO) * 60.0 / (conf_get(SI_WHEEL_DIAMETER) * 3.14159);
}
