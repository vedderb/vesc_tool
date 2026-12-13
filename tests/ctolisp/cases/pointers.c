#include <stdio.h>
#include <stdint.h>

int sum_bytes(const uint8_t *p, int len) {
	int s = 0;
	while (len--) {
		s += *p++;
	}
	return s;
}

void fill(float *out, int n, float v) {
	for (int i = 0; i < n; i++) {
		*out++ = v * i;
	}
}

int skip_sum(const int16_t *p, int n) {
	int s = 0;
	p += 1;
	for (int i = 0; i < n - 1; i++) {
		s += p[i];
	}
	p--;
	return s + *p + *(p + 2);
}

uint32_t read_be32(const uint8_t *buf) {
	uint32_t r = (uint32_t)*buf++ << 24;
	r |= (uint32_t)*buf++ << 16;
	r |= (uint32_t)*buf++ << 8;
	r |= *buf;
	return r;
}

int main(void) {
	uint8_t bytes[5] = {1, 2, 3, 250, 255};
	printf("%d\n", sum_bytes(bytes, 5));
	float f[4];
	fill(f, 4, 1.5f);
	printf("%.3f %.3f\n", f[1], f[3]);
	int16_t vals[4] = {-10, 20, 30, 40};
	printf("%d\n", skip_sum(vals, 4));
	printf("%u\n", read_be32(bytes));
	return 0;
}
