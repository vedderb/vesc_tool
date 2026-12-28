; Limit how many A the motor current may rise or fall per second
; when: \b\d+ ?(a|amps?|amperes?) ?(per (second|sec|s)|a second|/ ?s(ec)?)\b
; instead of: ramp_rate, ramp

(def up 15.0) ; How many A it may rise in a whole second
(def down 40.0) ; How many A it may fall in a whole second
(def dt 0.01) ; Seconds from one round of the loop to the next
(def out 0.0) ; In A

(loopwhile t {
    (var goal (* 30.0 (get-adc-decoded 0))) ; In A as well
    ; The loop runs many times per second, so it changes by up times dt in each round and not by up
    (if (> goal (+ out (* up dt))) (setq goal (+ out (* up dt)))) ; Without this line it rises at once
    (if (< goal (- out (* down dt))) (setq goal (- out (* down dt)))) ; Without this line it falls at once
    (setq out goal)
    (set-current out)
    (sleep dt)
})
