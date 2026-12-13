#include <stdio.h>
#include <stdint.h>

int16_t sat_add(int16_t a, int16_t b) {
	return a + b;
}

int main(void) {
	uint16_t u = 65530;
	u += 10;
	uint16_t v = 0x1234;
	v = v << 8;
	int16_t s = 32767;
	s++;
	int8_t c = 100;
	c = c * 2;
	signed char sc = -128;
	sc--;
	short sh = (short)40000;
	unsigned short us = -1;
	printf("%d %d %d %d %d %d %d\n", u, v, s, c, sc, sh, us);
	printf("%d %d\n", sat_add(30000, 10000), (uint16_t)(1.5f * 30000));

	uint16_t arr[3] = {70000, 2, 3};
	int16_t sarr[2] = {-2, 40000};
	arr[1] -= 3;
	printf("%d %d %d %d\n", arr[0], arr[1], sarr[0], sarr[1]);
	int mix = u * 2 + c;
	printf("%d\n", mix);
	return 0;
}
