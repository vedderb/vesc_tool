// 1.0 above 45 V and down to 0.3 at 40 V
float scale(float v) {
    float x = (v - 40.0) / 5.0;
    if (x > 1.0) return 1.0;
    if (x < 0.0) return 0.3;
    return 0.3 + 0.7 * x;
}

void main(void) {
    while (1) {
        conf_set(L_CURRENT_MAX_SCALE, scale(get_vin()));
        sleep(0.1);
    }
}
