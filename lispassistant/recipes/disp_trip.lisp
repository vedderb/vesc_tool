; The time since the start, the distance and the highest speed on a display, as a trip computer shows them
; when: \b(trip|odometer|distance|time since|elapsed|uptime|stopwatch|timer|clock|count ?down|minutes and seconds|seconds since|highest|top speed|max(imum)? speed|peak)\b[^.]*?\b(display|screen)\b|\b(display|screen)\b[^.]*?\b(trip|odometer|distance|time since|elapsed|uptime|stopwatch|timer|clock|count ?down|minutes and seconds|seconds since|highest|top speed|max(imum)? speed|peak)\b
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

(def start-time (systime)) ; When the script started. (secs-since start-time) is how long ago that was, in seconds.
(def last-time (systime))  ; When the loop ran the last time
(def dist 0.0)             ; The distance in m
(def top-kmh 0.0)          ; The highest speed in km/h

(loopwhile t {
    (var kmh (speed-kmh))
    (if (> kmh top-kmh) (setq top-kmh kmh))
    ; The way since the last time is the speed in m/s times the seconds since then
    (setq dist (+ dist (* (/ kmh 3.6) (secs-since last-time))))
    (setq last-time (systime))

    ; The time since the start as minutes and seconds with two digits each, such as 02:05
    (var secs (to-i (secs-since start-time)))
    (var txt (str-merge (str-from-n (/ secs 60) "%02d") ":" (str-from-n (mod secs 60) "%02d")))

    (img-clear img)
    (img-text img 0 0 1 0 font txt) ; In the top left corner
    (img-text img 0 30 1 0 font (str-from-n dist "%.0f m")) ; Under it, as a line of text is 26 high
    (img-text img 0 60 1 0 font (str-from-n top-kmh "max %.0f km/h"))
    (disp-render img 0 0 colors) ; Show the image with its top left corner at x 0 and y 0 of the display
    (sleep 0.2)
})
