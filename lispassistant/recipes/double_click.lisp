; Do something when a button is pressed twice within a time, and nothing when it is pressed once
; when: ^(?![\s\S]*\b(long|triple|short)[- ]?(click|press|tap))(?![\s\S]*\bsingle (click|press|tap)(?![^.]*\b(nothing|ignor\w*|not)\b))[\s\S]*?\b(double[- ]?(click|press|tap)\w*|(press|click|tap)\w* (it )?twice)\b
; instead of: button_clicks, gpio_button, gpio_output

(def was-pressed nil)
(def first-press nil)
(def press-time 0)

; True once at the second press, when it comes within that many seconds after the first one
(defun double-click (pressed seconds) {
    (var now (and pressed (not was-pressed)))
    (var second-press (and now first-press (< (secs-since press-time) seconds)))
    (if now {
        (setq first-press (not second-press))
        (setq press-time (systime))
    })
    (setq was-pressed pressed)
    second-press
})

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; The button connects the pin to ground
(gpio-configure 'pin-tx 'pin-mode-out)
(def on nil)

(loopwhile t {
    (if (double-click (= (gpio-read 'pin-rx) 0) 0.5) (setq on (not on)))
    (gpio-write 'pin-tx (if on 1 0))
    (sleep 0.02) ; Also debounces the button
})
