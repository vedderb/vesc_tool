#include <stdio.h>

#define HW_V2
#define LEVEL 3

#ifdef HW_V2
#define GAIN 2
#else
#define GAIN 1
#endif

#define NO_STM32
#ifndef NO_STM32
int hardware(void) { return CRC->DR; }
#endif

#if LEVEL > 2 && defined(HW_V2)
int level(void) { return 30; }
#elif LEVEL > 1
int level(void) { return 20; }
#else
int level(void) { return 10; }
#endif

#if 0
this is not C at all
#endif

int main(void) {
	int x = GAIN * 10;
#if defined HW_V3 || !defined(HW_V2)
	x = -1;
#endif
#ifdef UNDEFINED_THING
#ifdef NESTED
	x = -2;
#endif
#else
	x += 1;
#endif
	printf("%d %d\n", x, level());
	return 0;
}
