// old moves towards new by the part k each time, which is from 0.0 to 1.0. For a time constant tau in
// seconds and a loop that runs every dt seconds, k is dt / (tau + dt).
float lowpass(float old, float new, float k) { return old + k * (new - old); }

float filtered = 0.0;
float dt = 0.01;
float tau = 0.5;

void main(void) {
    while (1) {
        filtered = lowpass(filtered, get_current(), dt / (tau + dt));
        sleep(dt);
    }
}
