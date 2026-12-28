float up = 15.0;   // How many A it may rise in a whole second
float down = 40.0; // How many A it may fall in a whole second
float dt = 0.01;   // Seconds from one round of the loop to the next
float out = 0.0;   // In A

void main(void) {
    while (1) {
        float goal = 30.0 * get_adc_decoded(0); // In A as well
        // The loop runs many times per second, so it changes by up * dt in each round and not by up
        if (goal > out + up * dt) goal = out + up * dt;     // Without this line it rises at once
        if (goal < out - down * dt) goal = out - down * dt; // Without this line it falls at once
        out = goal;
        set_current(out);
        sleep(dt);
    }
}
