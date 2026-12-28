; Speed from ERPM and back, like the firmware does it
; when: \be?rpm\b.*\b(km/?h|mph|m/s|speed)\b|\b(km/?h|mph|m/s|speed)\b.*\be?rpm\b|\bpole ?pairs?\b|\bwheel (diameter|circumference)\b

; ERPM is the RPM of the motor times its pole pairs. The speed in m/s is
; ERPM / pole pairs / gear ratio / 60 * wheel diameter * pi.
(defun erpm-to-ms (erpm)
    (/ (* erpm (conf-get 'si-wheel-diameter) 3.14159)
       (* (/ (conf-get 'si-motor-poles) 2.0) (conf-get 'si-gear-ratio) 60.0))
)

(defun ms-to-erpm (speed)
    (/ (* speed (/ (conf-get 'si-motor-poles) 2.0) (conf-get 'si-gear-ratio) 60.0)
       (* (conf-get 'si-wheel-diameter) 3.14159))
)
