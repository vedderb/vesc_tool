unsigned int last = 0;

// True once each time when that many seconds have passed
bool every(float seconds) {
    if (secs_since(last) > seconds) {
        last = systime();
        return true;
    }
    return false;
}

bool was_pressed = false;
int presses = 0;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    while (1) {
        bool pressed = gpio_read(PIN_RX) == 0;
        if (pressed && !was_pressed) presses++;
        was_pressed = pressed;
        if (every(1.0)) printf("%d\n", presses);
        sleep(0.02); // Short, so that no press is missed. Only what is after every has the interval.
    }
}
