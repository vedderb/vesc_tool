; Map a value from one range to another, like utils_map
; when: \bmap\w*\b.*\b(range|linear\w*|from .* to)\b|\bmap-range\b|utils_map\b|\brescal\w*

; (map-range 2.0 1.0 3.0 0.0 100.0) gives 50.0
(defun map-range (x in-min in-max out-min out-max)
    (+ out-min (/ (* (- x in-min) (- out-max out-min)) (to-float (- in-max in-min))))
)
