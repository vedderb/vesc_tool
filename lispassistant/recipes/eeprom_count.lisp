; Count something that is kept without power, such as how many times the controller has started
; when: \bcount\w*\b.*\b(boots?|booted|starts?|started|power|reboots?|resets?|turned on)\b|\b(boots?|booted|starts?|started|power(ed)? (on|up)|power ?cycles?|reboots?|resets?|turned on)\b.*\bcount\w*|how (many|often) .*\b(started|booted|powered)\b

(def starts (eeprom-read-i 0)) ; Address 0. nil when nothing was stored yet
(if (not starts) (setq starts 0))
(setq starts (+ starts 1))
(eeprom-store-i 0 starts) ; Once at the start, as the memory only takes a limited number of writes
(print (str-merge "Start number " (to-str starts)))
