// Sends the command all the time, as the motor is released 1 second after the last one
void drive(float current, float secs) {
    uint32_t start = systime();
    while (secs_since(start) < secs) {
        // In A. In the same way with set_duty, set_rpm in ERPM, set_current_rel or set_brake. For the motor of another
        // controller on the CAN-bus it is canset_current(id, current), where id is the CAN ID of that one.
        set_current(current);
        sleep(0.01);
    }
}

void main(void) {
    drive(10.0, 3.0); // 10 A for 3 seconds
    drive(-4.0, 1.5); // Then 4 A backwards for 1.5 seconds. Both lines in while (1) { ... } go on like that.
    set_current(0.0); // Releases the motor
}
