int count = 0;
bool moving_last = false;

void main(void) {
    while (1) {
        bool moving = fabsf(get_speed()) > 0.5;
        if (moving && !moving_last) { // True only when it starts, not all the time while it moves
            count++;
            printf("%d\n", count);
        }
        moving_last = moving;
        sleep(0.02);
    }
}
