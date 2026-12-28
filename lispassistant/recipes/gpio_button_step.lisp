; A button that makes the motor current a step larger with each press, up to a limit
; when: \b(button|press\w*)\b[^.]*?\b(increas\w*|decreas\w*|rais(e|es|ing)|lower(s|ing)?|adds?|subtracts?|(up|down) by|\d+(\.\d+)? ?\S{1,4} (more|less|higher|lower))\b|\b(increas\w*|decreas\w*|rais(e|es|ing)|lower(s|ing)?|adds?|subtracts?)\b[^.]*?\b(button|press\w*)\b

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; Pull up, so pressed reads 0
(def amps 0.0)
(def pressed-last nil)

(loopwhile t {
    (var pressed (= (gpio-read 'pin-rx) 0))
    ; Only when it was not pressed before, as the loop runs many times while the button is held
    (if (and pressed (not pressed-last)) {
        (setq amps (+ amps 3.0))
        (if (> amps 15.0) (setq amps 15.0))
    })
    (setq pressed-last pressed)
    (set-current amps) ; All the time, as the motor is released 1 s after the last command
    (sleep 0.02)
})
