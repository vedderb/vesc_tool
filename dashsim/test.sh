#!/bin/bash
# test.sh <vesc_tool>: runs small scripts on the simulated displays from the command line and checks what they print and
# the exit code. Takes about 50 seconds and does not touch the settings of the user.
TOOL=$(realpath "$1")
[ -x "$TOOL" ] || { echo "Usage: test.sh <vesc_tool>"; exit 1; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export HOME=$T XDG_CONFIG_HOME=$T/config XDG_DATA_HOME=$T/data XDG_RUNTIME_DIR=$T/run QT_QPA_PLATFORM=offscreen
mkdir -p "$T/run"; chmod 700 "$T/run"

# run <name> <expected exit code> <expected texts, a regular expression on each line> <arguments>, with the script from stdin
run() {
    local name=$1 code=$2 text=$3; shift 3
    cat > "$T/$name.lisp"
    (
        timeout 60 "$TOOL" --simLisp "$T/$name.lisp" "$@" > "$T/$name.txt" 2>&1
        res=$?
        [ $res = "$code" ] || echo "BAD $name: exit code $res instead of $code" >> "$T/$name.bad"
        while IFS= read -r l; do
            grep -qE -- "$l" "$T/$name.txt" || echo "BAD $name: no \"$l\"" >> "$T/$name.bad"
        done <<< "$text"
        [ -s "$T/$name.bad" ] && tail -25 "$T/$name.txt" >> "$T/$name.bad"
    ) &
    # Some at a time, so that each has a processor core and the memory is enough
    while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
}

# The check of a package in all situations. It finds the mistake that only shows when the motor is hot.
cat > "$T/checked.lisp" << 'E'
(disp-init)
(ext-disp-orientation 0)
(pwm-start 2000 0.7 0 2)
(def img (img-buffer 'indexed2 172 40))
(loopwhile t {
    (img-clear img)
    (img-rectangle img 0 0 (if (> (canget-temp-motor 74) 100) not-there 100) 40 1 '(filled))
    (disp-render img 34 0 '(0 0xffffff))
    (sleep 0.1)
})
E
(
    "$TOOL" --simDash 16 --simLisp "$T/checked.lisp" --simCheck "$T/check" > "$T/check.txt" 2>&1
    [ $? = 2 ] && grep -q "^PROBLEM Hot" "$T/check.txt" && grep -q "^10 of 11 are fine" "$T/check.txt" &&
        [ "$(ls "$T/check" | grep -c png)" = 11 ] || cat "$T/check.txt" > "$T/check.bad"
) &

# Actions from other calls, with paths from the folder of the caller
echo "(print 'first)" > "$T/first.lisp"
echo "(print (list 'second (+ 1 2)))" > "$T/second.lisp"
(
    cd "$T" || exit
    timeout 60 "$TOOL" --simDash 35b --simServer test --simLisp first.lisp > server.txt 2>&1 &
    to() { "$TOOL" --simTo test "$@" 2>&1; }
    for _ in $(seq 50); do to > /dev/null && break; sleep 0.1; done
    to --simDo "0:load second.lisp" --simDo "1:png server.png" > /dev/null; res=$?
    text=$(to --simDo "0:lisp (print (list 'sum (+ 20 3)))" --simDo "0.3:report")
    to --simDo "0:nothing" > /dev/null; res="$res $?"
    to --simDo "0:quit" > /dev/null
    wait
    to > /dev/null; res="$res $?"
    [[ $res = "0 1 1" && $text = *"(sum 23)"*"Processor:"* && -s server.png ]] && grep -q "(second 3)" server.txt ||
        { echo "BAD server: $res $text"; cat server.txt; } > server.bad
) &

run slow 2 'Problem: the code is too slow for the display.*Draw' --simDash 16 --simTime 11 << 'E'
(disp-init)
(def img (img-buffer 'indexed4 160 160))
(spawn "Draw" 150 (fn () (loopwhile t {
    (img-circle img 80 80 70 1 '(filled))
    (disp-render img 0 0 '(0 0xff0000 0x00ff00 0x0000ff))
    (yield 100)
})))
E

run hello 0 '"VDisp 900"
"esp32c3"
^\[.*\] 12$
of 65536 bytes
of 5120 cells' --simDash 35b --simTime 2 << 'E'
(print (sysinfo 'hw-name))
(print (sysinfo 'hw-target))
(defun f (x) (* x 2))
(print (f 6))
E

# What a display stores is there the next time, see the end
store() {
    run store$1 0 "\\(stored $2\\)" --simDash 35b --simData "$T/data35b" --simTime 1 << 'E'
(def n (eeprom-read-i 3))
(if (= n -1) (setq n 0))
(print (list 'stored (to-i n) (conf-get 'can-status-rate-hz)))
(eeprom-store-i 3 (+ n 1))
(conf-set 'can-status-rate-hz 500)
(conf-store)
(defun main () (print (list 'main (to-i n))))
(image-save)
(main)
E
}
store 1 '0 0'

run hello16 0 '"Dash16"
> 7$' --simDash 16 --simTime 2 --simDo "1:lisp (+ 3 4)" << 'E'
(print (sysinfo 'hw-name))
E

run hello35s 0 '"Dash35S"
"esp32s31"
of 2097152 bytes
of 32768 cells' --simDash 35s --simTime 2 << 'E'
(print (sysinfo 'hw-name))
(print (sysinfo 'hw-target))
E

run notes 0 'nil nil
Note: \(ble-set-name\) is not simulated
Note: \(wifi-status\) is not simulated' --simDash 35b --simTime 1 << 'E'
(print (list (ble-set-name "a") (wifi-status)))
E

# Array literals that are larger than the block in which the reader starts, and the time for small and large ones
LITERALS="
(def a [$(seq -s ' ' 1 9000)])
(def l [| $(seq -s ' ' 1 1400) [7 8] \"x\" |])
(print (list (buflen a) (bufget-u8 a 8999) (length l) (ix l 1399) (ix l 1400)))
(def start (systime))
(looprange i 0 100 (read \"[| 1 [2 3] |]\"))
(print (if (< (secs-since start) 0.5) \"Fast\" \"Slow\"))
(setq start (systime))
$(for i in 1 2 3 4 5; do echo "(def a [$(seq -s ' ' 1 1000)])"; done)
(print (if (< (secs-since start) 0.2) \"Large fast\" \"Large slow\"))"
for d in 35b 35s; do
    run literals$d 0 '\(9000 40 1402 1400 \[7 8\]\)
"Fast"
"Large fast"' --simDash $d --simTime 4 <<< "$LITERALS"
done

# The first garbage collection frees blocks from low to high addresses, the later ones the other way
run gc35s 0 '"Fast"' --simDash 35s --simTime 3 << 'E'
(looprange i 0 2000 (bufcreate 16))
(def start (systime))
(gc)
(print (if (< (secs-since start) 0.1) "Fast" "Slow"))
E

# WiFi and BLE take half of the memory of a new display
run new 0 'of 32768 bytes
of 2560 cells' --simDash 35b --simNew --simTime 2 << 'E'
(print "New")
E

run error 2 'Error: variable_not_bound
Problem: 1 error' --simDash 35b --simTime 1 << 'E'
(print not-there)
E

run memory 2 'out_of_memory
Problem: less than 5 % of the LispBM memory' --simDash 35b --simTime 3 << 'E'
(def bufs nil)
(loopwhile t { (setq bufs (cons (bufcreate 200) bufs)) (sleep 0.002) })
E

run garbage 0 'Memory: ' --simDash 35b --simTime 3 << 'E'
(loopwhile t { (bufcreate 1000) (sleep 0.005) })
E

run buttons16 0 'Pressed 8 [2-4][0-9] ms
Pressed 10 1[12][0-9][0-9] ms' --simDash 16 --simTime 4 --simDo "1:press 0 0.03" --simDo "1.5:press 1 1.2" << 'E'
(gpio-configure 8 'pin-mode-in-pu)
(gpio-configure 10 'pin-mode-in-pu)
(defun wait-press (pin) (loopwhile t {
    (loopwhile (= (gpio-read pin) 1) (sleep 0.002))
    (var start (systime))
    (loopwhile (= (gpio-read pin) 0) (sleep 0.002))
    (puts (str-merge "Pressed " (str-from-n pin "%d ") (str-from-n (to-i (* (secs-since start) 1000)) "%d ms")))
}))
(spawn 150 wait-press 8)
(spawn 150 wait-press 10)
E

run buttons35s 0 'Button 1
Button 3' --simDash 35s --simTime 3 --simDo "1:press 1 0.2" --simDo "2:press 3 0.2" << 'E'
(btn-pull-en t)
(def last -1)
(loopwhile t {
    (var (a b) (btn-read))
    (var pressed (cond ((< a 0.3) 3) ((< b 0.57) 0) ((< b 1.0) 1) ((< b 1.6) 2) (t -1)))
    (if (and (>= pressed 0) (not-eq pressed last)) (puts (str-from-n pressed "Button %d")))
    (setq last pressed)
    (sleep 0.02)
})
E

# Clicks shorter than the time between two reads, and the double and long presses of the terminal command
run clicks 0 'Press 1 short
Press 2 short
Press 3 double
Press 4 long' --simDash 35s --simTime 7 --simDo "1:press 1 0.001" --simDo "2:press 1 0.01" --simDo "3:sim button 1 double" --simDo "4.5:sim button 1 long" << 'E'
(btn-pull-en t)
(def n 0)
(defun pressed () {
    (var (a b) (btn-read))
    (and (> b 0.57) (< b 1.0))
})
(defun wait-for (state time) {
    (var start (systime))
    (loopwhile (and (not-eq (pressed) state) (< (secs-since start) time)) (sleep 0.04))
    (secs-since start)
})
(loopwhile t {
    (if (pressed) {
        (setq n (+ n 1))
        (var held (wait-for nil 5))
        (var kind (cond
            ((> held 1.0) "long")
            ((< (wait-for t 0.28) 0.28) { (wait-for nil 5) "double" })
            (t "short")))
        (puts (str-merge (str-from-n n "Press %d ") kind))
    })
    (sleep 0.04)
})
E

# The speed of an ESC is its ERPM on the display. That is a note and not a problem.
run speed 0 'Note: the code uses canget-speed' --simDash 16 --simTime 2 << 'E'
(loopwhile t { (canget-speed 0) (sleep 0.02) })
E

# An image with main starts from the flash after a reboot, and the EEPROM keeps its values
run reboot 0 'Start 1$
Start 2$
Running main-function' --simDash 35b --simTime 4 << 'E'
@const-start
(defun main () {
    (var n (eeprom-read-i 0))
    (setq n (if (or (eq n nil) (< n 0)) 1 (+ n 1)))
    (eeprom-store-i 0 n)
    (puts (str-from-n n "Start %d"))
    (if (< n 2) { (sleep 0.5) (reboot) })
})
@const-end
(image-save)
(main)
E

# The voltage is only there when the ESC sends status message 5, which the setup wizard leaves out. The values stay as
# they were when the CAN-bus is off.
run can 0 'Voltage 0\.0
Driving$
Age [12]\.
Note: canget-vin has no value' --simDash 35b --simTime 5 --simDo "0:sim throttle 0.5" --simDo "2.5:sim can off" << 'E'
(sleep 2)
(puts (str-from-n (canget-vin 74) "Voltage %.1f"))
(puts (if (> (canget-duty 74) 0.05) "Driving" "Standing"))
(sleep 2)
(puts (str-from-n (can-msg-age 74 1) "Age %.1f"))
E

# What the devices report can be forced, and the rest goes on
run force 0 '\(forced 130 5 t\)
\(free t\)' --simDash 35b --simTime 4 --simDo "0:sim force temp_motor 130" --simDo "0:sim force soc 5" \
    --simDo "2:sim force off" << 'E'
(sleep 1.5)
(print (list 'forced (to-i (canget-temp-motor 74)) (to-i (+ (* 100 (get-bms-val 'bms-soc)) 0.5)) (< (canget-temp-fet 74) 60)))
(sleep 1.5)
(print (list 'free (< (canget-temp-motor 74) 60)))
E

run charge 0 '\(charging t t\)
\(gone t\)' --simDash 35b --simTime 5 --simDo "0:sim scenario idle" --simDo "0:sim set charge 8" --simDo "2:sim bms off" << 'E'
(sleep 1.5)
(print (list 'charging (< (get-bms-val 'bms-i-in-ic) -7) (< (get-bms-val 'bms-msg-age) 1)))
(sleep 3)
(print (list 'gone (> (get-bms-val 'bms-msg-age) 1.5)))
E

# A log with other columns than the simulation knows
cat > "$T/ride.csv" << 'E'
t_day:Time:s:3:0:1;Temp Motor:Temp Motor:C:1:0:0;x:Other::0:0:0;Current:Current:A:1:0:0;
10.0;70;1;20;
12.0;80;2;40;
16.0;90;3;-60;
E
run play 0 '\(log 70 20\)
\(log 80 40\)' --simDash 35b --simTime 5 --simDo "0:sim play $T/ride.csv" << 'E'
(defun show () (print (list 'log (to-i (+ 0.5 (canget-temp-motor 74))) (to-i (+ 0.5 (canget-current 74))))))
(sleep 1)
(show)
(sleep 2)
(show)
E

# The position follows the ride along a route, and the signal gets worse and is lost
cat > "$T/route.csv" << 'E'
gnss_lat:Latitude:deg:7:0:0;gnss_lon:Longitude:deg:7:0:0;gnss_alt:Altitude:m:2:0:0;
0;0;0;
59.0;18.0;100;
59.1;18.0;5100;
E
run route 0 '\(stopped t t t\)
\(north t t t\)
\(poor t t\)
\(lost t\)
\(good t t\)' --simDash 35s --simTime 11 --simDo "0:sim route $T/route.csv" --simDo "0:sim force speed 0" \
    --simDo "1.5:sim force speed 72" --simDo "5:gnss poor" --simDo "7:gnss off" --simDo "9:gnss good" << 'E'
(defun lat () (ix (gnss-lat-lon) 0))
(sleep 1)
(print (list 'stopped (= (lat) 59.0f64) (= (gnss-speed) 0) (= (gnss-height) 100)))
(sleep 1)
(def a (lat))
(sleep 2)
(def d (* (- (lat) a) 111320.0f64)) ; 20 m/s for two seconds
(print (list 'north (and (> d 30) (< d 50)) (> (gnss-height) 101) (< (gnss-hdop) 2)))
(sleep 2)
(print (list 'poor (> (gnss-hdop) 5) (!= (ix (gnss-lat-lon) 1) 18.0f64)))
(sleep 2)
(print (list 'lost (> (gnss-age) 1)))
(sleep 2)
(print (list 'good (< (gnss-hdop) 2) (< (gnss-age) 1)))
E

# The numbers that are integers in the firmware
for d in 35b 35s; do
    run bms$d 0 '12 cells 4 sensors' --simDash $d --simTime 2 << 'E'
(sleep 0.5) ; The BMS sends its values 10 times per second
(puts (str-merge (str-from-n (get-bms-val 'bms-cell-num) "%d cells ") (str-from-n (get-bms-val 'bms-temp-adc-num) "%d sensors")))
E
done

# The memory card is a folder, which paths and links do not leave
mkdir -p "$T/chip/NAV" "$T/pagechip"
printf 'one\ntwo\n' > "$T/chip/lines.txt"
echo secret > "$T/secret.txt"
ln -s ../secret.txt "$T/chip/link"
ln -s ../created.txt "$T/chip/dangling"
run files 0 '\(list 4 8i32\)
\(lines "one\\n" "two\\n" nil\)
\(write t t 5i32\)
\(append "Hello!"\)
\(folder t nil t nil\)
\(rename t nil\)
\(outside nil nil nil nil nil nil nil\)
\(five t nil\)
\(closed nil t t\)' --simDash 35s --simFiles "$T/chip" --simTime 2 << 'E'
(print (list 'list (length (f-ls "")) (f-size "lines.txt")))
(def f (f-open "lines.txt" "r"))
(print (list 'lines (f-readline f 20) (f-readline f 20) (f-readline f 20)))
(f-close f)
(def f (f-open "new.txt" "w"))
(print (list 'write (f-write f "Hello" 0 5) (f-close f) (f-size "new.txt")))
(def f (f-open "new.txt" "a"))
(f-write f "!" 0 1)
(f-close f)
(def f (f-open "new.txt" "r"))
(print (list 'append (f-readline f 20)))
(f-close f)
(print (list 'folder (f-mkdir "a") (f-mkdir "a") (f-rm "a") (f-ls "a")))
(print (list 'rename (f-rename "new.txt" "b.txt") (f-rename "b.txt" "lines.txt")))
(print (list 'outside (f-open "../secret.txt" "r") (f-open "link" "r") (f-open "dangling" "w") (f-ls "..")
    (f-rm "../secret.txt") (f-rm "") (nav-open "/sdcard/../secret.txt")))
(def files (map (fn (i) (f-open "lines.txt" "r")) '(1 2 3 4 5)))
(print (list 'five (number? (ix files 4)) (nav-open "/sdcard/lines.txt")))
(f-disconnect)
(print (list 'closed (f-read (first files) 1) (f-connect 1 2 3 4) (= (length (f-ls "")) 5)))
E

run nofiles 0 '\(nil nil\)
Note: \(f-open\) is not simulated
Note: \(log-start\) is not simulated' --simDash 35b --simTime 1 << 'E'
(print (list (f-open "a" "r") (log-start -2 1 10 t nil)))
E

# The Express has the same file functions. Its code is stored as VESC Tool stores it: size, checksum, flags and code.
mkdir -p "$T/express/Express/sdcard"
printf 'one\ntwo\n' > "$T/express/Express/sdcard/lines.txt"
cat > "$T/express.lisp" << 'E'
(def f (f-open "lines.txt" "r"))
(print (list 'lines (f-readline f 20) (f-tell f) (f-read f 20) (f-read f 1) (f-seek f 1) (f-read f 2) (f-size f)))
(print (list 'close (f-close f) (trap (f-close f))))
(def f (f-open "new.txt" "w"))
(print (list 'write (f-write f "Hello" 0 5) (f-write f "Hello" 1 2) (f-sync f) (f-close f) (f-size "new.txt")))
(print (list 'folder (f-mkdir "a") (f-mkdir "a") (f-ls "" 'size) (f-ls "" 1 1) (f-rm "a") (f-ls "a")))
(print (list 'rename (f-rename "new.txt" "b.txt") (f-rename "b.txt" "lines.txt") (f-size "new.txt")))
(print (list 'outside (f-open "../lisp.bin" "r") (f-ls "..") (f-rm "") (f-rm "../lisp.bin") (f-open "none" "r")))
(print (list 'five (map (fn (i) (f-open "b.txt" "r")) '(1 2 3 4 5)) (trap (f-open "b.txt" "r"))))
(print (list 'space (> (second (f-fatinfo)) 0) (f-connect 1 2 3 4)))
E
python3 - "$T" << 'E'
import binascii, struct, sys
code = b'\0\0' + open(sys.argv[1] + '/express.lisp', 'rb').read() + b'\0'
open(sys.argv[1] + '/express/Express/lisp.bin', 'wb').write(struct.pack('>IH', len(code) - 2, binascii.crc_hqx(code, 0)) + code)
E
run express 0 '\(lines "one\\n" 4i32 \[116 119 111 10\] nil t \[110 101\] 8i32\)
\(close t \(exit-error eval_error\)\)
\(write t t t t 7i32\)
\(folder t nil \(\("new.txt" nil 7\) \("lines.txt" nil 8\) \("a" t 0\)\) \(\("lines.txt" nil\)\) t nil\)
\(rename t nil -1i32\)
\(outside nil nil nil nil nil\)
\(five \(1u32 2u32 3u32 4u32 5u32\) \(exit-error eval_error\)\)
\(space t t\)' --simDash 35b --simData "$T/express" --simTime 1 << 'E'
(print 1)
E

# A log with the position, which has a row for each tenth of a second
mkdir "$T/logchip"
run log 0 'log_000_.*\.csv
volt:Voltage:V:1:0:0;n:Number::0:1:0;t_day:Time:s:3:0:1;t_day_pos:.*;gnss_lat:Latitude:deg:7:0:0;
\] 12\.5;3;[0-9.]+;[0-9.]+;59\.33000000;18\.07000000;
\(rows t\)' --simDash 35s --simFiles "$T/logchip" --simTime 3 --simDo "0:gnss 59.33 18.07" << 'E'
(log-config-field -2 0 "volt" "Voltage" "V" 1 nil nil)
(log-config-field -2 1 "n" "Number" "" 0 t nil)
(log-send-f32 -2 0 12.5)
(log-send-f64 -2 1 '(3))
(log-start -2 2 10 t t)
(sleep 1)
(log-stop -2)
(sleep 0.3)
(def name (first (first (f-ls "log_can"))))
(puts name)
(def f (f-open (str-merge "log_can/" name) "r"))
(puts (f-readline f 400))
(puts (f-readline f 400))
(def rows 1)
(loopwhile (f-readline f 400) (setq rows (+ rows 1)))
(print (list 'rows (and (> rows 7) (< rows 13))))
E

# A map with one main road from west to east, and the position on it
python3 - "$T/chip/NAV/TEST.NVA" << 'E'
import math, struct, sys, zlib

def varint(v):
    v = v << 1 if v >= 0 else (-v << 1) - 1
    res = b''
    while v > 127:
        res += bytes([v & 127 | 128])
        v >>= 7
    return res + bytes([v])

cell, radius = 16384, 6378137
x = radius * math.radians(18.07)
y = radius * math.log(math.tan(math.pi / 4 + math.radians(59.33) / 2))
cx, cy = int(x // cell), int(y // cell)
road = b'\1' + b''.join(map(varint, [2, int(x - cx * cell - 1500) // 4, int(y - cy * cell) // 4, 750, 0]))
data = struct.pack('<III', 1, len(road), 0) + road
encoder = zlib.compressobj(6, wbits=-15)
packed = encoder.compress(data) + encoder.flush()
index = struct.pack('<iiIIII', cx, cy, 36, len(packed), len(data), zlib.crc32(data))
open(sys.argv[1], 'wb').write(struct.pack('<4sII', b'NVA\0', 1, zlib.crc32(index)) + index + packed)
E
run map 0 '\(open t t nil\)
\(ready 1\)
\(moved t 100' --simDash 35s --simFiles "$T/chip" --simTime 4 --simDo "0:gnss 59.33 18.07 100 90" --simDo "3:png $T/map.png" << 'E'
(disp-reset) (disp-orientation 3) (disp-set-bl 100)
(def img (img-buffer 'rgb565 480 320))
(def ready 0)
(defun render () (nav-render-async img 59.33f64 18.07f64 15))
(print (list 'open (nav-open "/sdcard/NAV/TEST.NVA") (render) (render)))
(loopwhile (= (setq ready (nav-render-ready img)) 0) (sleep 0.01))
(print (list 'ready ready))
(disp-render img 0 0)
(sleep 1)
(print (list 'moved (> (ix (gnss-lat-lon) 1) 18.071f64) (gnss-speed)))
E

# A page that talks to the code and writes to the memory card, with the button pressed from here
cat > "$T/page.qml" << 'E'
import QtQuick
import QtQuick.Controls

Rectangle {
    anchors.fill: parent
    color: "red"
    property var commands: VescIf.commands()

    function files() {
        var data = new Uint8Array([72, 105]).buffer
        return [commands.fileBlockMkdir("a"), commands.fileBlockMkdir("a"), commands.fileBlockWrite("a/hi.txt", data),
                commands.fileBlockRead("a/hi.txt"), commands.fileBlockList("a")[0].name,
                commands.fileBlockRemove("../secret.txt"), commands.fileBlockRemove(""),
                commands.fileBlockList("..").length].join(" ")
    }

    Button {
        id: button
        onClicked: commands.sendCustomAppData("Pressed\0")
    }

    Connections {
        target: commands
        function onCustomAppDataReceived(data) { color = data.toString().replace("\0", "") }
    }
}
E
run page 0 '> true true true Hi hi.txt false false 0$
\(from-page "Pressed" 2i32\)' --simDash 35s --simFiles "$T/pagechip" --loadQml "$T/page.qml" --qmlWindowSize 480:320 \
    --simTime 4 --simDo "1.5:qml files()" --simDo "2.5:qml button.clicked()" --simDo "3.5:qmlpng $T/page.png" << 'E'
(defun handler () (loopwhile t (recv
    ((event-data-rx . (? data)) {
        (print (list 'from-page data (f-size "a/hi.txt")))
        (send-data "#00ff00")
    })
    (_ nil))))
(event-register-handler (spawn handler))
(event-enable 'event-data-rx)
E

# The files as in the firmware: a folder is only made in one that exists, and a file is only written in order. What is repeated works.
cat > "$T/transfer.qml" << 'E'
import QtQuick

Item {
    property var commands: VescIf.commands()
    property var replies: []

    function folders() {
        commands.setSendCan(true, 2)
        var res = [commands.fileBlockMkdir("a"), commands.fileBlockMkdir("a"), commands.fileBlockMkdir("x/y"),
                   commands.fileBlockRemove(""), commands.fileBlockRemove("a/.."),
                   commands.fileBlockMkdir("b"), commands.fileBlockRemove("b"), commands.fileBlockRemove("b"), commands.fileBlockList("")[0].name].join(" ")
        commands.setSendCan(true, 4)
        return res
    }

    function write() {
        // One comes too early, the one before it is repeated, and only the last one is taken after the end
        var chunks = [[0, 2], [2, 2], [6, 2], [4, 2], [4, 2], [6, 1], [7, 1], [7, 1], [2, 2]]
        chunks.forEach(function(c) {
            commands.fileWrite("b.txt", c[0], 8, new Uint8Array(c[1]).fill(65 + c[0]).buffer)
        })
    }

    Connections {
        target: commands
        function onFileWriteRx(offset, ok) { replies.push(offset + (ok ? "+" : "-")) }
    }
}
E
mkdir "$T/transferchip"
run transfer 0 '> true true false false false true true true a$
> 0\+ 2\+ 6- 4\+ 4\+ 6\+ 7\+ 7\+ 2- AACCEEGH$' --simDash 35s --simFiles "$T/transferchip" --loadQml "$T/transfer.qml" --simTime 3 \
    --simDo "1:qml write()" --simDo "2:qml replies.join(' ') + ' ' + commands.fileBlockRead('b.txt')" --simDo "2.5:qml folders()" << 'E'
(print 1)
E

run pageerror 2 'Problem: ReferenceError: nothere is not defined' --simDash 35b --loadQml "$T/page.qml" --simTime 2 \
    --simDo "1.5:qml nothere()" << 'E'
(print 1)
E

# The browser for the files on a device: the logs that it suggests to remove, the ZIP file and an upload
log() {
    # Some systems have a decimal comma, which the logs of VESC Tool never have
    LC_ALL=C awk -v n="$1" -v v="$2" -v dt="${3:-1}" 'BEGIN {
        print "kmh_vesc:Speed VESC:km/h:2:0:0;trip_vesc_abs:Trip:m:2:0:0;t_day:Time:s:3:0:1"
        for (i = 0; i < n; i++) printf "0.00;%.2f;%.3f\n", i * v, i * dt % 86400
    }'
}
mkdir -p "$T/files/log" "$T/up/sub"
log 20 0 > "$T/files/log/log_1.csv"
log 9000 0 > "$T/files/log/log_2.csv"
log 9000 4 > "$T/files/log/log_3.csv"
log 9000 0 9.602 > "$T/files/log/log_4.csv" # A day and some seconds
log 20 0 > "$T/files/log/log_10.csv"
head -c 100000 /dev/zero > "$T/big.bin"
echo upload > "$T/up/sub/new.txt"
cat > "$T/files.qml" << E
import QtQuick
import Vedder.vesc.devicefiles 1.0

Item {
    property int spaces: 0
    property bool stop: false

    DeviceFiles { id: device; commands: VescIf.commands() }

    Connections {
        target: VescIf.commands()
        function onFileSpaceRx(freeKb, totalKb) { spaces += freeKb > 0 && freeKb < totalKb }
        function onFileProgress() { if (stop) device.cancel() }
    }

    function test() {
        var files = device.list("/")
        var logs = device.standingLogs("/").map(l => l.path + (l.suggested ? "!" : "")).join(" ")
        return [logs, device.downloadZip("/", files, "file://$T/files.zip"), device.upload(["file://$T/up"], "/"),
                device.remove(["/log/log_1.csv"]), device.list("/log").length, device.list("/up/sub")[0].name].join(",")
    }

    function testCancel() {
        stop = true
        return device.upload(["file://$T/big.bin"], "/") + device.list("/").some(f => f.name === "big.bin")
    }
}
E
run files 0 '> /log/log_1.csv! /log/log_2.csv /log/log_4.csv /log/log_10.csv,,,,4,new.txt$
> big.bin was not uploaded. Cancelledfalse$
> spaces 4$' --simDash 35s --simFiles "$T/files" \
    --loadQml "$T/files.qml" --simTime 4 --simDo "1.5:qml test()" --simDo "2.5:qml testCancel()" --simDo "3:qml 'spaces ' + spaces" << 'E'
(print 1)
E

# A red picture with a green corner, in the size of each display
for d in 35b 35s 16; do
    run "png$d" 0 'Saved' --simDash $d --simTime 3 --simDo "2.5:png $T/$d.png" << 'E'
(def dash16 (eq (sysinfo 'hw-name) "Dash16"))
(if dash16 { (disp-init) (ext-disp-orientation 0) } { (disp-reset) (disp-orientation 3) (disp-set-bl 5) })
(disp-clear 0xff0000)
(sleep 0.3)
(def img (img-buffer 'indexed2 40 30))
(img-clear img 1)
(disp-render img (if dash16 34 0) 0 '(0 0x00ff00)) ; The Dash16 starts at column 34
E
done
wait
python3 -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); sys.exit(z.testzip() is not None or len(z.namelist()) != 5)' \
    "$T/files.zip" || echo "BAD files.zip" > "$T/zip.bad"
store 2 '1 500'
wait
# Starts from the image, as the code would read a 2
"$TOOL" --simDash 35b --simData "$T/data35b" --simTime 1 > "$T/image.txt" 2>&1
grep -q "(main 1)" "$T/image.txt" || cat "$T/image.txt" > "$T/image.bad"

python3 - "$T" > "$T/png.bad" << 'E'
import struct, sys, zlib

def read(path):
    d = open(path, 'rb').read()
    w, h, depth, kind = struct.unpack('>IIBB', d[16:26])
    i, data = 8, b''
    while i < len(d):
        n, t = struct.unpack('>I4s', d[i:i + 8])
        data += d[i + 8:i + 8 + n] if t == b'IDAT' else b''
        i += 12 + n
    raw, bpp, rows, last = zlib.decompress(data), 3 if kind == 2 else 4, [], None
    size = w * bpp
    for y in range(h):
        kind, r = raw[y * (size + 1)], bytearray(raw[y * (size + 1) + 1:(y + 1) * (size + 1)])
        last = last or bytes(size)
        for x in range(size):
            a, b, c = r[x - bpp] if x >= bpp else 0, last[x], last[x - bpp] if x >= bpp else 0
            q = min((a, b, c), key=lambda v: abs(a + b - c - v))
            r[x] = (r[x] + (0, a, b, (a + b) // 2, q)[kind]) & 255
        rows.append(r)
        last = r
    return w, h, lambda x, y: tuple(rows[y][x * bpp:x * bpp + 3])

green, red, road, land = (0, 255, 0), (255, 0, 0), (255, 207, 112), (236, 238, 233)
for name, size in (('35b', (480, 320)), ('35s', (480, 320)), ('16', (172, 320)), ('map', (480, 320)), ('page', (480, 320))):
    try:
        w, h, pixel = read(f'{sys.argv[1]}/{name}.png')
        places = {(2, 2): green, (39, 29): green, (41, 2): red, (2, 31): red, (w - 1, h - 1): red}
        if name == 'map':
            places = {(2, 160): road, (240, 160): road, (477, 160): road, (240, 100): land, (240, 220): land}
        elif name == 'page':
            places = {(300, 300): green}
        wrong = {p: pixel(*p) for p, c in places.items() if any(abs(x - y) > 9 for x, y in zip(pixel(*p), c))}
        if (w, h) != size or wrong:
            print('BAD picture', name, w, h, wrong)
    except Exception as e:
        print('BAD picture', name, e)
E
[ "$(cat "$T/secret.txt")" = secret ] && [ ! -e "$T/created.txt" ] || echo "BAD files outside of the folder" >> "$T/png.bad"
cat "$T"/*.bad
[ -s "$T/png.bad" ] || ls "$T" | grep -v "^png.bad" | grep -q "\.bad$" && exit 1
echo "All tests passed"
