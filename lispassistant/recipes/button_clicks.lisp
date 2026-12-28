; A button with a click, a double click and a long press
; when: \b(long[- ]press\w*|short[- ]press\w*|double[- ]?(click|press|tap)\w*|hold\w* (the )?button\b[^.,;]*\bfor \d|held (down )?for|clicks?|clicked|taps?)\b

(gpio-configure 'pin-rx 'pin-mode-in-pu) ; Pull up, so pressed reads 0
(def pressed-last nil)
(def press-time 0)
(def release-time 0)
(def clicks 0)
(def long-done nil)

(defun on-click () (print "Click"))
(defun on-double-click () (print "Double click"))
(defun on-long-press () (print "Long press"))

(loopwhile t {
    (var pressed (= (gpio-read 'pin-rx) 0))
    (if (and pressed (not pressed-last)) {
        (setq press-time (systime))
        (setq long-done nil)
    })
    ; Held for a second: once, and it is no click then
    (if (and pressed (not long-done) (> (secs-since press-time) 1.0)) {
        (setq long-done t)
        (setq clicks 0)
        (on-long-press)
    })
    (if (and (not pressed) pressed-last (not long-done)) {
        (setq clicks (+ clicks 1))
        (setq release-time (systime))
    })
    ; The clicks count when no further one came for 0.3 seconds
    (if (and (> clicks 0) (not pressed) (> (secs-since release-time) 0.3)) {
        (if (= clicks 1) (on-click) (on-double-click))
        (setq clicks 0)
    })
    (setq pressed-last pressed)
    (sleep 0.02) ; Also debounces the button
})
