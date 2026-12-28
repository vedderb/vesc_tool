float target = 0.0;

// What the page sends with mCommands.sendCustomAppData arrives here as bytes, as the name of the function is
// on_data_rx
void on_data_rx(uint8_t *data) {
    if (bufget_u8(data, 0) == 1) { // Byte 0 is the command, and command 1 sets the target
        target = bufget_i16(data, 1) * 0.01; // Bytes 1 and 2 in steps of 0.01
    }
}

void main(void) {
    while (1) {
        // Text with a name and numbers, which the page splits at the spaces
        char txt[40];
        sprintf(txt, "values %.1f %.2f %.2f", get_vin(), get_speed(), target);
        send_data(txt);
        sleep(0.2);
    }
}
