; Blink a light while something holds, else it is off
; when: ^(?![\s\S]*\b(display|screen)\b)(?=[\s\S]*\b(while|when\w*|if|as long as|above|below|over|under)\b)[\s\S]*?\b(blink\w*|flash(es|ing)?|on and off|toggl\w*(?=[^.]*?(\b\d+(\.\d+)? ?(k?hz|m?s|seconds?)\b|\b(times|once|twice) (per|a|every|each)\b|\bevery (second|\d))))\b

(gpio-configure 'pin-rx 'pin-mode-out)

(loopwhile t {
    (if (> (get-temp-mot) 80.0) {
        (gpio-write 'pin-rx 1)
        (sleep 0.25) ; On for half of the period, which is 0.5 s for 2 Hz
        (gpio-write 'pin-rx 0)
        (sleep 0.25) ; Off for the other half. There is no sleep after the if, as that would make it longer.
    } {
        (sleep 0.02) ; Look again soon
    })
})
