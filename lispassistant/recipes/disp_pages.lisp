; Pages on a display that a button switches between
; when: \b(pages?|views?|screens|menus?|tabs?)\b[^.]*?\b(buttons?|switch\w*|press\w*|cycl\w*|toggl\w*|next)\b|\b(buttons?|press\w*|switch\w*|cycl\w*|toggl\w*)\b[^.]*?\b(pages?|views?|screens|menus?)\b

; The font of the file library, in which each character is 16 wide and 26 high
(import "pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg" 'font)

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)
(def esc-id 10)  ; The CAN ID of the motor controller, which has to send its status messages
(def page 0)
(def titles '("Motor" "Battery")) ; The name of each page
(def pressed-last nil)

(gpio-configure 9 'pin-mode-in-pu) ; Pull up, so pressed reads 0

; Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
; disp-w * disp-h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x000000 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 black, 1 white, 2 green, 3 red

(loopwhile t {
    (var pressed (= (gpio-read 9) 0))
    (if (and pressed (not pressed-last)) (setq page (mod (+ page 1) (length titles))))
    (setq pressed-last pressed)

    (img-clear img)
    (img-text img 20 20 1 0 font (ix titles page)) ; The name of the page from the list, where the first is 0
    (if (= page 0) (img-text img 20 60 2 0 font (str-from-n (canget-temp-motor esc-id) "%.0f C")))
    (if (= page 1) (img-text img 20 60 2 0 font (str-from-n (canget-vin esc-id) "%.1f V")))
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.05) ; Also debounces the button
})
