; Values of another VESC on the CAN-bus, and whether it still sends them
; when: \bcanget\w*|\b(other|another|second|slave|master|rear|front) (esc|vesc|controller|motor)s?\b|\b(esc|vesc|controller|motor|device) (with|on|at) (the )?(can[- ])?id\b|\bcan[- ]id \d+\b|\boffline\b

(def other-id 10) ; The CAN ID of the other VESC, which has to send its status messages

(loopwhile t {
    ; Seconds since status message 1 came from it, or nil when none came yet. The values stay when it stops sending.
    (var age (can-msg-age other-id 1))
    (if (and age (< age 1.0))
        (print (str-merge (str-from-n (canget-rpm other-id) "%.0f") " ERPM, " (str-from-n (canget-vin other-id) "%.1f") " V"))
        (print "Offline")
    )
    (sleep 0.5)
})
