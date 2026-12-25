; A low-pass filter with a time constant
; when: \btime constant\b|\btau\b|\bcut-?off\b|\bsmooth\w*\b

; old moves towards new by the part k each time, which is from 0.0 to 1.0. For a time constant tau in
; seconds and a loop that runs every dt seconds, k is dt / (tau + dt).
(defun lowpass (old new k) (+ old (* k (- new old))))

(def filtered 0.0)
(def dt 0.01)
(def tau 0.5)

(loopwhile t {
    (setq filtered (lowpass filtered (get-current) (/ dt (+ tau dt))))
    (sleep dt)
})
