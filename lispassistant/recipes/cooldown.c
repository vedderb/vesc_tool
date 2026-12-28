bool on = false;
unsigned int changed = 0; // When it was turned on or off the last time
bool used = false;

// True while active, but for at most that many seconds, and then not again before the pause is over
bool limited(bool active, float seconds, float pause) {
    float time = secs_since(changed);
    if (on ? (!active || time > seconds) : (active && (!used || time > pause))) {
        on = !on;
        used = true;
        changed = systime();
    }
    return on;
}

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    while (1) {
        bool boost = limited(gpio_read(PIN_RX) == 0, 3.0, 20.0); // For 3 seconds, and then a pause of 20 seconds
        set_current(30.0 * get_adc_decoded(0) + (boost ? 10.0 : 0.0)); // 10 A on top of the throttle
        sleep(0.01);
    }
}
