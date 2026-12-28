; Do something once each time a condition starts, such as counting
; when: \b(falls?|drops?|rises|starts|started|begins|becomes|count\w*|how (many|often)|(each|every) time|beep\w*)\b|\b(prints?|warn\w*|sends?|says?|shows?)\b[^.,;]*? once\b(?! (per|every|a|an|each|in|at)\b)

(def count 0)
(def moving-last nil)

(loopwhile t {
    (var moving (> (abs (get-speed)) 0.5))
    (if (and moving (not moving-last)) { ; True only when it starts, not all the time while it moves
        (setq count (+ count 1))
        (print count)
    })
    (setq moving-last moving)
    (sleep 0.02)
})
