// The other VESC has to send its status messages, or canget_rpm and the others give 0. They are selected
// in VESC Tool on that VESC: App Settings > General > Can Messages Rate 1. The other values are canget_current
// for the motor current, canget_current_in for the current from the battery, canget_duty, canget_temp_fet and
// canget_temp_motor.
int other_id = 10; // The CAN ID of the other VESC

void main(void) {
    while (1) {
        // Seconds since status message 1 came from it, or NULL when none came yet. The values stay when it stops
        // sending.
        lbm_value age = can_msg_age(other_id, 1);
        if (age != NULL && age < 1.0) {
            printf("%.0f ERPM, %.1f V\n", canget_rpm(other_id), canget_vin(other_id));
        } else {
            printf("Offline\n");
        }
        sleep(0.5);
    }
}
