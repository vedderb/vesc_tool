#include <stdio.h>
#include <string.h>

char *names[] = {"motor", "battery", "fet"};
char *title = "Speed";

// The unit of a value
char *unit(int n) {
	if (n == 0) {
		return "V";
	}
	return "A";
}

int width(char *txt) {
	return 16 * strlen(txt);
}

void show(char *label, char *txt) {
	printf("%s: %s\n", label, txt);
}

int main(void) {
	char buf[16];
	sprintf(buf, "%.1f V", 47.25f);
	printf("%s %d\n", buf, (int)strlen(buf));

	char one[8];
	snprintf(one, 8, "%d", 42);
	show(title, one);

	for (int i = 0; i < 3; i++) {
		printf("%s %d\n", names[i], width(names[i]));
	}

	char two[24];
	sprintf(two, "%d of %d", 3, 7);
	show("page", two);
	sprintf(two, "%02d:%02d", 2, 5); // Twice into the same text
	show("time", two);

	char *u = unit(0);
	printf("%s %s %d\n", u, unit(1), strcmp(u, "V") == 0);
	u = "km/h";
	printf("%s %d\n", u, 0xff);
	return 0;
}
