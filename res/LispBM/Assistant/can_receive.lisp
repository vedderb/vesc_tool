; Receive CAN frames, with a timeout
; when: \b(receiv\w*|react\w*|listen\w*|decode\w*|when .*frames?|arriv\w*|from the can|read .*\bcan)\b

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
