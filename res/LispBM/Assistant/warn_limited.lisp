; Do something when a value is over a limit, but not too often
; when: \b(warn\w*|alarm|alert|notify|at most|above|below|exceed\w*|too (high|low|hot))\b

(def last-warn 0)
(def warned nil)

(loopwhile t {
    (if (and (> (get-temp-fet) 70.0) (or (not warned) (> (secs-since last-warn) 5.0))) {
        (print "The controller is hot")
        (setq last-warn (systime))
        (setq warned t)
    })
    (sleep 0.1)
})
