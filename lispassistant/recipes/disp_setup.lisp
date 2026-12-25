; Set up a display that is connected to pins of VESC Express. Not needed for a display that the board has, such as that of a VESC Labs dash.
; when: \b(st77\d\d|ili9\d\d\d|ssd13\d\d|sh8[56]01b?|gc9a01|icna3306|axs15231)\b|\bdisp-(load|reset|clear)\w*|\b(set ?up|setup|init\w*|start|connect\w*|wir(e|ed|ing)|configure) (a|an|the|my) [^.]*?\b(display|screen)\b

; The font of the file library, in which each character is 16 wide and 26 high
(import "pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg" 'font)

; The pins for SD0 (data), clock, CS, reset and DC, and the speed of the SPI in MHz. Each kind of display has
; its own function with its own arguments.
(disp-load-st7789 7 6 10 20 8 40)
(disp-reset)          ; Once after disp-load
(disp-clear 0x0000ff) ; Fill the display with a color, here blue

(def disp-w 240) ; The size of the display in pixels
(def disp-h 320)

; What is drawn in the image is shown with disp-render. A color in the image is its number in the list, and 0 is
; the background, which is all of the image at first. A display with one color, such as an SSD1306 with 128 x 64
; pixels, takes an 'indexed2 image and the colors '(0x000000 0xffffff), and has room for 8 characters in a row.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x0000ff 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 blue, 1 white, 2 green, 3 red

; A text is 16 times its length wide and 26 high. This one has its middle in the middle of the display.
(def txt "Hello")
(img-text img (- (/ disp-w 2) (* 8 (str-len txt))) (- (/ disp-h 2) 13) 1 0 font txt) ; In color 1 on color 0
(img-rectangle img 20 30 100 50 2 '(rounded 8)) ; With its top left corner at x 20 and y 30, in color 2
(disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
