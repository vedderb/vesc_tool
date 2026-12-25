uint32_t last_rx = 0;
bool received = false;
float value = 0.0;

// VESC Tool calls this function for each frame with a standard ID that arrives, as its name is on_can_sid. For
// frames with an extended ID the name is on_can_eid.
void on_can_sid(int id, uint8_t *data) {
    if (id == 0x55) {
        // bufget_u8 and bufget_i8 read one byte, _u16 and _i16 two, _u32, _i32 and _f32 four
        value = bufget_i16(data, 0) * 0.1; // Bytes 0 and 1, big endian
        last_rx = systime();
        received = true;
    }
}

void main(void) {
    while (1) {
        if (!received || secs_since(last_rx) > 0.5) {
            value = 0.0; // Nothing received for a while
        }
        printf("%f\n", value);
        sleep(0.1);
    }
}
