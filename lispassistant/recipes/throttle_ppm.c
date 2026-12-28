float deadband = 0.05;

float sign(float x) { return x < 0.0 ? -1.0 : 1.0; }

// The curve works on the size, and the sign is added back
float shape(float x) {
    float size = (fabsf(x) - deadband) / (1.0 - deadband);
    if (size < 0.0) return 0.0;
    return sign(x) * size * size; // Square, so soft around the center
}

void main(void) {
    while (1) {
        app_disable_output(100); // Take over from the app for the next 100 ms
        // The last value stays when the signal is lost, and only its age tells
        set_current_rel(get_ppm_age() < 0.5 ? shape(get_ppm()) : 0.0);
        sleep(0.01);
    }
}
