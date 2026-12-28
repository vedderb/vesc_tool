bool hot = false;

// On from when start is true until stop is true. While neither is true it stays as it was, which is what goes in first.
bool latch(bool was, bool start, bool stop) {
    return (was || start) && !stop;
}

void main(void) {
    gpio_configure(PIN_TX, PIN_MODE_OUT);
    while (1) {
        hot = latch(hot, get_temp_fet() > 70.0, get_temp_fet() < 55.0);
        gpio_write(PIN_TX, hot ? 1 : 0); // A fan. Between 55 and 70 degrees it stays on or off.
        sleep(0.1);
    }
}
