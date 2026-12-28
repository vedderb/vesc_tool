float center = 1.65; // In V, as the other two
float dead = 0.1;    // Nothing happens so close to the center
float travel = 1.5;  // From the center to the end of the throttle, which is not the dead zone

// From -1.0 to 1.0, with 0.0 in the dead zone
float stick(float volts) {
    float x = volts - center;
    float size = (fabsf(x) - dead) / (travel - dead);
    if (size < 0.0) size = 0.0;
    if (size > 1.0) size = 1.0;
    return x < 0.0 ? -size : size;
}

void main(void) {
    while (1) {
        float x = stick(get_adc(0));
        float speed = get_speed(); // In m/s, and below 0 backwards
        if ((x > 0.0 && speed > 5.0) || (x < 0.0 && speed < -1.0)) x = 0.0; // No current above the top speed
        set_current(15.0 * x); // Up to 15 A in both directions
        sleep(0.01);
    }
}
