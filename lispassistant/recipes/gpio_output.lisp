; Switch a pin
; when: \b(led|blink\w*|relay|output pin|gpio|lamp|light|buzzer)\b

(gpio-configure 'pin-rx 'pin-mode-out)

(loopwhile t {
    (gpio-write 'pin-rx 1) ; On
    (sleep 0.1)
    (gpio-write 'pin-rx 0) ; Off
    (sleep 0.9)
})
