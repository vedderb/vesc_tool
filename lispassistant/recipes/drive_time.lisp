; Drive the motor with a current for a time, and with another one after that
; when: \b(driv(e|es|ing)|spin\w*|reverse|brak(e|es|ing)(?! light)|motor (runs|drives|turns)|(run|turn|keep)\w* (the motor|it)|set\w* the (motor )?(current|duty|speed|e?rpm))\b((?!\b(above|below|over|under|no|when|if|while|held|pressed)\b)[^.])*?\bfor (about |another )?(\d+(\.\d+)?|an?|half an?|one|two|three|four|five|six|ten)( more)? ?(s|secs?|seconds?|minutes?)\b

; Sends the command all the time, as the motor is released 1 second after the last one
(defun drive (current secs) {
    (var start (systime))
    (loopwhile (< (secs-since start) secs) {
        ; In A. In the same way with set-duty, set-rpm in ERPM, set-current-rel or set-brake. For the motor of another
        ; controller on the CAN-bus it is (canset-current id current), where id is the CAN ID of that one.
        (set-current current)
        (sleep 0.01)
    })
})

(drive 10.0 3.0) ; 10 A for 3 seconds
(drive -4.0 1.5) ; Then 4 A backwards for 1.5 seconds. Both lines in (loopwhile t { ... }) go on like that.
(set-current 0.0) ; Releases the motor
