; Switch something on for a time each time something happens, such as the press of a button
; when: ^(?![\s\S]*(\b(while|as long as)\b[^.]*\b(for|another) (about |at least |the next )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b (after|longer|more|when)|\bstays? (on|high|open)\b[^.]*\bfor (about |at least |another )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b|\b(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b (longer|after (that|it (is |was )?(ends?|stops?|opens?|released|closed|gone)))))(?=[\s\S]*\b(for|another) (about |at least |the next )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b)(?=[\s\S]*\b(when\w*|if|after|each|every|once|as soon as|while|press\w*)\b)(?![\s\S]*\b(ha(s|ve|d) (not )?(been|come|arrived)|no \w+ (came|comes|arriv\w+|for)|held for|average|last|(drive|run|spin|turn) the motor)\b)[\s\S]*\b(lamps?|lights?|leds?|relays?|buzzer|horn|siren|fan|pump|valve|servo|pin|outputs?)\b

(def active-last t) ; Not on when the script starts
(def on nil)
(def start (systime))

; True for that many seconds each time active becomes true, no matter how long it is true
(defun on-for (active seconds) {
    (if (and active (not active-last)) {
        (setq start (systime))
        (setq on t)
    })
    (setq active-last active)
    (if (> (secs-since start) seconds) (setq on nil))
    on
})

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground
(gpio-configure 'pin-tx 'pin-mode-out)

(loopwhile t {
    (gpio-write 'pin-tx (if (on-for (= (gpio-read 'pin-rx) 0) 5.0) 1 0))
    (sleep 0.02)
})
