; Move a value towards a goal by a step, like utils_step_towards
; when: \b(step[- ]towards|towards (a |the )?(goal|target|setpoint)|utils_step_towards|slew[- ]rate|rate[- ]limit\w*)\b

; Never past the goal. (step-towards 0.95 1.0 0.1) gives 1.0 and (step-towards 1.0 0.0 0.3) gives 0.7
(defun step-towards (value goal step)
    (if (< value goal)
        (if (< (+ value step) goal) (+ value step) goal)
        (if (> (- value step) goal) (- value step) goal)
    )
)
