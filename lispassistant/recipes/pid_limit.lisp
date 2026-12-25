; Scale the current limit of the motor with a value
; when: \b(limit|reduce|derate|scale|ramp|cruise|slew)\w*\b

; 1.0 above 45 V and down to 0.3 at 40 V
(defun scale (v) {
    (var x (/ (- v 40.0) 5.0))
    (cond
        ((> x 1.0) 1.0)
        ((< x 0.0) 0.3)
        (t (+ 0.3 (* 0.7 x)))
    )
})

(loopwhile t {
    (conf-set 'l-current-max-scale (scale (get-vin)))
    (sleep 0.1)
})
