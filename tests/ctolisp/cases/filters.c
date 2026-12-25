#include <stdio.h>
#include <math.h>
#include <stdbool.h>

#define HIST 8

float kp = 0.8f, ki = 0.2f;
float integral = 0;
float hist[HIST];
int hist_pos = 0;

static float clamp(float v, float lo, float hi) {
	return v < lo ? lo : v > hi ? hi : v;
}

float map_range(float x, float in_min, float in_max, float out_min, float out_max) {
	return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

float pid(float target, float actual, float dt) {
	float err = target - actual;
	integral = clamp(integral + err * ki * dt, -1.0f, 1.0f);
	return clamp(err * kp + integral, -1, 1);
}

float moving_avg(float sample) {
	hist[hist_pos] = sample;
	hist_pos = (hist_pos + 1) % HIST;
	float sum = 0.0f;
	for (int i = 0; i < HIST; i++) {
		sum += hist[i];
	}
	return sum / HIST;
}

bool is_close(float a, float b) {
	return fabsf(a - b) < 1e-3f;
}

int main(void) {
	float speed = 0.0f;
	for (int i = 0; i < 20; i++) {
		float out = pid(10.0f, speed, 0.01f);
		speed += out * 2.0f;
		moving_avg(speed);
	}
	printf("speed %.3f avg %.3f\n", speed, moving_avg(speed));
	printf("map %.3f\n", map_range(512, 0, 1023, -1.0, 1.0));
	printf("trig %.4f %.4f %.4f\n", sinf(M_PI / 6), cosf(0.5f), atan2f(1.0f, 2.0f));
	printf("misc %.3f %.3f %.3f %.3f\n", sqrtf(2), powf(2, 10), floorf(-1.5f), fabsf(-3.25f));
	printf("mod %.3f %.3f\n", fmodf(5.5f, 2), fmodf(-5.5f, 2.0f));
	printf("close %d %d\n", is_close(1.0f, 1.0001f), is_close(1.0f, 1.1f));
	return 0;
}
