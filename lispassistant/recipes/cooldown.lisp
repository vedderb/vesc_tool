; Something that a button turns on for a limited time, and then not again before a pause is over, such as a boost
; when: \bcool[- ]?down\b|\b(again|another|next|once) (only )?(after|every|per) (\d+|a|one|two|three|ten) ?(s|secs?|seconds?|minutes?)\b(?=[\s\S]*\b(at most|max\w*|up to|no longer than) (\d+|one|two|three|ten) ?(s|secs?|seconds?)\b)|\b(max\w*|at most|up to|no longer than) \d+ ?(s|secs?|seconds?)\b[^.]*\b(then|before|after)\b[^.]*\b(wait|pause|rest|again)\w*\b
; instead of: on_for, stays_on, gpio_button_step, gpio_button, warn_limited, time_after, drive_time

(def on nil)
(def changed 0) ; When it was turned on or off the last time
(def used nil)

; True while active, but for at most that many seconds, and then not again before the pause is over
(defun limited (active seconds pause) {
    (var time (secs-since changed))
    (if (if on (or (not active) (> time seconds)) (and active (or (not used) (> time pause)))) {
        (setq on (not on))
        (setq used t)
        (setq changed (systime))
    })
    on
})

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground

(loopwhile t {
    (var boost (limited (= (gpio-read 'pin-rx) 0) 3.0 20.0)) ; For 3 seconds, and then a pause of 20 seconds
    (set-current (+ (* 30.0 (get-adc-decoded 0)) (if boost 10.0 0.0))) ; 10 A on top of the throttle
    (sleep 0.01)
})
