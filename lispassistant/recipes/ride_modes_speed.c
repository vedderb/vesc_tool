// Part of the maximum motor current and top speed in km/h of mode 0, 1 and 2
float scales[] = {0.4, 0.7, 1.0};
float speeds[] = {25.0, 45.0, 100.0};
int modes = 3;
int mode = 0;
bool pressed_last = false;

void set_mode(int num) {
    mode = num;
    conf_set(L_CURRENT_MAX_SCALE, scales[mode]);
    conf_set(MAX_SPEED, speeds[mode] / 3.6); // This limit is in m/s
}

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // Pull up, so pressed reads 0
    set_mode(0); // The limits of the first mode count from the start

    while (1) {
        bool pressed = gpio_read(PIN_RX) == 0;
        if (pressed && !pressed_last) set_mode((mode + 1) % modes);
        pressed_last = pressed;
        sleep(0.02); // Also debounces the button
    }
}
