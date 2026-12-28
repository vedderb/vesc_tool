; Limit how much a command may rise or fall per second
; when: \b(ris(e|es|ing)|rais\w*|increas\w*|chang\w*|fall\w*|drop\w*|lower\w*|decreas\w*|reduc\w*|mov(e|es|ing)|faster|slower|accelerat\w*|decelerat\w*|ramp\w*|limit\w*|go(es)? (up|down))\b([^.]|\.\d)*?((?<!once )(?<!twice )(?<!times )\bper (second|sec|s)\b|(%|percent|\d ?a|amps?|e?rpm|volts?) ?(a second\b|/ ?s\b))|\btakes? [^.,;]*?\d ?(s|secs?|seconds?) (to|for|from)\b[^.;]*\b(from (one|zero|0|standstill)|full|end|whole)\b

(def up 0.8) ; How much it may rise in a whole second
(def down 2.0) ; How much it may fall in a whole second
(def dt 0.01) ; Seconds from one round of the loop to the next
(def out 0.0)

(loopwhile t {
    (var goal (get-adc-decoded 0))
    ; The loop runs many times per second, so it changes by up times dt in each round and not by up
    (if (> goal (+ out (* up dt))) (setq goal (+ out (* up dt)))) ; Without this line it rises at once
    (if (< goal (- out (* down dt))) (setq goal (- out (* down dt)))) ; Without this line it falls at once
    (setq out goal)
    (set-current-rel out)
    (sleep dt)
})
