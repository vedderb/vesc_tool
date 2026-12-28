unsigned int start = 0;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    while (1) {
        if (gpio_read(PIN_RX) == 0) {
            float part = secs_since(start) / 2.0; // From 0 to 1 in 2 seconds
            if (part > 1.0) part = 1.0;
            set_current(10.0 * part); // Up to 10 A. In the same way with set_duty, set_rpm or set_brake.
        } else {
            start = systime(); // As long as it is not pressed, so that the time starts when it is
            set_current(0.0);
        }
        sleep(0.01);
    }
}
