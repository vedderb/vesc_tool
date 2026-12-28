; Change the throttle of the ADC app on its way to the motor, as the app does the rest
; when: \b(app-adc-\w+|adc app|overrid\w*|detach\w*|intercept\w*|(limit|scale|reduce|halve|cap)\w* (the )?throttle|throttle (limit|scale))\b

(app-adc-detach 1 2) ; ADC1 no longer goes to the app by itself. 1 3 does that with ADC2.

(loopwhile t {
    (var volts (get-adc 0)) ; The throttle on ADC1
    (if (> volts 2.0) (setq volts 2.0)) ; Here it never gives more than 2.0 V
    ; What the app gets in place of ADC1, in volts. It has to come all the time, or the app stops the motor.
    (app-adc-override 0 volts)
    (sleep 0.01)
})
