; Throttle in both directions, such as PPM, with a deadband around the center
; when: throttle|\b(ppm|both directions|reverse|joystick|center|centre|signed)\b
(def deadband 0.05)

(defun sign (x) (if (< x 0.0) -1.0 1.0))

; The curve works on the size, and the sign is added back
(defun shape (x) {
    (var size (/ (- (abs x) deadband) (- 1.0 deadband)))
    (if (< size 0.0)
        0.0
        (* (sign x) (* size size)) ; Square, so soft around the center
    )
})

(loopwhile t {
    (app-disable-output 100) ; Take over from the app for the next 100 ms
    ; The last value stays when the signal is lost, and only its age tells
    (set-current-rel (if (< (get-ppm-age) 0.5) (shape (get-ppm)) 0.0))
    (sleep 0.01)
})
