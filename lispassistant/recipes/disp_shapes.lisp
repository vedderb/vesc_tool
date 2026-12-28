; Shapes on a display: circles, lines, triangles and rectangles
; when: \b(circles?|dots?|triangles?|arrows?|lines?|rectangles?|squares?|box(es)?|icons?|symbols?|shapes?|logo)\b[^.]*?\b(display|screen)\b|\b(display|screen)\b[^.]*?\b(circles?|dots?|triangles?|arrows?|lines?|rectangles?|squares?|box(es)?|icons?|symbols?|shapes?|logo)\b|\bdraw(ing)? (a|an|the|one|two|three|\d+) (\w+ )?(circle|dot|triangle|arrow|line|rectangle|square|box|icon|symbol|shape)s?\b|\bimg-(circle|triangle)\b

(def disp-w 320) ; The size of the display in pixels
(def disp-h 240)

; Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
; disp-w * disp-h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
(def img (img-buffer 'indexed4 disp-w disp-h))
(def colors '(0x000000 0xffffff 0x00c000 0xff0000)) ; The four of 'indexed4: 0 black, 1 white, 2 green, 3 red

; x is 0 at the left of the image and y is 0 at its top
(img-clear img)
(img-circle img 160 120 50 1 '(thickness 4))                ; The center, the radius and the color: only the edge
(img-circle img 160 120 20 3 '(filled))                     ; All of it
(img-line img 40 200 280 200 1 '(thickness 2))              ; From x and y to x and y
(img-triangle img 30 120 60 100 60 140 2 '(filled))         ; Three corners: an arrow that points to the left
(img-rectangle img 230 100 60 40 2 '(filled) '(rounded 6))  ; The top left corner, the width and the height
(disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
