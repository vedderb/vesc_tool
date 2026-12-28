float up = 0.8;   // How much it may rise in a whole second
float down = 2.0; // How much it may fall in a whole second
float dt = 0.01;  // Seconds from one round of the loop to the next
float out = 0.0;

void main(void) {
    while (1) {
        float goal = get_adc_decoded(0);
        // The loop runs many times per second, so it changes by up * dt in each round and not by up
        if (goal > out + up * dt) goal = out + up * dt;     // Without this line it rises at once
        if (goal < out - down * dt) goal = out - down * dt; // Without this line it falls at once
        out = goal;
        set_current_rel(out);
        sleep(dt);
    }
}
