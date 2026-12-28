; Ramp the motor current or another command to a new value in a given time and hold it
; when: \b(ramp(s|ed|ing)?|fad(e|es|ing) (in|out)|gradual\w*|slowly|soft[- ]start|(over|during) (about |the (first|next) )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten) ?(s|secs?|seconds?))\b

; In a line between two values in secs seconds, and then it stays at the second one
(defun ramp (time from to secs)
    (if (< time secs) (+ from (* (- to from) (/ time secs))) to)
)

(def start (systime)) ; Once, before the loop

(loopwhile t { ; Goes on at the end, as the motor is released when no command comes for a while
    ; From 2 A to 10 A in 3 seconds. In the same way with set-rpm in ERPM, set-duty, set-brake or set-servo.
    (set-current (ramp (secs-since start) 2.0 10.0 3.0))
    (sleep 0.01)
})
