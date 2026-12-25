void main(void) {
    while (1) {
        printf("FET %.1f C, battery %.1f V\n", get_temp_fet(), get_vin());
        sleep(0.5); // Seconds
    }
}
