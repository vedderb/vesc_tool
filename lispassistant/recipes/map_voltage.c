// x in the range in_min to in_max becomes a value in the range out_min to out_max, and not more or less
float map_range(float x, float in_min, float in_max, float out_min, float out_max) {
    float pos = (x - in_min) / (in_max - in_min);
    if (pos < 0.0) pos = 0.0;
    if (pos > 1.0) pos = 1.0;
    return out_min + pos * (out_max - out_min);
}

void main(void) {
    while (1) {
        // ADC1 is get_adc(0). 0.5 V and below is 10 percent, 2.5 V and above is 90 percent, and 1.5 V is 50 percent.
        printf("%f\n", map_range(get_adc(0), 0.5, 2.5, 10.0, 90.0));
        sleep(0.5);
    }
}
