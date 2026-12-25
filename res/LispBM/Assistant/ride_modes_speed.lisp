; Modes with a limit for the motor current and one for the speed, that a button steps through
; when: \b(modes?|eco|sport|turbo|profiles?|gears?)\b[^.]*?\d ?(km/?h|kph|mph)\b|\d ?(km/?h|kph|mph)\b[^.]*?\b(modes?|eco|sport|turbo|profiles?|gears?)\b

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; Pull up, so pressed reads 0
; Part of the maximum motor current and top speed in km/h of mode 0, 1 and 2
(def modes '((0.4 25.0) (0.7 45.0) (1.0 100.0)))
(def mode 0)

(defun set-mode (num) {
    (setq mode num)
    (conf-set 'l-current-max-scale (ix (ix modes mode) 0))
    (conf-set 'max-speed (/ (ix (ix modes mode) 1) 3.6)) ; This limit is in m/s
})

(set-mode 0) ; The limits of the first mode count from the start
(def pressed-last nil)

(loopwhile t {
    (var pressed (= (gpio-read 'pin-rx) 0))
    (if (and pressed (not pressed-last)) (set-mode (mod (+ mode 1) (length modes))))
    (setq pressed-last pressed)
    (sleep 0.02) ; Also debounces the button
})
