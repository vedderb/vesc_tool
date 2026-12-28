; Receive a command in CAN frames, and stop using it when no frame comes any more
; when: ^(?![\s\S]*\bcan id\b)(?=[\s\S]*\b(can|frames?)\b)[\s\S]*\b(timeout|times? out|no (can )?(frames?|messages?|data)|nothing (came|comes|arrives|arrived|is received|was received)|stops? (coming|arriving)|lost|missing|gone|older than|not (been )?received|throttle|brak\w*|driv\w*|spin|set-(current|duty|rpm|brake|handbrake)\S*|(use|take|as) .*\b(current|duty|speed|rpm))\b

(def last-rx 0)
(def received nil)
(def value 0.0)

(defun proc-sid (id data)
    (if (= id 0x55) {
        ; bufget-u8 and bufget-i8 read one byte, -u16 and -i16 two, -u32, -i32 and -f32 four
        (setq value (* (bufget-i16 data 0) 0.1)) ; Bytes 0 and 1, big endian
        (setq last-rx (systime))
        (setq received t)
    })
)

(defun event-handler ()
    (loopwhile t
        (recv
            ((event-can-sid . ((? id) . (? data))) (proc-sid id data))
            (_ nil)
)))

(event-register-handler (spawn event-handler))
(event-enable 'event-can-sid) ; event-can-eid for extended IDs

(loopwhile t {
    (if (or (not received) (> (secs-since last-rx) 0.5))
        (setq value 0.0) ; Nothing received for a while
    )
    (print value)
    (sleep 0.1)
})
