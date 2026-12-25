; Values of another VESC on the CAN-bus, and whether it still sends them
; when: \bcanget\w*|\b(other|another|second|slave|master|rear|front) (esc|vesc|controller|motor)s?\b|\b(esc|vesc|controller|motor|device) (with|on|at) (the )?(can[- ])?id\b|\bcan[- ]id \d+\b|\boffline\b

; The other VESC has to send its status messages, or canget-rpm and the others give 0. They are selected
; in VESC Tool on that VESC: App Settings > General > Can Messages Rate 1. The other values are canget-current
; for the motor current, canget-current-in for the current from the battery, canget-duty, canget-temp-fet and
; canget-temp-motor.
(def other-id 10) ; The CAN ID of the other VESC

(loopwhile t {
    ; Seconds since status message 1 came from it, or nil when none came yet. The values stay when it stops sending.
    (var age (can-msg-age other-id 1))
    (if (and age (< age 1.0))
        (print (str-merge (str-from-n (canget-rpm other-id) "%.0f") " ERPM, " (str-from-n (canget-vin other-id) "%.1f") " V"))
        (print "Offline")
    )
    (sleep 0.5)
})
