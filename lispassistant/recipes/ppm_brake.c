void main(void) {
    while (1) {
        app_disable_output(100); // Take over from the app for the next 100 ms
        // -1.0 to 1.0. The last value stays when the signal is lost, and only its age tells.
        float x = get_ppm_age() < 0.5 ? get_ppm() : 0.0;
        // Only one of them in each round, as the last command counts
        if (x < 0.0) {
            set_brake(-30.0 * x); // Up to 30 A
        } else {
            set_current_rel(x); // Up to the maximum current
        }
        sleep(0.01);
    }
}
