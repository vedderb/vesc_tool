#include <stdio.h>

#define LEN 3

int t = 4;
int list = 5;

int res(int n) {
	int len = n * LEN;
	return len + list;
}

int Max(int a, int b) {
	return a > b ? a : b;
}

int max(int a) {
	return a;
}

int main(void) {
	int nil = 2;
	printf("%d %d %d %d %d\n", t, nil, res(2), Max(3, 9), max(7));
	return 0;
}
