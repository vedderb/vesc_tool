#!/bin/bash
# test.sh <vesc_tool>: runs small scripts on the simulated displays from the command line and checks what they print and
# the exit code. Takes about 20 seconds and does not touch the settings of the user.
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

run can 0 'Voltage 4[0-9]
Driving$' --simDash 35b --simTime 4 --simDo "0:sim throttle 0.5" << 'E'
(sleep 2)
(puts (str-from-n (canget-vin 1) "Voltage %.1f"))
(puts (if (> (canget-duty 1) 0.05) "Driving" "Standing"))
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

green, red = (0, 255, 0), (255, 0, 0)
for name, size in (('35b', (480, 320)), ('35s', (480, 320)), ('16', (172, 320))):
    try:
        w, h, pixel = read(f'{sys.argv[1]}/{name}.png')
        places = {(2, 2): green, (39, 29): green, (41, 2): red, (2, 31): red, (w - 1, h - 1): red}
        wrong = {p: pixel(*p) for p, c in places.items() if any(abs(x - y) > 9 for x, y in zip(pixel(*p), c))}
        if (w, h) != size or wrong:
            print('BAD picture', name, w, h, wrong)
    except Exception as e:
        print('BAD picture', name, e)
E
cat "$T"/*.bad
[ -s "$T/png.bad" ] || ls "$T" | grep -v "^png.bad" | grep -q "\.bad$" && exit 1
echo "All tests passed"
