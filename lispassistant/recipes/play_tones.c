// The frequency in Hz and the time in seconds of each note
float freqs[] = {523.0, 659.0, 784.0};
float times[] = {0.2, 0.2, 0.4};

void play(int notes) {
    for (int i = 0; i < notes; i++) {
        foc_play_tone(0, freqs[i], 5.0); // Channel 0 with 5 V, until the next tone or the stop
        sleep(times[i]);
    }
    foc_play_stop();
}

void main(void) {
    play(3);
}
