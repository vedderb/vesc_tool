bool pressed_last = false;
bool long_done = false;
uint32_t press_time = 0;
uint32_t release_time = 0;
int clicks = 0;

void on_click(void) { printf("Click\n"); }
void on_double_click(void) { printf("Double click\n"); }
void on_long_press(void) { printf("Long press\n"); }

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // Pull up, so pressed reads 0
    while (1) {
        bool pressed = gpio_read(PIN_RX) == 0;
        if (pressed && !pressed_last) {
            press_time = systime();
            long_done = false;
        }
        // Held for a second: once, and it is no click then
        if (pressed && !long_done && secs_since(press_time) > 1.0) {
            long_done = true;
            clicks = 0;
            on_long_press();
        }
        if (!pressed && pressed_last && !long_done) {
            clicks++;
            release_time = systime();
        }
        // The clicks count when no further one came for 0.3 seconds
        if (clicks > 0 && !pressed && secs_since(release_time) > 0.3) {
            if (clicks == 1) on_click(); else on_double_click();
            clicks = 0;
        }
        pressed_last = pressed;
        sleep(0.02); // Also debounces the button
    }
}
