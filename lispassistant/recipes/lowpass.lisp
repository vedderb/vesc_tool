; First-order low-pass filter
; when: \bfilter\w*\b(?!.*\b(frames?|messages?|ids?)\b)

(def fc 2.0) ; Cut-off frequency in Hz
(def dt 0.005) ; The filter runs at 200 Hz
(def alpha (/ dt (+ dt (/ 1.0 (* 2.0 3.14159 fc)))))
(def filtered (get-vin))

(loopwhile-thd 150 t {
    (setq filtered (+ filtered (* alpha (- (get-vin) filtered))))
    (sleep dt)
})

(loopwhile t {
    (print filtered)
    (sleep 0.5)
})
