int g(void);
int g(void) { return 1; }
int g(void);
#include <stdio.h>
int main(void) { printf("%d\n", g()); return 0; }
