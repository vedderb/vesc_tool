bool was_moving = false;

void main(void) {
    lbm_value ah_stored = eeprom_read_f(0); // NULL when nothing was stored yet
    if (ah_stored == NULL) ah_stored = 0.0;
    printf("%f\n", ah_stored);
    while (1) {
        bool moving = fabsf(get_speed()) > 0.3;
        // Store once when stopping, as the memory only takes a limited number of writes
        if (was_moving && !moving) {
            eeprom_store_f(0, ah_stored + get_ah()); // What was stored plus what came since the start
        }
        was_moving = moving;
        sleep(0.1);
    }
}
