uint8_t tx[8];

void main(void) {
    while (1) {
        // bufset_u8 and bufset_i8 write one byte, _u16 and _i16 two, _u32, _i32 and _f32 four.
        // Big endian is the default. Add LITTLE_ENDIAN as the last argument for the other order.
        bufset_i16(tx, 0, (int)(get_temp_mot() * 10.0)); // 0.1 degrees, bytes 0 and 1
        bufset_u8(tx, 2, (int)(fabsf(get_duty()) * 100.0)); // Percent, byte 2
        can_send_sid(0x55, tx); // can_send_eid for an extended ID
        sleep(0.05); // 20 times per second
    }
}
