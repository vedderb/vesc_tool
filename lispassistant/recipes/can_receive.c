float volts = 0.0;
int level = 0;

// VESC Tool calls this function for each frame with a standard ID that arrives, as its name is on_can_sid. For
// frames with an extended ID the name is on_can_eid.
void on_can_sid(int id, uint8_t *data) {
    if (id == 0x55) {
        // bufget_u8 and bufget_i8 read one byte, _u16 and _i16 two, _u32, _i32 and _f32 four.
        // Big endian is the default. Add LITTLE_ENDIAN as the last argument for the other order.
        volts = bufget_u16(data, 0) * 0.1; // Bytes 0 and 1 in steps of 0.1 V
        level = bufget_u8(data, 2); // Byte 2
    }
}

void main(void) {
    while (1) {
        printf("%.1f V, level %d\n", volts, level);
        sleep(1.0);
    }
}
