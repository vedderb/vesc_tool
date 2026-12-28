; Limit a value to a range, like utils_truncate_number
; when: \b(clamp\w*|truncat\w*|limit\w* .*\bbetween\b|keep .*\b(between|within)\b|utils_truncate\w*)

; (clamp 5.0 0.0 3.0) gives 3.0
(defun clamp (x lo hi) (if (< x lo) lo (if (> x hi) hi x)))
