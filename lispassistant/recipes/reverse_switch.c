bool backwards = false;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The switch connects the pin to ground
    while (1) {
        // The switch only counts while the motor is almost still. Else the direction stays as it was.
        if (fabsf(get_rpm()) < 300.0) backwards = gpio_read(PIN_RX) == 0;
        float throttle = get_adc_decoded(0);
        set_current(backwards ? -10.0 * throttle : 30.0 * throttle); // Less current backwards
        sleep(0.01);
    }
}
