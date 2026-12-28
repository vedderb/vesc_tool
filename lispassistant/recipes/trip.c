bool tripped = false;

void main(void) {
    gpio_configure(PIN_RX, PIN_MODE_IN_PU); // The button connects the pin to ground
    while (1) {
        bool held = gpio_read(PIN_RX) == 0;
        if (!held) tripped = false; // Released, so the next press drives again
        if (get_current() > 60.0 || get_temp_fet() > 80.0) tripped = true;
        // Tripped, it stays off while the button is held, also when the values are fine again
        set_current(held && !tripped ? 15.0 : 0.0);
        sleep(0.01);
    }
}
