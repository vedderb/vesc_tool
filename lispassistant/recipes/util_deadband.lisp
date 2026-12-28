; A dead band around zero, like utils_deadband
; when: \b(dead[- ]?(band|zone)|utils_deadband)\b

; 0 while x is closer to 0 than tres, and from there linear to top at top, with the sign of x.
; (deadband 0.55 0.1 1.0) gives 0.5
(defun deadband (x tres top)
    (if (< (abs x) tres)
        0.0
        (* (if (< x 0) -1.0 1.0) (/ (* top (- (abs x) tres)) (- top tres)))
    )
)
