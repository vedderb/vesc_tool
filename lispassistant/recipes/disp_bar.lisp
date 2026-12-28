; A bar on a display that fills with a value, such as the charge of the battery
; when: \b\w+ (bars?|bargraph)\b[^.]*?\b(display|screen)\b|\b(display|screen)\b[^.]*?\b(bars?|bargraph|progress|level indicator)\b|\b(progress|level|meter|indicator)\b[^.]*?\b(display|screen)\b|\bdraw(ing)? (a|an|the|one|two|\d+) (\w+ )?bars?\b|\bimg-rectangle\b

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)

; Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
; disp-w * disp-h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x000000 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 black, 1 white, 2 green, 3 red

; A frame with its top left corner at x and y that is w wide and h high, filled from the left. part is 0.0 to 1.0.
(defun draw-bar (x y w h part color) {
    (if (< part 0.0) (setq part 0.0))
    (if (> part 1.0) (setq part 1.0))
    (img-rectangle img x y w h 1) ; The frame in color 1
    (img-rectangle img (+ x 3) (+ y 3) (* (- w 6) part) (- h 6) color '(filled))
})

(loopwhile t {
    (var soc (get-bms-val 'bms-soc)) ; The charge of the battery from the BMS, 0.0 to 1.0
    (img-clear img)
    (draw-bar 60 5 200 30 soc (if (> soc 0.3) 2 3)) ; At the top in color 2, or in color 3 when it is low
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.5)
})
