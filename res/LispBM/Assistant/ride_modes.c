float scales[] = {0.4, 0.7, 1.0}; // Part of the maximum motor current in mode 0, 1 and 2
int modes = 3;
bool pressed_last = false;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // Pull up, so pressed reads 0
    lbm_value mode = eeprom_read_i(0); // The number of the mode. NULL when nothing was stored yet
    if (mode == NULL) mode = 0;
    conf_set(L_CURRENT_MAX_SCALE, scales[mode]); // The stored mode counts from the start

    while (1) {
        bool pressed = gpio_read(PIN_RX) == 0;
        if (pressed && !pressed_last) {
            mode = (mode + 1) % modes;
            eeprom_store_i(0, mode); // Only when it changes, as the memory only takes a limited number of writes
            conf_set(L_CURRENT_MAX_SCALE, scales[mode]);
            printf("Mode %d\n", mode);
        }
        pressed_last = pressed;
        sleep(0.02); // Also debounces the button
    }
}
