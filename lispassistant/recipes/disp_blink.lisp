; Something on a display that blinks while a switch on a pin is on: the arrow of an indicator
; when: \bblink\w*\b[^.]*?\b(display|screen)\b|\b(display|screen)\b[^.]*?\bblink\w*|\b(indicators?|turn signals?|blinkers?)\b[^.]*?\b(display|screen)\b|\b(display|screen)\b[^.]*?\b(indicators?|turn signals?|blinkers?)\b

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)
(def pin-sw 5)   ; The switch connects this pin to GND, so the pin reads 0 while the switch is on

; Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
; disp-w * disp-h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x000000 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 black, 1 white, 2 green, 3 red

(gpio-configure pin-sw 'pin-mode-in-pu)

; An arrow that points to the left with its tip at x and y: a triangle and a bar. It is 55 wide and 40 high.
(defun draw-arrow-left (x y color) {
    (img-triangle img x y (+ x 25) (- y 20) (+ x 25) (+ y 20) color '(filled))
    (img-rectangle img (+ x 25) (- y 8) 30 16 color '(filled))
})

(def lit nil) ; Whether the arrow is shown now

(loopwhile t {
    ; Shown every other time while the switch is on, and never while it is off
    (setq lit (and (= (gpio-read pin-sw) 0) (not lit)))
    (img-clear img)
    (if lit (draw-arrow-left 10 30 2)) ; In the top left corner, in color 2
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.4) ; 0.4 s on and 0.4 s off
})
