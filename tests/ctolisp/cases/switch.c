#include <stdio.h>


int classify(int c) {
	switch (c) {
	case 0:
		return 100;
	case 1:
	case 2:
		return 200;
	default:
		return -1;
	case 7: {
		int x = c * 3;
		return x;
	}
	}
}

int main(void) {
	int state = 0;
	for (int i = 0; i < 6; i++) {
		switch (state) {
		case 0:
			printf("idle\n");
			state = 1;
			break;
		case 1:
			printf("run\n");
			if (i > 2) state = 2;
			break;
		default:
			printf("stop\n");
			state = 0;
			break;
		}
	}
	switch (state * 2 + 1) {
	case 1: printf("one\n"); break;
	case 5: printf("five\n"); break;
	}
	printf("%d %d %d %d\n", classify(0), classify(2), classify(7), classify(9));
	return 0;
}
