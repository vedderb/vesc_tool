// 1.0 up to start, 0.0 from end, and in a line between them. In the same way with get_temp_mot(), get_temp_fet() or
// get_rpm().
float fade_out(float x, float start, float end) {
    float part = (end - x) / (end - start);
    if (part > 1.0) return 1.0;
    if (part < 0.0) return 0.0;
    return part;
}

void main(void) {
    while (1) {
        float throttle = get_adc_decoded(0); // 0.0 to 1.0
        // Between 11.11 and 12.5 m/s, which are 40 and 45 km/h, so over the last 5 km/h before 45 km/h
        set_current_rel(throttle * fade_out(get_speed(), 11.11, 12.5));
        sleep(0.01);
    }
}
