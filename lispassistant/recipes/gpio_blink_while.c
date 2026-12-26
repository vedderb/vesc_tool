void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_OUT);
    while (1) {
        if (get_temp_mot() > 80.0) {
            gpio_write(PIN_RX, 1);
            sleep(0.25); // On for half of the period, which is 0.5 s for 2 Hz
            gpio_write(PIN_RX, 0);
            sleep(0.25); // Off for the other half. There is no sleep after the if, as that would make it longer.
        } else {
            sleep(0.02); // Look again soon
        }
    }
}
