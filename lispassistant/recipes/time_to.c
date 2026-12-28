unsigned int start = 0;
bool timing = false;

void main(void) {
    while (1) {
        float speed = get_speed(); // m/s
        // The time starts again as long as it stands still, so it counts from the moment when it begins to move
        if (speed < 0.1) {
            start = systime();
            timing = true;
        }
        if (timing && speed >= 13.89) { // 50 km/h
            timing = false; // Once for each start
            printf("0 to 50 km/h: %.2f s\n", secs_since(start));
        }
        sleep(0.01);
    }
}
