void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_OUT);
    gpio_configure(PIN_TX, PIN_MODE_IN_PU); // Pull up, so it reads 0 while the button connects it to ground
    while (1) {
        if (gpio_read(PIN_TX) == 0) { // Held. It is read every time, so nothing has to be remembered.
            gpio_write(PIN_RX, 1);
        } else {
            gpio_write(PIN_RX, 0); // Released
        }
        sleep(0.02);
    }
}
