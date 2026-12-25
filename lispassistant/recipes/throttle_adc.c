float v_min = 0.9;    // Voltage at zero throttle
float v_max = 3.0;    // Voltage at full throttle
float deadband = 0.1; // Part of the range without output, 0.0 for none
float curve = -1.5;   // Below 0 starts softly, 0 is linear and above 0 starts aggressively

float clamp01(float x) {
    if (x < 0.0) return 0.0;
    if (x > 1.0) return 1.0;
    return x;
}

float throttle(void) {
    float x = clamp01((get_adc(0) - v_min) / (v_max - v_min)); // 0 is ADC1, 1 is ADC2
    float y = clamp01((x - deadband) / (1.0 - deadband));
    return throttle_curve(y, curve, 0.0, 0);
}

void main(void) {
    while (1) {
        app_disable_output(100); // Take over from the app for the next 100 ms
        set_current_rel(throttle());
        sleep(0.01);
    }
}
