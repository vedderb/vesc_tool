; Measures how fast a Dash35B, Dash35S or Dash16 is, to compare it with its simulator in VESC Tool. Upload it to the
; display, wait about 10 seconds for the line with "Done" and copy the text of the Lisp terminal. It does not change
; settings, but the package of the display has to be installed again afterwards. It needs WiFi or BLE off, as the packages
; have it, for the memory.
; The same on the simulator: vesc_tool --simDash 35b --simLisp dashsim/calibrate.lisp --simTime 15

; no-compile-file

(def hw (sysinfo 'hw-name))

; Runs fun for at least 0.15 s and prints the time of one run
(defun bench (name fun) {
    (sleep 0.02)
    (var n 0)
    (var start (systime))
    (loopwhile (< (secs-since start) 0.15) {
        (fun)
        (setq n (+ n 1))
    })
    (print (str-merge name (str-from-n (/ (* 1000.0 (secs-since start)) n) ": %.4f ms")))
})

(defun fib (n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))

(defun loop-int () (looprange i 0 500 (+ i 3)))
(defun loop-float () { (var x 1.5) (looprange i 0 500 (setq x (+ (* x 0.99) 0.1))) })
(defun loop-math () (looprange i 0 100 (sqrt (+ (sin i) (cos i) 2.0))))
(defun loop-text () (looprange i 0 50 (str-merge "a" (str-from-n i "%d") (str-from-n 1.25 "%.2f"))))
(defun loop-list () { (var l (range 100)) (sort < (map (fn (x) (mod (* x 37) 101)) l)) })

(print hw)
(print (sysinfo 'fw-ver))

(bench "Empty function" (fn () nil))
(bench "Calls, fib 12" (fn () (fib 12)))
(bench "500 integers" loop-int)
(bench "500 floats" loop-float)
(bench "100 sin, cos and sqrt" loop-math)
(bench "50 texts" loop-text)
(bench "List of 100, map and sort" loop-list)
(bench "Garbage collection" (fn () (gc)))
(bench "Array literal" (fn () (read "[1 2 3 4]")))
(bench "Allocate 16 bytes" (fn () (free (bufcreate 16))))

(def ram-buf (bufcreate 20000))
(bench "CRC of 20 kB in RAM" (fn () (crc16 ram-buf)))
(bench "Clear 20 kB" (fn () (bufclear ram-buf)))
(looprange i 0 5000 (bufset-u32 ram-buf (* i 4) (* i 7919)))
(def flash-start (systime))
(move-to-flash ram-buf)
(print (str-from-n (* 1000.0 (secs-since flash-start)) "Write 20 kB to flash: %.0f ms"))
(bench "CRC of 20 kB in flash" (fn () (crc16 ram-buf)))

(def img (img-buffer 'indexed4 160 100))
(bench "img-clear" (fn () (img-clear img 1)))
(bench "img-circle, filled" (fn () (img-circle img 80 50 45 2 '(filled))))
(bench "img-line, thick" (fn () (img-line img 5 5 150 95 3 '(thickness 5))))
(bench "img-arc, thick" (fn () (img-arc img 80 50 45 10 200 2 '(thickness 8))))
(def img2 (img-buffer 'indexed4 160 100))
(bench "img-blit" (fn () (img-blit img2 img 0 0 -1)))
(bench "img-blit, turned" (fn () (img-blit img2 img 80 50 -1 '(rotate 80 50 30) '(scale 1.2))))

(cond
    ((eq hw "Dash16") { (disp-init) (ext-disp-orientation 0) })
    (t { (disp-reset) (disp-orientation 3) (disp-set-bl 3) }))

(bench "disp-clear" (fn () (disp-clear 0x102030)))
(bench "disp-render 160x100, 4 colors" (fn () (disp-render img 10 10 '(0x000000 0xff0000 0x00ff00 0x0000ff))))
(free img)
(free img2)
(def img16 (img-buffer 'indexed16 160 100))
(bench "disp-render 160x100, 16 colors" (fn () (disp-render img16 10 10 (range 16))))
(free img16)

(cond
    ((eq hw "VDisp 900") {
        (i2c-start 'rate-400k 'pin-sda 'pin-scl)
        (var rx (bufcreate 2))
        (bench "I2C, 3 bytes and 2 bytes" (fn () (i2c-tx-rx 0x48 '(0) rx)))
    })
    ((eq hw "Dash16") (bench "ADC" (fn () (get-adc 0))))
    (t (bench "ADC" (fn () (btn-read)))))

(def can-buf (bufcreate 8))
(bench "CAN message" (fn () (can-send-sid 1 can-buf)))
(bench "EEPROM read" (fn () (eeprom-read-i 0)))
(bench "Sleep of 1 ms" (fn () (sleep 0.001)))

; What a loop has left while the display works
(def count 0)
(def run t)
(spawn 150 (fn () (loopwhile run { (setq count (+ count 1)) (yield 0) })))
(sleep 1)
(setq run nil)
(print (str-from-n count "Loops of a thread in 1 s: %d"))
(print "Done")
