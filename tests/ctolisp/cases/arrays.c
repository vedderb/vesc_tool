#include <stdio.h>
#include <stdint.h>

#define N 5
#define SCALE 2.5f

float table[] = {1.0f, 2.5f, -3.0f, 4.25f};
int counts[N];

float mean(const float *v, int len) {
	float s = 0;
	for (int i = 0; i < len; i++) s += v[i];
	return s / len;
}

void fill(int out[], int n) {
	for (int i = 0; i < n; i++) {
		out[i] = i * i;
	}
	*out = 42;
}

int fresh(void) {
	int v[3] = {1, 2, 3};
	v[0] += 10;
	return v[0];
}

int main(void) {
	printf("fresh %d %d\n", fresh(), fresh());
	printf("mean %.3f\n", mean(table, sizeof(table) / sizeof(table[0])));
	fill(counts, N);
	for (int i = 0; i < N; i++) printf("c %d\n", counts[i]);
	counts[2] += 100;
	counts[3]++;
	printf("c2 %d c3 %d\n", counts[2], counts[3]);

	uint8_t bytes[4] = {250, 1, 2};
	bytes[0] += 10;
	printf("bytes %d %d %d\n", bytes[0], bytes[2], bytes[3]);

	float scaled[N];
	for (int i = 0; i < N; i++) scaled[i] = i * SCALE;
	printf("scaled %.3f %.3f\n", scaled[1], scaled[4]);
	printf("size %d %d\n", (int)sizeof(scaled), (int)sizeof(int));
	return 0;
}
