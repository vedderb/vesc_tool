#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

int main(void) {
	int a = 17, b = -5;
	printf("div %d %d %d %d\n", a / 5, b / 2, a % 5, b % 3);
	float f = a / 2;
	float g = a / 2.0f;
	printf("float %.3f %.3f %d\n", f, g, (int)(g * 3.7f));
	printf("neg cast %d\n", (int)-2.7f);

	uint8_t x = 250;
	x += 10;
	uint8_t y = 200, z = 100;
	int sum = y + z;
	printf("byte %d %d\n", x, sum);

	uint32_t u = 0;
	u--;
	printf("u32 %u %u\n", u, u >> 28);
	int32_t big = 2000000000;
	printf("i32 %d\n", big / 3);

	bool t = a > b;
	int n = t + (a == 17) + !b;
	printf("bool %d %d\n", n, t ? 10 : 20);

	int c = 0;
	if (c) printf("wrong\n"); else printf("zero is false\n");
	if (a && b) printf("both\n");

	printf("bits %d %d %d %d %d\n", a & 3, a | 64, a ^ 5, a << 3, ~a);
	int i = 5;
	int j = i++ + 10;
	int k = --i * 2;
	printf("inc %d %d %d\n", i, j, k);
	printf("hex %x %d %d\n", 0xFF, 'A', 010);
	printf("100%%\n");
	return 0;
}
