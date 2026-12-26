; A button on a pin that toggles something when it is pressed
; when: (?<!while the |while its |while a |as long as the )\b(button|switch)\b(?! connects\b| (pin|output|the)\b[^.]*\bon and off\b|[^.]*\b(held\b(?! (down )?for)|released|let go))|\binput pin\b|(?<!is )\bpress\w*|\btoggle\w*\b(?![^.]*?(\b\d+(\.\d+)? ?(k?hz|m?s|seconds?)\b|\b(times|once|twice) (per|a|every|each)\b|\bevery (second|\d)))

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
