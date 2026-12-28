; Measure how long something takes, such as from standstill to a speed
; when: \b(measur\w*|tim(e|es|ing)|clock|stop-?watch|how (long|fast|quick\w*)|seconds)\b[\s\S]*?(\b(from (a )?(standstill|zero|0)|0 ?(-|to) ?\d+|(leaves?|above|from) (zero|standstill|0))\b|\btakes? (it )?(to|from|until)\b)[\s\S]*?\b(km/?h|kph|mph|m/s|e?rpm|speed|duty|volts?|v|standstill)\b
; instead of: once_when, print_values

(def start (systime))
(def timing nil)

(loopwhile t {
    (var speed (get-speed)) ; m/s
    ; The time starts again as long as it stands still, so it counts from the moment when it begins to move
    (if (< speed 0.1) {
        (setq start (systime))
        (setq timing t)
    })
    (if (and timing (>= speed 13.89)) { ; 50 km/h
        (setq timing nil) ; Once for each start
        (print (str-from-n (secs-since start) "0 to 50 km/h: %.2f s"))
    })
    (sleep 0.01)
})
