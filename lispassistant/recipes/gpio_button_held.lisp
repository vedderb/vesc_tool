; Do something while a button is held, else something else
; when: ^(?![\s\S]*\b(display|screen|toggl\w*|each|once|next|why)\b)[\s\S]*?(\b(button|switch)\b[^.]*\b(held\b(?! (down )?for)|released|let go)|\b(while|as long as|hold|holding) (the|its|a) (button|switch)\b)

(gpio-configure 'pin-rx 'pin-mode-out)

(gpio-configure 'pin-tx 'pin-mode-in-pu) ; Pull up, so it reads 0 while the button connects it to ground

(loopwhile t {
    (if (= (gpio-read 'pin-tx) 0) { ; Held. It is read every time, so nothing has to be remembered.
        (gpio-write 'pin-rx 1)
    } {
        (gpio-write 'pin-rx 0) ; Released
    })
    (sleep 0.02)
})
