// From 0.0 to 1.0 between two voltages
float position(float volts, float from, float to) {
    float x = (volts - from) / (to - from);
    return x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
}

void main(void) {
    while (1) {
        float throttle = position(get_adc(0), 0.8, 2.5); // ADC1
        float brake = position(get_adc(1), 0.8, 2.5);    // ADC2
        // As soon as the brake is used it gets the command, no matter where the throttle is
        if (brake > 0.0) {
            set_brake(30.0 * brake);
        } else {
            set_current(50.0 * throttle);
        }
        sleep(0.01);
    }
}
