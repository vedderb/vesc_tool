// 0 while x is closer to 0 than tres, and from there linear to top at top, with the sign of x.
// deadband(0.55, 0.1, 1.0) gives 0.5
float deadband(float x, float tres, float top) {
    if (fabsf(x) < tres) return 0.0;
    return (x < 0.0 ? -1.0 : 1.0) * top * (fabsf(x) - tres) / (top - tres);
}
