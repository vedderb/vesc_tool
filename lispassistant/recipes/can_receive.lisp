; Receive CAN frames and use the values in their bytes
; when: \b(receiv\w*|react\w*|listen\w*|decode\w*|when .*frames?|arriv\w*|incoming|from the can|read .*\bcan|\w+ sends|sent by)\b

(def volts 0.0)
(def level 0)

(defun proc-sid (id data)
    (if (= id 0x55) {
        ; bufget-u8 and bufget-i8 read one byte, -u16 and -i16 two, -u32, -i32 and -f32 four.
        ; Big endian is the default. Add 'little-endian for the other order.
        (setq volts (* (bufget-u16 data 0) 0.1)) ; Bytes 0 and 1 in steps of 0.1 V
        (setq level (bufget-u8 data 2)) ; Byte 2
    })
)

(defun event-handler ()
    (loopwhile t
        (recv
            ((event-can-sid . ((? id) . (? data))) (proc-sid id data))
            (_ nil)
)))

(event-register-handler (spawn event-handler))
(event-enable 'event-can-sid) ; event-can-eid in both places for extended IDs

(loopwhile t {
    (print (list volts level))
    (sleep 1.0)
})
