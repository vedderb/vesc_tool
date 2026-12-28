; Text on a display: values from the motor controller in the corners and in the middle
; when: \b(the|a|an|my|this|its|oled|lcd|tft|colou?r|small|round) (\d+ ?x ?\d+ )?(\w+ )?(display|screen)\b(?! (over|via|on|with|through|by) (the )?(can|uart|serial|ble|bluetooth|wifi)\b)|\bon[- ]screen\b|\bimg-text\b

; The font of the file library, in which each character is 16 wide and 26 high
(import "pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg" 'font)

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)
(def esc-id 10)  ; The CAN ID of the motor controller, which has to send its status messages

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

; Other values of the status messages: (canget-current esc-id) is the motor current in A, (canget-current-in esc-id)
; the current from the battery, (canget-duty esc-id) the duty cycle and (canget-temp-motor esc-id) the temperature
; of the motor.

; A text is 16 times its length wide and 26 high. This writes one with its middle at cx and cy.
(defun text-middle (cx cy color txt)
    (img-text img (- cx (* 8 (str-len txt))) (- cy 13) color 0 font txt))

; And this one with its right end at x and its top at y
(defun text-right (x y color txt)
    (img-text img (- x (* 16 (str-len txt))) y color 0 font txt))

(loopwhile t {
    (img-clear img)
    ; With its top left corner at x 0 and y 0, in color 1 on color 0
    (img-text img 0 0 1 0 font (str-from-n (canget-vin esc-id) "%.1f V"))
    ; The temperature of the motor controller in the top right corner
    (text-right disp-w 0 1 (str-from-n (canget-temp-fet esc-id) "%.0f C"))
    (img-text img 0 (- disp-h 26) 1 0 font "Ready") ; In the bottom left corner
    ; The speed in the middle, in color 2 or in color 3 when it is fast, and its unit as a second line 30 below it
    (var kmh (speed-kmh))
    (text-middle (/ disp-w 2) (/ disp-h 2) (if (> kmh 45.0) 3 2) (str-from-n kmh "%.0f"))
    (text-middle (/ disp-w 2) (+ (/ disp-h 2) 30) 1 "km/h")
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.2)
})
