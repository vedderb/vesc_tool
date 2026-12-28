; Take the throttle away bit by bit between two values, such as before a speed limit or when the motor gets hot
; when: ^(?=[\s\S]*\b(throttle|current|power|limit\w*)\b)[\s\S]*?\b(fad(e|es|ed|ing)|reduc\w*|derat\w*|taper\w*|tak(e|es|ing) away|cut(s|ting)? back|less)\b(?![^.]*\b(led|light|lamp|pwm|per second|a second)\b)[\s\S]*?(\bbetween \d[\d.]* ?\S{0,6} and \d|\b(over|in|within|during|for) the (last|final) \d[\d.]* ?(km/?h|kph|mph|m/s|deg\w*|°|c\b|e?rpm|%|percent)|\b(zero|nothing|0) ?\S{0,3} (at|above|over|from) \d|\bat \d[\d.]* ?\S{0,6}( it)?( is| to)? (zero|nothing|0)\b)
; instead of: ramp, pid_limit, warn_limited

; 1.0 up to start, 0.0 from end, and in a line between them. In the same way with (get-temp-mot), (get-temp-fet) or
; (get-rpm).
(defun fade-out (x start end) {
    (var part (/ (- end x) (to-float (- end start))))
    (cond
        ((> part 1.0) 1.0)
        ((< part 0.0) 0.0)
        (t part)
    )
})

(loopwhile t {
    (var throttle (get-adc-decoded 0)) ; 0.0 to 1.0
    ; Between 11.11 and 12.5 m/s, which are 40 and 45 km/h, so over the last 5 km/h before 45 km/h
    (set-current-rel (* throttle (fade-out (get-speed) 11.11 12.5)))
    (sleep 0.01)
})
