; Switch something on above one value and off again below another one, or on and off by two different things
; when: ^(?![\s\S]*\bbetween\b)(?=[\s\S]*\b(again|back|until|once|off|allow\w*|re-?(enabl|start|leas)\w*|closed?|stops?|normal)\b)[\s\S]*?(\b(above|over|exceeds?|(higher|hotter|warmer|more|faster) than)\b[^.;]*?\d[\s\S]*?\b(below|under|(less|colder|cooler|lower|slower) than|(falls|drops|cools( down)?) to)\b[^.;]*?\d|\b(below|under|(less|colder|cooler|lower|slower) than)\b[^.;]*?\d[\s\S]*?\b(above|over|exceeds?|(higher|hotter|warmer|more|faster) than|(rises|back) to)\b[^.;]*?\d)
; instead of: warn_limited, gpio_output

(def hot nil)

; On from when start is true until stop is true. While neither is true it stays as it was, which is what goes in first.
(defun latch (was start stop) (and (or was start) (not stop)))

(gpio-configure 'pin-tx 'pin-mode-out)

(loopwhile t {
    (setq hot (latch hot (> (get-temp-fet) 70.0) (< (get-temp-fet) 55.0)))
    (gpio-write 'pin-tx (if hot 1 0)) ; A fan. Between 55 and 70 degrees it stays on or off.
    (sleep 0.1)
})
