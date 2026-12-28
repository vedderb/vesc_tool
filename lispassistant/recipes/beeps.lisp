; Beep with a buzzer or flash a light on a pin a number of times, with a pause after it, over and over while something holds
; when: ^(?![\s\S]*\b(through|with) the motor\b)[\s\S]*?(\b(beep\w*|flash\w*|blink\w*|pulse\w*|sounds?|buzz\w*)\b[^.]*?\b(twice|(\d+|two|three|four|five) times)\b(?! ?((per|a|an|every|each)\b|/))|\b(two|three|four|five|\d+) ((short|fast|quick|long|rapid) )*(beeps|flashes|blinks|pulses|buzzes)\b)
; instead of: gpio_blink_while, gpio_output, once_when, fade

; On for that many seconds and off for as long, a number of times
(defun beep (times seconds)
    (looprange i 0 times {
        (gpio-write 'pin-tx 1)
        (sleep seconds)
        (gpio-write 'pin-tx 0)
        (sleep seconds)
    })
)

(gpio-configure 'pin-tx 'pin-mode-out)

(loopwhile t {
    (var temp (get-temp-fet))
    (cond
        ((> temp 80.0) { ; Five fast beeps every 2 seconds: they take 0.5 seconds
            (beep 5 0.05)
            (sleep 1.5)
        })
        ((> temp 70.0) { ; One beep every 2 seconds, which takes 0.4 seconds
            (beep 1 0.2)
            (sleep 1.6)
        })
        (t (sleep 0.1)) ; No beep
    )
})
