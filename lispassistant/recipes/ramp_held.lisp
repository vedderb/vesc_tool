; Ramp the motor up in a given time while a button is held, and stop when it is released
; when: ^(?=[\s\S]*\b(ramp\w*|soft[- ]start\w*|gradual\w*|slowly|smooth\w*)\b)(?=[\s\S]*\b(in|over|during|for|within) (about )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten) ?(s|secs?|seconds?)\b)(?![\s\S]*\b(per|a) second\b)[\s\S]*?\b(button|switch|hold(ing)? (the|a|down)|held|pressed)\b
; instead of: ramp, gpio_button_held, gpio_button, button_clicks

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground
(def start (systime))

(loopwhile t {
    (if (= (gpio-read 'pin-rx) 0) {
        (var part (/ (secs-since start) 2.0)) ; From 0 to 1 in 2 seconds
        (if (> part 1.0) (setq part 1.0))
        (set-current (* 10.0 part)) ; Up to 10 A. In the same way with set-duty, set-rpm or set-brake.
    } {
        (setq start (systime)) ; As long as it is not pressed, so that the time starts when it is
        (set-current 0.0)
    })
    (sleep 0.01)
})
