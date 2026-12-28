bool was_pressed = false;
bool first_press = false;
unsigned int press_time = 0;

// True once at the second press, when it comes within that many seconds after the first one
bool double_click(bool pressed, float seconds) {
    bool now = pressed && !was_pressed;
    bool second_press = now && first_press && secs_since(press_time) < seconds;
    if (now) {
        first_press = !second_press;
        press_time = systime();
    }
    was_pressed = pressed;
    return second_press;
}

bool on = false;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    gpio_configure(PIN_TX, PIN_MODE_OUT);
    while (1) {
        if (double_click(gpio_read(PIN_RX) == 0, 0.5)) on = !on;
        gpio_write(PIN_TX, on ? 1 : 0);
        sleep(0.02); // Also debounces the button
    }
}
