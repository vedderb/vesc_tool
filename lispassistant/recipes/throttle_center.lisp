; Throttle on an ADC input that rests in the middle, such as a joystick: up is forwards and down is backwards
; when: ^(?=[\s\S]*\b(adc ?\d?|joystick|thumb ?stick|pot(entiometer)?)\b)(?![\s\S]*\bppm\b)[\s\S]*?(\b(cent(er|re|ered|red)|middle|mid ?point|neutral|rest(s|ing)?)\b[^.;]{0,20}\d ?v|\d ?v(olts?)?\b[^.;]{0,25}\b(cent(er|re)|middle|mid ?point|neutral|standstill)\b)
; instead of: throttle_adc, throttle_ppm, throttle_points, map_voltage, warn_limited

(def center 1.65) ; In V, as the other two
(def dead 0.1) ; Nothing happens so close to the center
(def travel 1.5) ; From the center to the end of the throttle, which is not the dead zone

; From -1.0 to 1.0, with 0.0 in the dead zone
(defun stick (volts) {
    (var x (- volts center))
    (var size (/ (- (abs x) dead) (- travel dead)))
    (if (< size 0.0) (setq size 0.0))
    (if (> size 1.0) (setq size 1.0))
    (if (< x 0.0) (- size) size)
})

(loopwhile t {
    (var x (stick (get-adc 0)))
    (var speed (get-speed)) ; In m/s, and below 0 backwards
    (if (or (and (> x 0.0) (> speed 5.0)) (and (< x 0.0) (< speed -1.0))) (setq x 0.0)) ; No current above the top speed
    (set-current (* 15.0 x)) ; Up to 15 A in both directions
    (sleep 0.01)
})
