; A button on a pin that toggles something when it is pressed
; when: \b(button|switch|toggle\w*|input pin|press\w*)\b

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; Pull up, so pressed reads 0
(def active nil)
(def pressed-last nil)

(loopwhile t {
    (var pressed (= (gpio-read 'pin-rx) 0))
    (if (and pressed (not pressed-last)) {
        (setq active (not active))
        (print (if active "On" "Off"))
    })
    (setq pressed-last pressed)
    (sleep 0.02) ; Also debounces the button
})
