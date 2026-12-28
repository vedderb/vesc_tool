bool on = false;
uint32_t last = systime();

// True while active is true, and for that many seconds after it
bool stays_on(bool active, float seconds) {
    if (active) {
        last = systime();
        on = true;
    }
    if (secs_since(last) > seconds) on = false;
    return on;
}

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    gpio_configure(PIN_TX, PIN_MODE_OUT);
    while (1) {
        gpio_write(PIN_TX, stays_on(gpio_read(PIN_RX) == 0, 5.0) ? 1 : 0);
        sleep(0.02);
    }
}
