bool active_last = true; // Not on when the script starts
bool on = false;
uint32_t start = systime();

// True for that many seconds each time active becomes true, no matter how long it is true
bool on_for(bool active, float seconds) {
    if (active && !active_last) {
        start = systime();
        on = true;
    }
    active_last = active;
    if (secs_since(start) > seconds) on = false;
    return on;
}

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    gpio_configure(PIN_TX, PIN_MODE_OUT);
    while (1) {
        gpio_write(PIN_TX, on_for(gpio_read(PIN_RX) == 0, 5.0) ? 1 : 0);
        sleep(0.02);
    }
}
