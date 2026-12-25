; Interpolate in a table of points
; when: \b(interpolat\w*|lookup table|look-up table|table of (points|values))\b

; table has (x y) points that are sorted by x. Outside of it the first or the last y is given.
; (interpolate 1.5 '((0.0 0.0) (1.0 10.0) (2.0 30.0))) gives 20.0
(defun interpolate (x table)
    (if (or (<= x (ix (ix table 0) 0)) (not (cdr table)))
        (ix (ix table 0) 1)
        (let ((p0 (ix table 0)) (p1 (ix table 1)))
            (if (<= x (ix p1 0))
                (+ (ix p0 1) (/ (* (- x (ix p0 0)) (- (ix p1 1) (ix p0 1))) (to-float (- (ix p1 0) (ix p0 0)))))
                (interpolate x (cdr table))
            )
        )
    )
)
