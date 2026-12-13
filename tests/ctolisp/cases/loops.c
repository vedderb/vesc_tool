#include <stdio.h>

int find(int n) {
	for (int i = 0; i < 100; i++) {
		if (i * i >= n) {
			return i;
		}
	}
	return -1;
}

int primes(int max) {
	int count = 0;
	for (int n = 2; n < max; n++) {
		int prime = 1;
		for (int d = 2; d * d <= n; d++) {
			if (n % d == 0) {
				prime = 0;
				break;
			}
		}
		if (!prime) continue;
		count++;
	}
	return count;
}

int main(void) {
	int s = 0;
	for (int i = 0; i < 10; i += 2) s += i;
	printf("sum %d\n", s);

	int i = 10;
	while (i > 0) {
		i -= 3;
		if (i == 4) continue;
		if (i < 2) break;
		printf("while %d\n", i);
	}
	printf("after %d\n", i);

	int n = 0;
	do {
		n++;
	} while (n < 5);
	printf("do %d\n", n);

	int j;
	for (j = 0; j < 5; j++) {
		if (j == 1) continue;
		if (j == 3) break;
		printf("for %d\n", j);
	}
	printf("j %d\n", j);

	for (int a = 5; a > 0; a--) {
		if (a % 2) continue;
		printf("odd skip %d\n", a);
	}

	printf("find %d %d\n", find(50), find(100000));
	printf("primes %d\n", primes(100));
	return 0;
}
