// With the names of LispBM a small array of numbers is a list, which a function takes as a pointer. Bytes are a buffer.
float gains[] = {0.5, 1.5, 2.5};
int hist[4];

float sum(float *v, int n) {
    float s = 0.0;
    for (int i = 0; i < n; i++) s += v[i];
    return s;
}

void main(void) {
    gains[1] += 1.0;
    hist[2] = 7;
    hist[3]++;
    print(gains);
    print(hist);
    printf("%.1f %d\n", sum(gains, 3), (int)(sizeof(gains) / sizeof(gains[0])));
    uint8_t bytes[] = {1, 2, 3};
    print(bytes);
}
