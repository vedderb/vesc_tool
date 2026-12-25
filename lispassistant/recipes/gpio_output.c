void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_OUT);
    while (1) {
        gpio_write(PIN_RX, 1); // On
        sleep(0.1);
        gpio_write(PIN_RX, 0); // Off
        sleep(0.9);
    }
}
