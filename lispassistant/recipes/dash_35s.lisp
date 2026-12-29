(disp-reset) ; Start the display of the Dash35S
(disp-orientation 3)
(disp-set-bl 70)
(disp-clear 0)

; The button that is pressed, 0 to 3 from the left, or -1. The buttons share pins with USB, so they only work without it.
(defun button-read () (if (connected-usb) -1 {
    (btn-pull-en t)
    (sleep 0.015)
    (var (a b) (btn-read))
    (btn-pull-en nil)
    (cond ((< a 0.3) 3) ((< b 0.2) -1) ((< b 0.54) 0) ((< b 0.93) 1) ((< b 1.6) 2) (t -1))
}))
