void main(void) {
    uint32_t start = systime();
    while (1) {
        // Set again in each round at standstill, so that the time counts from when it starts to move and not from when
        // the script starts
        if (fabsf(get_speed()) < 0.1) start = systime();
        // A quarter of the throttle for the first 3 seconds, and all of it after that
        set_current_rel(get_adc_decoded(0) * (secs_since(start) < 3.0 ? 0.25 : 1.0));
        sleep(0.01);
    }
}
