void main(void) {
    lbm_value starts = eeprom_read_i(0); // Address 0. NULL when nothing was stored yet
    if (starts == NULL) starts = 0;
    starts = starts + 1;
    eeprom_store_i(0, starts); // Once at the start, as the memory only takes a limited number of writes
    printf("Start number %d\n", starts);
}
