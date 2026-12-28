; Throttle that only works after it was released once, such as after the start with a throttle that is held
; when: ^(?=[\s\S]*\b(throttle|gas|ppm|remote|pedal|stick)\b)(?=[\s\S]*\b(start\w*|power\w*|switch(ed)?|turn(ed)?|boot\w*|dead|kill\w*|arm\w*)\b)[\s\S]*?(\balready (pressed|open|held|on|down)\b|\b(released?|let go|neutral|zero|below|under)\b[^.]*?\b(first|once|before|again)\b|\b(first|once|until|before|again)\b[^.]*?\b(released?|let go|(at|to|is|in) (zero|neutral)|below|under|neutral)\b)
; instead of: throttle_adc, throttle_points, map_voltage, gpio_button, once_when, warn_limited

(def ready nil)

(loopwhile t {
    (var volts (get-adc 0))
    (if (< volts 0.8) (setq ready t)) ; It was released once, and works from now on. With nil it has to be released again.
    (var x (/ (- volts 0.8) (- 2.5 0.8))) ; From 0.0 at 0.8 V to 1.0 at 2.5 V
    (if (< x 0.0) (setq x 0.0))
    (if (> x 1.0) (setq x 1.0))
    (set-current (if ready (* 20.0 x) 0.0)) ; Up to 20 A
    (sleep 0.01)
})
