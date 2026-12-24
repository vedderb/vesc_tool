; The middle one of three values, like utils_middle_of_3
; when: \b(middle|median) (one )?of (the )?(3|three)\b|\bmiddle-of-3\b|utils_middle_of_3

; Removes one value that is far off. (middle-of-3 5 1 3) gives 3
(defun middle-of-3 (a b c)
    (if (<= a b)
        (if (<= b c) b (if (<= a c) c a))
        (if (<= a c) a (if (<= b c) c b))
    )
)
