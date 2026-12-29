(disp-init) ; Start the display of the Dash16
(ext-disp-orientation 0)
(pwm-start 2000 0.7 0 2) ; The backlight
(disp-clear 0)

; The button that is pressed, 0 for the left and 1 for the right one, or -1
(defun button-read () (cond ((bt1-pressed) 0) ((bt2-pressed) 1) (t -1)))
