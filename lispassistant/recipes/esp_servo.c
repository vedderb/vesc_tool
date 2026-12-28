// 50 pulses per second are one every 20 ms, so a pulse of ms is on for this part of the time
float servo_duty(float ms) {
    return ms / 20.0;
}

int servo_pin = 3; // The GPIO that the servo is connected to. The voltage of get_adc(0) is on GPIO 0.

void main(void) {
    pwm_start(50, servo_duty(1.5), 0, servo_pin, 14); // Once, before the loop: 50 Hz on channel 0 with 14 bits
    while (1) {
        float pos = get_adc(0) / 3.3; // 0.0 to 1.0 for 0 V to 3.3 V
        pwm_set_duty(servo_duty(1.0 + pos), 0); // 1 ms to 2 ms
        sleep(0.02);
    }
}
