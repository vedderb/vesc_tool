float top = 1800.0; // ERPM. In the same way with a current or a duty cycle.
float dt = 0.01;    // Seconds from one round of the loop to the next
float out = 0.0;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The switch connects the pin to ground
    while (1) {
        if (gpio_read(PIN_RX) == 0) {
            out += dt * top / 1.5; // From 0 to top in 1.5 seconds
        } else {
            out -= dt * top / 4.0; // And from top to 0 in 4 seconds
        }
        if (out > top) out = top;
        if (out > 0.0) {
            set_rpm(out);
        } else {
            out = 0.0;
            set_current(0.0); // Releases the motor
        }
        sleep(dt);
    }
}
