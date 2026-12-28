; A graph on a display of how a value changed over the last seconds
; when: \b(graphs?|charts?|curves?|history|trend|plot\w*|over time)\b[^.]*?\b(display|screen)\b|\b(display|screen)\b[^.]*?\b(graphs?|charts?|curves?|history|trend|plot\w*|over time)\b|\bdraw(ing)? (a|an|the) (\w+ )?(graph|chart|curve)\b|\bimg-line\b

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)
(def esc-id 10)  ; The CAN ID of the motor controller, which has to send its status messages
(def val-max 100.0) ; The value at the top of the graph. 0 is at the bottom.
(def points 50)      ; How many values the graph shows
(def vals (map (fn (x) 0.0) (range points)))

; Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
; disp-w * disp-h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x000000 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 black, 1 white, 2 green, 3 red

; With its top left corner at x and y, w wide and h high. The newest value is on the right.
(defun draw-graph (x y w h) {
    (var i 0)
    (var y-last nil)
    (loopforeach v vals {
        (var part (/ v val-max))
        (if (< part 0.0) (setq part 0.0))
        (if (> part 1.0) (setq part 1.0))
        (var y-now (+ y (* (- 1.0 part) (- h 1)))) ; y is 0 at the top of an image
        ; A line from the last point to this one, in color 2
        (if y-last (img-line img (+ x (/ (* (- i 1) w) points)) y-last (+ x (/ (* i w) points)) y-now 2))
        (setq y-last y-now)
        (setq i (+ i 1))
    })
})

(loopwhile t {
    ; The newest value comes last and the oldest one goes
    (setq vals (append (rest vals) (list (canget-current esc-id))))
    (img-clear img)
    (draw-graph 60 80 200 80)
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.1) ; 50 values at 10 per second are the last 5 seconds
})
