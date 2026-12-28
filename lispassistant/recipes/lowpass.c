float fc = 2.0;   // Cut-off frequency in Hz
float dt = 0.005; // The filter runs at 200 Hz
float filtered = 0.0;

// A thread of its own for the filter, so that it keeps its rate
void filter_loop(void) {
    float alpha = dt / (dt + 1.0 / (2.0 * 3.14159 * fc));
    while (1) {
        filtered += alpha * (get_vin() - filtered);
        sleep(dt);
    }
}

void main(void) {
    filtered = get_vin();
    spawn(150, filter_loop); // Starts the function as a thread with a stack of 150
    while (1) {
        printf("%f\n", filtered);
        sleep(0.5);
    }
}
