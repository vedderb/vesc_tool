; Print values at an interval
; when: \b(print|show|log|monitor)\b

(loopwhile t {
    (print (str-merge "FET " (str-from-n (get-temp-fet) "%.1f") " C, battery " (str-from-n (get-vin) "%.1f") " V"))
    (sleep 0.5) ; Seconds
})
