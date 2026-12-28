; Stop the motor when a value is over its limit, and keep it stopped until the button or throttle has been released
; when: ^(?=[\s\S]*\b(motor|current|drive|throttle|winch|run\w*|power|amps?|\d+ ?a)\b)(?=[\s\S]*\b(above|over|exceed\w*|more than|below|under|(higher|hotter|lower) than|too (hot|high|low)|trip\w*|fault|limit)\b)[\s\S]*?(\blatch\w*|\b(stay|keep|remain)(s|ing)?( it)? (off|stopped|released|dead)\b[\s\S]*?\b(until|till|unless)\b|\b(until|till|unless|before|only (when|if|after))\b[^.;]*\b(button|throttle|lever|pedal|trigger|remote|switch|stick)\b[^.;]*\b(let go|released?|neutral|cycled|back (to|at) (zero|0))\b)
; instead of: gpio_button, gpio_button_held, once_when, warn_limited, stays_on

(def tripped nil)

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground

(loopwhile t {
    (var held (= (gpio-read 'pin-rx) 0))
    (if (not held) (setq tripped nil)) ; Released, so the next press drives again
    (if (or (> (get-current) 60.0) (> (get-temp-fet) 80.0)) (setq tripped t))
    ; Tripped, it stays off while the button is held, also when the values are fine again
    (set-current (if (and held (not tripped)) 15.0 0.0))
    (sleep 0.01)
})
