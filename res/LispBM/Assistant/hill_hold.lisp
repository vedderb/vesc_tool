; Hill hold
; when: hillhold|\bhills?\b|\bslopes?\b|\binclines?\b|\broll(s|ing)? (back|away)\b

(def hold-current 12.0) ; A
(def delay 0.0) ; Seconds at standstill before it holds
(def max-time 20.0) ; Seconds, so that the motor does not get hot
(def armed nil) ; Set by driving, so that it holds once after each stop
(def holding nil)
(def start 0)
(def stop-time (systime)) ; The last time it was moving

(loopwhile t {
    (var throttle (get-adc-decoded 0))
    (var speed (abs (get-speed)))
    (if (> speed 0.5) (setq armed t))
    (if (> speed 0.05) (setq stop-time (systime)))

    (if (and armed (not holding) (< speed 0.05) (< throttle 0.03) (>= (secs-since stop-time) delay)) {
        (setq holding t)
        (setq armed nil)
        (setq start (systime))
    })

    (if (and holding (or (> throttle 0.03) (> (secs-since start) max-time))) {
        (setq holding nil)
        (app-disable-output 0) ; Give the control back to the app
    })

    (if holding {
        (app-disable-output 100) ; Keep the app from commanding the motor for the next 100 ms
        (set-handbrake hold-current)
    })
    (sleep 0.01)
})
