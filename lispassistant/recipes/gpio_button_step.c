float amps = 0.0;
bool pressed_last = false;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // Pull up, so pressed reads 0
    while (1) {
        bool pressed = gpio_read(PIN_RX) == 0;
        // Only when it was not pressed before, as the loop runs many times while the button is held
        if (pressed && !pressed_last) {
            amps += 3.0;
            if (amps > 15.0) amps = 15.0;
        }
        pressed_last = pressed;
        set_current(amps); // All the time, as the motor is released 1 s after the last command
        sleep(0.02);
    }
}
