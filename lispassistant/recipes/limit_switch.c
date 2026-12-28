void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The switch connects the pin to ground
    while (1) {
        float throttle = get_adc_decoded(0); // 0.0 to 1.0
        if (gpio_read(PIN_RX) == 0) { // Closed
            if (throttle > 0.4) throttle = 0.4; // At most 40 %
            if (get_speed() > 3.0) throttle = 0.0; // No current above 3 m/s
        }
        set_current_rel(throttle); // Always, so while the switch is open all of the throttle drives
        sleep(0.01);
    }
}
