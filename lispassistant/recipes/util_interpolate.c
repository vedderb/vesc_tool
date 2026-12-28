// xs and ys have the n points of a table, sorted by x. Outside of it the first or the last y is given.
// With float xs[] = {0.0, 1.0, 2.0}; float ys[] = {0.0, 10.0, 30.0}; interpolate(1.5, xs, ys, 3) gives 20.0
float interpolate(float x, float *xs, float *ys, int n) {
    if (x <= xs[0]) return ys[0];
    for (int i = 1; i < n; i++) {
        if (x <= xs[i]) {
            return ys[i - 1] + (x - xs[i - 1]) * (ys[i] - ys[i - 1]) / (xs[i] - xs[i - 1]);
        }
    }
    return ys[n - 1];
}
