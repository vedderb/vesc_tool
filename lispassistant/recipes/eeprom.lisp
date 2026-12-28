; Store a value that remains without power
; when: \b(eeprom|(?<!not )(?<!n't )(store|save)|remember|persist\w*|power ?cycles?|odometer|non-?volatile)\b

(def ah-stored (eeprom-read-f 0)) ; nil when nothing was stored yet
(if (not ah-stored) (setq ah-stored 0.0))
(print ah-stored)
(def was-moving nil)

(loopwhile t {
    (var moving (> (abs (get-speed)) 0.3))
    ; Store once when stopping, as the memory only takes a limited number of writes
    (if (and was-moving (not moving))
        (eeprom-store-f 0 (+ ah-stored (get-ah))) ; What was stored plus what came since the start
    )
    (setq was-moving moving)
    (sleep 0.1)
})
