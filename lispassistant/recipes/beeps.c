// On for that many seconds and off for as long, a number of times
void beep(int times, float seconds) {
    for (int i = 0; i < times; i++) {
        gpio_write(PIN_TX, 1);
        sleep(seconds);
        gpio_write(PIN_TX, 0);
        sleep(seconds);
    }
}

void main(void) {
    gpio_configure(PIN_TX, PIN_MODE_OUT);
    while (1) {
        float temp = get_temp_fet();
        if (temp > 80.0) { // Five fast beeps every 2 seconds: they take 0.5 seconds
            beep(5, 0.05);
            sleep(1.5);
        } else if (temp > 70.0) { // One beep every 2 seconds, which takes 0.4 seconds
            beep(1, 0.2);
            sleep(1.6);
        } else { // No beep
            sleep(0.1);
        }
    }
}
