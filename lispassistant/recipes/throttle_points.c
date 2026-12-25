// Input and output of each point, from 0.0 to 1.0
float xs[] = {0.0, 0.4, 0.7, 1.0};
float ys[] = {0.0, 0.1, 0.4, 1.0};
int points = 4;

float interpolate(float x) {
    if (x <= xs[0]) return ys[0];
    for (int i = 1; i < points; i++) {
        if (x <= xs[i]) {
            return ys[i - 1] + (x - xs[i - 1]) * (ys[i] - ys[i - 1]) / (xs[i] - xs[i - 1]);
        }
    }
    return ys[points - 1];
}

void main(void) {
    while (1) {
        app_disable_output(100); // Take over from the app for the next 100 ms
        set_current_rel(interpolate(get_adc_decoded(0)));
        sleep(0.01);
    }
}
