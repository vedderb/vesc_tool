// Sends the command all the time, as the motor is released 1 second after the last one
void drive(float current, float secs) {
    unsigned int start = systime();
    while (secs_since(start) < secs) {
        set_current(current); // In A
        sleep(0.01);
    }
}

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    while (1) {
        if (gpio_read(PIN_RX) == 0) {
            // One line for each step. The next one starts when the one before has ended.
            drive(6.0, 3.0); // 6 A for 3 seconds
            drive(0.0, 0.5); // Released for half a second
            drive(-4.0, 1.5); // 4 A backwards for 1.5 seconds
            set_current(0.0);
        }
        sleep(0.02);
    }
}
