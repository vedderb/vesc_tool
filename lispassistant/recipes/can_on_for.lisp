; Switch something on for a time each time a CAN frame arrives
; when: ^(?=[\s\S]*\b(frames?|can[- ](messages?|bus))\b)(?![\s\S]*\b(no (can )?(frames?|messages?)|send\w*|transmit\w*|timeout|lost|missing|stops? (coming|arriving)|average|(drive|run|spin|turn) the motor)\b)(?=[\s\S]*\b((for|after|another) (about |at least |the next )?(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b|(\d+(\.\d+)?|an?|one|two|three|four|five|ten|half an?)( more)? ?(s|secs?|seconds?|ms|minutes?)\b (longer|later|after)\b))(?=[\s\S]*\b(when\w*|if|after|each|every|once|as soon as|while)\b)[\s\S]*\b(lamps?|lights?|leds?|relays?|buzzer|horn|siren|fan|pump|valve|servo|pin|outputs?)\b

(def start (systime))
(def on nil)

(defun proc-sid (id data)
    (if (= id 0x55) {
        (setq start (systime)) ; A new frame starts the time again
        (setq on t)
    })
)

(defun event-handler ()
    (loopwhile t
        (recv
            ((event-can-sid . ((? id) . (? data))) (proc-sid id data))
            (_ nil)
)))

(event-register-handler (spawn event-handler))
(event-enable 'event-can-sid) ; event-can-eid in both places for extended IDs

(gpio-configure 'pin-tx 'pin-mode-out)

(loopwhile t {
    (if (> (secs-since start) 5.0) (setq on nil))
    (gpio-write 'pin-tx (if on 1 0))
    (sleep 0.02)
})
