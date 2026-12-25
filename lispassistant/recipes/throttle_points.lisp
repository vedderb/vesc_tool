; Throttle curve through points, with straight lines between them
; when: throttle|(?<![-\w])points?\b|\btable\b|\binterpolat\w*

; Input and output of each point, from 0.0 to 1.0
(def points '((0.0 0.0) (0.4 0.1) (0.7 0.4) (1.0 1.0)))

(defun interpolate (x lst) {
    (var a (ix lst 0))
    (var b (ix lst 1))
    (cond
        ((<= x (ix a 0)) (ix a 1))
        ((<= x (ix b 0))
            (+ (ix a 1) (* (- x (ix a 0)) (/ (- (ix b 1) (ix a 1)) (- (ix b 0) (ix a 0))))))
        ((= (length lst) 2) (ix b 1))
        (t (interpolate x (rest lst)))
    )
})

(loopwhile t {
    (app-disable-output 100) ; Take over from the app for the next 100 ms
    (set-current-rel (interpolate (get-adc-decoded 0) points))
    (sleep 0.01)
})
