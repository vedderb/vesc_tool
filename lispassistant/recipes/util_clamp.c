// clamp(5.0, 0.0, 3.0) gives 3.0
float clamp(float x, float lo, float hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}
