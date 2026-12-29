(disp-reset) ; Start the display of the Dash35B
(disp-orientation 3)
(disp-set-bl 5)
(disp-clear 0)

; The button that is pressed, 0 to 3 from the left, or -1. The buttons share pins with USB, so they only work without it.
(defun button-volts (ch) {
    (var tx (bufcreate 3))
    (var rx (bufcreate 2))
    (bufset-u8 tx 0 1)
    (bufset-u16 tx 1 (+ 0x42a3 (* 0x1000 ch)))
    (i2c-tx-rx 0x48 tx)
    (sleep 0.005)
    (i2c-tx-rx 0x48 '(0) rx)
    (* (bufget-i16 rx 0) 0.000125)
})
(defun button-read () (if (connected-usb) -1 {
    (btn-pull-en t)
    (var a (button-volts 0))
    (var b (button-volts 1))
    (btn-pull-en nil)
    (cond ((< a 1.6) 3) ((< b 1.18) -1) ((< b 1.3) 0) ((< b 1.8) 1) ((< b 2.4) 2) (t -1))
}))
