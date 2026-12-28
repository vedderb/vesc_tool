; Keep something on for some more seconds after its reason ends, such as a light after a button is released
; when: ^[\s\S]*(\b(while|as long as)\b[^.]*\b(for|another) (about |at least |the next )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b (after|longer|more|when)|\bkeep\w* (it|them|that|the \w+( \w+)?) (on|high|open)\b[^.]*\b(at least|another) (\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b|\bstays? (on|high|open)\b[^.]*\bfor (about |at least |another )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b|\b(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b (longer|after (that|it (is |was )?(ends?|stops?|opens?|released|closed|gone))))

(def on nil)
(def last (systime))

; True while active is true, and for that many seconds after it
(defun stays-on (active seconds) {
    (if active {
        (setq last (systime))
        (setq on t)
    })
    (if (> (secs-since last) seconds) (setq on nil))
    on
})

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground
(gpio-configure 'pin-tx 'pin-mode-out)

(loopwhile t {
    (gpio-write 'pin-tx (if (stays-on (= (gpio-read 'pin-rx) 0) 5.0) 1 0))
    (sleep 0.02)
})
