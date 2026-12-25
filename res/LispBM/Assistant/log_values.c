int log_id = -1; // -1 is VESC Tool, and else the CAN ID of the logger

void main(void) {
    // Field number, key, name, unit, decimals, and whether it is relative or a time
    log_config_field(log_id, 0, "v_in", "Input voltage", "V", 2, false, false);
    log_config_field(log_id, 1, "i_motor", "Motor current", "A", 2, false, false);
    log_config_field(log_id, 2, "speed", "Speed", "km/h", 1, false, false);
    log_start(log_id, 3, 10, true, false); // 3 fields at 10 Hz, with the time and without the position

    while (1) {
        log_send_f32(log_id, 0, get_vin(), get_current(), get_speed() * 3.6); // From field 0 on
        sleep(0.1);
    }
}
