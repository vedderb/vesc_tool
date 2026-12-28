; Use a voltage on an ADC input as a value that is linear between two points
; when: \b\d+(\.\d+)? ?v(olts?)? (is|are|means?|gives?|for|to|=)\b|\blinear\w*\b|\bin between\b|\b(adc|analog) ?(input )?[12]\b|\bpotentiometer\b|\bpot\b

; x in the range in-min to in-max becomes a value in the range out-min to out-max, and not more or less
(defun map-range (x in-min in-max out-min out-max) {
    (var pos (/ (- x in-min) (to-float (- in-max in-min))))
    (if (< pos 0.0) (setq pos 0.0))
    (if (> pos 1.0) (setq pos 1.0))
    (+ out-min (* pos (- out-max out-min)))
})

(loopwhile t {
    ; ADC1 is (get-adc 0). 0.5 V and below is 10 percent, 2.5 V and above is 90 percent, and 1.5 V is 50 percent.
    (print (map-range (get-adc 0) 0.5 2.5 10.0 90.0))
    (sleep 0.5)
})
