; A battery icon on a display with the charge in percent next to it, and a bar that stands up and fills from the bottom
; when: \b(battery icon|battery symbol|icon|vertical\w*|upright|standing|from (the )?bottom|upwards?|bottom[- ]up|percent\w*)\b[^.]*?\b(display|screen)\b|\b(display|screen)\b[^.]*?\b(battery icon|battery symbol|icon|vertical\w*|upright|standing|from (the )?bottom|upwards?|bottom[- ]up|percent\w*)\b
; The font of the file library, in which each character is 16 wide and 26 high
(import "pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg" 'font)

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)
(def esc-id 10)  ; The CAN ID of the motor controller, which has to send its status messages

; Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
; disp-w * disp-h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x000000 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 black, 1 white, 2 green, 3 red

; A battery with its top left corner at x and y, 60 wide and 26 high, with its small pole at the right end.
; part is how full it is, 0.0 to 1.0.
(defun draw-battery (x y part) {
    (if (< part 0.0) (setq part 0.0))
    (if (> part 1.0) (setq part 1.0))
    (img-rectangle img x y 60 26 1) ; The frame in color 1
    (img-rectangle img (+ x 60) (+ y 8) 4 10 1 '(filled)) ; The pole
    (img-rectangle img (+ x 3) (+ y 3) (* 54 part) 20 (if (> part 0.2) 2 3) '(filled)) ; Filled from the left
})

; A bar that stands up, with the top left corner of its frame at x and y. It fills from the bottom: the filled part
; is fill high and starts that much above the bottom of the frame.
(defun draw-bar-up (x y w h part color) {
    (if (< part 0.0) (setq part 0.0))
    (if (> part 1.0) (setq part 1.0))
    (var fill (* (- h 6) part))
    (img-rectangle img x y w h 1)
    (img-rectangle img (+ x 3) (- (+ y h) 3 fill) (- w 6) fill color '(filled))
})

(loopwhile t {
    (var soc (get-bms-val 'bms-soc)) ; The charge of the battery from the BMS, 0.0 to 1.0
    (var txt (str-from-n (* soc 100.0) "%.0f%%")) ; In percent. %% in a format is the % sign.
    (img-clear img)
    (draw-battery (- disp-w 66) 2 soc) ; In the top right corner, with room for the pole
    (img-text img (- disp-w 72 (* 16 (str-len txt))) 2 1 0 font txt) ; The text ends to the left of the icon
    ; The power that the motor controller takes from the battery, up to 2000 W, at the left edge
    (var watts (* (canget-vin esc-id) (canget-current-in esc-id)))
    (draw-bar-up 10 40 30 190 (/ watts 2000.0) 2)
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.5)
})
