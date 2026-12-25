; A round gauge on a display: a ring that fills with the speed, which is a number in its middle
; when: \b(?!fuel\b)\w+ (gauges?|speedo(meter)?s?)\b|\b(gauges?|speedo(meter)?s?)\b|\bdials?\b[^.]*?\b(display|screen)\b|\b(a|the) (ring|arc|circle)\b[^.]*?\b(fills?|full|shows?|grows?|duty|speed|current|power|level|charge|temperature)\b|\bimg-arc\b

; The font of the file library, in which each character is 16 wide and 26 high
(import "pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg" 'font)

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)
(def esc-id 10)  ; The CAN ID of the motor controller, which has to send its status messages
(def val-max 60.0) ; The value at which the gauge is full

; Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
; disp-w * disp-h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x000000 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 black, 1 white, 2 green, 3 red

; VESC Express gets the ERPM of the motor from the status messages and does not have the settings of the motor
; controller, so the speed is calculated from these
(def pole-pairs 15.0)    ; Of the motor, which is half the number of its poles
(def gear-ratio 1.0)     ; Turns of the motor for one turn of the wheel, 1.0 without gearing
(def wheel-diameter 0.7) ; In m

(defun speed-kmh () {
    (var wheel-rpm (/ (canget-rpm esc-id) pole-pairs gear-ratio)) ; Turns of the wheel per minute
    (var m-per-min (* wheel-rpm wheel-diameter 3.14159))          ; Times the way around the wheel in m
    (* m-per-min 0.06)                                            ; To km/h. For mph it is 0.03728.
})

; A ring around cx and cy with the radius r that is open at the bottom: it goes from 120 to 420 degrees, where 0 is
; to the right and 90 is down. part is how much of it is filled, 0.0 to 1.0, and txt is written in its middle.
(defun draw-gauge (cx cy r part txt) {
    (if (< part 0.0) (setq part 0.0))
    (if (> part 1.0) (setq part 1.0))
    (img-arc img cx cy r 120 420 1) ; A thin line in color 1
    (if (> part 0.0) (img-arc img cx cy r 120 (+ 120 (* part 300.0)) 2 '(thickness 14))) ; In color 2
    (img-text img (- cx (* 8 (str-len txt))) (- cy 13) 1 0 font txt)
})

(loopwhile t {
    (var kmh (speed-kmh))
    (img-clear img)
    ; In the middle of the display and 180 across, as its radius r is 90
    (draw-gauge (/ disp-w 2) (/ disp-h 2) 90 (/ kmh val-max) (str-from-n kmh "%.0f"))
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.1)
})
