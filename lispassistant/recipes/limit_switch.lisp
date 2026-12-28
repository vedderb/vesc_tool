; Limit the throttle while a switch is closed or a button is held, and drive without that limit while it is open
; when: ^(?=[\s\S]*\b(throttle|adc ?\d?|ppm|pedal|lever|mode)\b)(?![\s\S]*\b(toggl\w*|each press|every press|pressed (again|twice)|steps? through|latch\w*|revers\w*|backwards?)\b)[\s\S]*?(\b(while|when|as long as|if)\b[^.,;]*\b(switch|button)\b[^.;]*\b(at most|limit\w*|no more than|half|max\w*|up to)\b|\b(at most|limit\w*|no more than|half|max\w*|up to)\b[^.;]*\b(while|when|as long as|if)\b[^.,;]*\b(switch|button)\b)
; instead of: gpio_button, gpio_button_held, pid_limit, warn_limited, once_when, throttle_adc, throttle_points

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The switch connects the pin to ground

(loopwhile t {
    (var throttle (get-adc-decoded 0)) ; 0.0 to 1.0
    (if (= (gpio-read 'pin-rx) 0) { ; Closed
        (if (> throttle 0.4) (setq throttle 0.4)) ; At most 40 %
        (if (> (get-speed) 3.0) (setq throttle 0.0)) ; No current above 3 m/s
    })
    (set-current-rel throttle) ; Always, so while the switch is open all of the throttle drives
    (sleep 0.01)
})
