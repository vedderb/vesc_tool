; Do something else for the first seconds after something happens, such as each start from standstill
; when: \bfirst\b([^.]|\.\d)*?\b(s|secs?|seconds?|ms|minutes?)\b (after|of|since|when|once|from|that)\b(?![^.]*\b(script|code|program|power\w*|boot\w*|(switched|turned) on)\b)

(def start (systime))

(loopwhile t {
    ; Set again in each round at standstill, so that the time counts from when it starts to move and not from when the
    ; script starts
    (if (< (abs (get-speed)) 0.1) (setq start (systime)))
    ; A quarter of the throttle for the first 3 seconds, and all of it after that
    (set-current-rel (* (get-adc-decoded 0) (if (< (secs-since start) 3.0) 0.25 1.0)))
    (sleep 0.01)
})
