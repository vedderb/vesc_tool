; Ramp up in a given time when a switch closes, and down in another time when it opens
; when: ^(?![\s\S]*\b(leds?|lights?|lamp|pwm)\b)(?=[\s\S]*\b(ramp\w*|soft\w*|gradual\w*|smooth\w*|slow\w*)\b)(?=[\s\S]*\b(button|switch|held|pressed|closed)\b)(?=[\s\S]*\bup\b)[\s\S]*?\bdown\b[^.;]*\b(over|in|during|for|within|takes?) (about )?\d+(\.\d+)? ?(s|secs?|seconds?)\b
; instead of: ramp_held, ramp, gpio_button_held, gpio_button, pid_limit

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The switch connects the pin to ground
(def top 1800.0) ; ERPM. In the same way with a current or a duty cycle.
(def dt 0.01) ; Seconds from one round of the loop to the next
(def out 0.0)

(loopwhile t {
    (if (= (gpio-read 'pin-rx) 0)
        (setq out (+ out (* dt (/ top 1.5)))) ; From 0 to top in 1.5 seconds
        (setq out (- out (* dt (/ top 4.0)))) ; And from top to 0 in 4 seconds
    )
    (if (> out top) (setq out top))
    (if (> out 0.0)
        (set-rpm out)
        {
            (setq out 0.0)
            (set-current 0.0) ; Releases the motor
        }
    )
    (sleep dt)
})
