; Print or send something at an interval, while the loop reads a button or takes samples much more often
; when: ^(?=[\s\S]*\b(print|send|show|log|report)\w*\b)(?=[\s\S]*(\bevery (\d+(\.\d+)? ?)?(s|secs?|seconds?|minutes?)\b|\b(once|twice|\d+ times) (per|a|each|every) (second|minute)\b))(?![\s\S]*\b(display|screen|blink\w*|held)\b)[\s\S]*\b(button|press(es|ed)?|longest|highest|lowest|peak|integrat\w*|(running )?total|over the last|of the last)\b

(def last (systime))

; True once each time when that many seconds have passed
(defun every (seconds)
    (if (> (secs-since last) seconds) {
        (setq last (systime))
        t
    } nil)
)

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground
(def was-pressed nil)
(def presses 0)

(loopwhile t {
    (var pressed (= (gpio-read 'pin-rx) 0))
    (if (and pressed (not was-pressed)) (setq presses (+ presses 1)))
    (setq was-pressed pressed)
    (if (every 1.0) (print presses))
    (sleep 0.02) ; Short, so that no press is missed. Only what is after every has the interval.
})
