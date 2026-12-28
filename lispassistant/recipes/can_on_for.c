uint32_t start = systime();
bool on = false;

// VESC Tool calls this function for each frame with a standard ID that arrives, as its name is on_can_sid. For
// frames with an extended ID the name is on_can_eid.
void on_can_sid(int id, uint8_t *data) {
    if (id == 0x55) {
        start = systime(); // A new frame starts the time again
        on = true;
    }
}

void main(void) {
    gpio_configure(PIN_TX, PIN_MODE_OUT);
    while (1) {
        if (secs_since(start) > 5.0) on = false;
        gpio_write(PIN_TX, on ? 1 : 0);
        sleep(0.02);
    }
}
