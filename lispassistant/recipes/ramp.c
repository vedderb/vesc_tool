// In a line between two values in secs seconds, and then it stays at the second one
float ramp(float time, float from, float to, float secs) {
    return time < secs ? from + (to - from) * time / secs : to;
}

void main(void) {
    uint32_t start = systime(); // Once, before the loop
    while (1) { // Goes on at the end, as the motor is released when no command comes for a while
        // From 2 A to 10 A in 3 seconds. In the same way with set_rpm in ERPM, set_duty, set_brake or set_servo.
        set_current(ramp(secs_since(start), 2.0, 10.0, 3.0));
        sleep(0.01);
    }
}
