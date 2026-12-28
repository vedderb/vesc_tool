; Log values to VESC Tool or to a logger on the CAN-bus
; when: \b(log-\w+|logs?|logging|logged|logger|record\w*|csv|sd[- ]card)\b

(def log-id -1) ; -1 is VESC Tool, and else the CAN ID of the logger

; Field number, key, name, unit, decimals, and whether it is relative or a time
(log-config-field log-id 0 "v_in" "Input voltage" "V" 2 false false)
(log-config-field log-id 1 "i_motor" "Motor current" "A" 2 false false)
(log-config-field log-id 2 "speed" "Speed" "km/h" 1 false false)
(log-start log-id 3 10 true false) ; 3 fields at 10 Hz, with the time and without the position

(loopwhile t {
    (log-send-f32 log-id 0 (get-vin) (get-current) (* (get-speed) 3.6)) ; From field 0 on
    (sleep 0.1)
})
