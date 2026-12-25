void main(void) {
    app_adc_detach(1, 2); // ADC1 no longer goes to the app by itself. 1, 3 does that with ADC2.
    while (1) {
        float volts = get_adc(0); // The throttle on ADC1
        if (volts > 2.0) volts = 2.0; // Here it never gives more than 2.0 V
        // What the app gets in place of ADC1, in volts. It has to come all the time, or the app stops the motor.
        app_adc_override(0, volts);
        sleep(0.01);
    }
}
