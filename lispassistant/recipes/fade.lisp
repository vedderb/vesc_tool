; Fade a light or another PWM output up and down, over and over
; when: \b(fad(e|es|ed|ing)|breath(e|es|ing)?|dim(s|med|ming)?|puls(e|es|ing) (the|an?) (led|light|lamp)|brightness|sweep\w*|up and down|back and forth|and back)\b

; From low to high in the first half of the period and back to low in the second half, over and over
(defun up-down (time low high period) {
    (var pos (/ (mod time period) period)) ; 0.0 to 1.0 in each period
    (+ low (* (- high low) (if (< pos 0.5) (* 2.0 pos) (* 2.0 (- 1.0 pos)))))
})

(pwm-start 500 0.0) ; 500 Hz on the servo pin, which needs no gpio-configure
(def start (systime)) ; Once, before the loop

(loopwhile t {
    (var duty (up-down (secs-since start) 0.0 1.0 4.0)) ; 0 % to 100 % in 2 seconds and back in 2 seconds
    (pwm-set-duty duty)
    (sleep 0.01)
})
