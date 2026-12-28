; Modes that a button steps through, kept without power and used from the start
; when: \bmodes?\b|\b(eco|sport|turbo|profiles?|gears?)\b

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; Pull up, so pressed reads 0
(def scales '(0.4 0.7 1.0)) ; Part of the maximum motor current in mode 0, 1 and 2
(def mode (eeprom-read-i 0)) ; The number of the mode. nil when nothing was stored yet
(if (not mode) (setq mode 0))
(conf-set 'l-current-max-scale (ix scales mode)) ; The stored mode counts from the start
(def pressed-last nil)

(loopwhile t {
    (var pressed (= (gpio-read 'pin-rx) 0))
    (if (and pressed (not pressed-last)) {
        (setq mode (mod (+ mode 1) (length scales)))
        (eeprom-store-i 0 mode) ; Only when it changes, as the memory only takes a limited number of writes
        (conf-set 'l-current-max-scale (ix scales mode))
        (print (str-merge "Mode " (to-str mode)))
    })
    (setq pressed-last pressed)
    (sleep 0.02) ; Also debounces the button
})
