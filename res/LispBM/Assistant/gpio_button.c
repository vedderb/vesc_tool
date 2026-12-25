bool active = false;
bool pressed_last = false;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // Pull up, so pressed reads 0
    while (1) {
        bool pressed = gpio_read(PIN_RX) == 0;
        if (pressed && !pressed_last) {
            active = !active;
            printf("%s\n", active ? "On" : "Off");
        }
        pressed_last = pressed;
        sleep(0.02); // Also debounces the button
    }
}
