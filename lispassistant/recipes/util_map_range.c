// map_range(2.0, 1.0, 3.0, 0.0, 100.0) gives 50.0
float map_range(float x, float in_min, float in_max, float out_min, float out_max) {
    return out_min + (x - in_min) * (out_max - out_min) / (in_max - in_min);
}
