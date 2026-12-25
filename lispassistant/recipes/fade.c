// From low to high in the first half of the period and back to low in the second half, over and over
float up_down(float time, float low, float high, float period) {
    float pos = fmodf(time, period) / period; // 0.0 to 1.0 in each period
    return low + (high - low) * (pos < 0.5 ? 2.0 * pos : 2.0 * (1.0 - pos));
}

void main(void) {
    pwm_start(500, 0.0); // 500 Hz on the servo pin, which needs no gpio_configure
    uint32_t start = systime(); // Once, before the loop
    while (1) {
        float duty = up_down(secs_since(start), 0.0, 1.0, 4.0); // 0 % to 100 % in 2 seconds and back in 2 seconds
        pwm_set_duty(duty);
        sleep(0.01);
    }
}
