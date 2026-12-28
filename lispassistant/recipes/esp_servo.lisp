; Move a servo with pulses of 1 ms to 2 ms from VESC Express, which has no set-servo
; when: \b(set-servo|servos?|esc signal|rc pwm)\b

; 50 pulses per second are one every 20 ms, so a pulse of ms is on for this part of the time
(defun servo-duty (ms) (/ ms 20.0))

(def servo-pin 3) ; The GPIO that the servo is connected to. The voltage of (get-adc 0) is on GPIO 0.
(pwm-start 50 (servo-duty 1.5) 0 servo-pin 14) ; Once, before the loop: 50 Hz on channel 0 with 14 bits

(loopwhile t {
    (var pos (/ (get-adc 0) 3.3)) ; 0.0 to 1.0 for 0 V to 3.3 V
    (pwm-set-duty (servo-duty (+ 1.0 pos)) 0) ; 1 ms to 2 ms
    (sleep 0.02)
})
