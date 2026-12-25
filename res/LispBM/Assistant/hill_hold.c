float hold_current = 12.0; // A
float delay = 0.0;         // Seconds at standstill before it holds
float max_time = 20.0;     // Seconds, so that the motor does not get hot
bool armed = false;        // Set by driving, so that it holds once after each stop
bool holding = false;
uint32_t start = 0;
uint32_t stop_time = 0;    // The last time it was moving

void main(void) {
    stop_time = systime();
    while (1) {
        float throttle = get_adc_decoded(0);
        float speed = fabsf(get_speed());
        if (speed > 0.5) armed = true;
        if (speed > 0.05) stop_time = systime();

        if (armed && !holding && speed < 0.05 && throttle < 0.03 && secs_since(stop_time) >= delay) {
            holding = true;
            armed = false;
            start = systime();
        }

        if (holding && (throttle > 0.03 || secs_since(start) > max_time)) {
            holding = false;
            app_disable_output(0); // Give the control back to the app
        }

        if (holding) {
            app_disable_output(100); // Keep the app from commanding the motor for the next 100 ms
            set_handbrake(hold_current);
        }
        sleep(0.01);
    }
}
