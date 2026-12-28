; Drive backwards while a switch is closed, where the direction only changes while the motor is almost still
; when: ^(?=[\s\S]*\b(switch|button|closed|pressed)\b)(?=[\s\S]*\b(throttle|ppm|adc ?\d?|pedal|remote)\b)(?=[\s\S]*\b(still|stand\w*|stopp?\w*|below|under|slow\w*)\b)[\s\S]*?\b(revers\w*|backwards?) ?(switch|button|gear|mode|direction)?\b
; instead of: gpio_button, gpio_button_held, once_when, warn_limited

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The switch connects the pin to ground
(def backwards nil)

(loopwhile t {
    ; The switch only counts while the motor is almost still. Else the direction stays as it was.
    (if (< (abs (get-rpm)) 300.0) (setq backwards (= (gpio-read 'pin-rx) 0)))
    (var throttle (get-adc-decoded 0))
    (set-current (if backwards (* -10.0 throttle) (* 30.0 throttle))) ; Less current backwards
    (sleep 0.01)
})
