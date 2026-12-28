; Several steps one after another when a button is pressed, each with its own time
; when: ^(?=[\s\S]*\b(button|press(es|ed)?|start(s|ed)?|when|switch|shorted)\b)(?=[\s\S]*\b(motor|driv\w*|spin\w*|turn\w*|current|duty|e?rpm|relay|light|led|output)\b)(?!([\s\S]*\b((blink|flash|frame|held|while)\w*|hold(s|ing)?(?! (duty|current|speed|e?rpm|each|every|\d))\w*)\b))[\s\S]*?(\b\d+(\.\d+)? ?(s|secs?|seconds?)\b[\s\S]*?\bthen\b[\s\S]*?\bfor \d+(\.\d+)? ?(s|secs?|seconds?)\b|\bfor \d+(\.\d+)? ?(s|secs?|seconds?)\b[\s\S]*?\bfor \d+(\.\d+)? ?(s|secs?|seconds?)\b|\b(step|sequence)\w*\b[\s\S]*?\b\d+(\.\d+)? ?(s|secs?|seconds?)\b (each|per step)|\beach step\b)
; instead of: drive_time, gpio_button, once_when, ramp

; Sends the command all the time, as the motor is released 1 second after the last one
(defun drive (current secs) {
    (var start (systime))
    (loopwhile (< (secs-since start) secs) {
        (set-current current) ; In A
        (sleep 0.01)
    })
})

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground

(loopwhile t {
    (if (= (gpio-read 'pin-rx) 0) {
        ; One line for each step. The next one starts when the one before has ended.
        (drive 6.0 3.0) ; 6 A for 3 seconds
        (drive 0.0 0.5) ; Released for half a second
        (drive -4.0 1.5) ; 4 A backwards for 1.5 seconds
        (set-current 0.0)
    })
    (sleep 0.02)
})
