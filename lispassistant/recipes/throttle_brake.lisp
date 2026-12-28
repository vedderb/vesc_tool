; Throttle on one ADC input and a brake on another one, such as the two levers of a bike, where the brake wins
; when: ^(?=[\s\S]*\b(throttle|gas|accelerat\w*)\b)(?=[\s\S]*\badc ?[01]\b[\s\S]*\badc ?[12]\b|[\s\S]*\badc ?2\b[\s\S]*\badc ?1\b)[\s\S]*?\bbrak(e|es|ing) (lever|input|pedal|handle|sensor|current|with|wins|always)\b
; instead of: throttle_adc, throttle_points, map_voltage, gpio_button_held

; From 0.0 to 1.0 between two voltages
(defun position (volts from to) {
    (var x (/ (- volts from) (- to from)))
    (if (< x 0.0) 0.0 (if (> x 1.0) 1.0 x))
})

(loopwhile t {
    (var throttle (position (get-adc 0) 0.8 2.5)) ; ADC1
    (var brake (position (get-adc 1) 0.8 2.5)) ; ADC2
    ; As soon as the brake is used it gets the command, no matter where the throttle is
    (if (> brake 0.0) (set-brake (* 30.0 brake)) (set-current (* 50.0 throttle)))
    (sleep 0.01)
})
