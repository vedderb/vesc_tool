; The difference of two angles and an angle in 0 to 360 degrees, like utils_angle_difference and utils_norm_angle
; when: \bangles?\b.*\b(differ\w*|norm\w*|wrap\w*|shortest|minus|between)\b|\b(differ\w*|norm\w*|wrap\w*)\b.*\bangles?\b|utils_(angle_difference|norm_angle)

; a minus b the shortest way around, so -180 to 180. (angle-diff 350.0 10.0) gives -20.0
(defun angle-diff (a b) {
    (var d (- a b))
    (loopwhile (< d -180.0) (setq d (+ d 360.0)))
    (loopwhile (> d 180.0) (setq d (- d 360.0)))
    d
})

; (norm-angle -30.0) gives 330.0
(defun norm-angle (a) {
    (loopwhile (< a 0.0) (setq a (+ a 360.0)))
    (loopwhile (>= a 360.0) (setq a (- a 360.0)))
    a
})
