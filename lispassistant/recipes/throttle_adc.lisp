; Throttle on an ADC input with a voltage range, a deadband and a curve
; when: throttle

(def v-min 0.9) ; Voltage at zero throttle
(def v-max 3.0) ; Voltage at full throttle
(def deadband 0.1) ; Part of the range without output, 0.0 for none
(def curve -1.5) ; Below 0 starts softly, 0 is linear and above 0 starts aggressively

(defun clamp01 (x)
    (cond
        ((< x 0.0) 0.0)
        ((> x 1.0) 1.0)
        (t x)
))

(defun throttle () {
    (var x (clamp01 (/ (- (get-adc 0) v-min) (- v-max v-min)))) ; 0 is ADC1, 1 is ADC2
    (var y (clamp01 (/ (- x deadband) (- 1.0 deadband))))
    (throttle-curve y curve 0.0 0)
})

(loopwhile t {
    (app-disable-output 100) ; Take over from the app for the next 100 ms
    (set-current-rel (throttle))
    (sleep 0.01)
})
