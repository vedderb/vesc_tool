bool ready = false;

void main(void) {
    while (1) {
        float volts = get_adc(0);
        if (volts < 0.8) ready = true; // It was released once, and works from now on. With false it has to be released again.
        float x = (volts - 0.8) / (2.5 - 0.8); // From 0.0 at 0.8 V to 1.0 at 2.5 V
        if (x < 0.0) x = 0.0;
        if (x > 1.0) x = 1.0;
        set_current(ready ? 20.0 * x : 0.0); // Up to 20 A
        sleep(0.01);
    }
}
