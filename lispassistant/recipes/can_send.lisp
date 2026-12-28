; Send values on the CAN-bus
; when: \b(send|transmit|broadcast)(ing)?\b.*\b(can\b|(standard|extended) id\b)|\bcan\b.*\bsend(ing)?\b

(def tx (bufcreate 8))

(loopwhile t {
    ; bufset-u8 and bufset-i8 write one byte, -u16 and -i16 two, -u32, -i32 and -f32 four.
    ; Big endian is the default. Add 'little-endian for the other order.
    (bufset-i16 tx 0 (to-i32 (* (get-temp-mot) 10.0))) ; 0.1 degrees, bytes 0 and 1
    (bufset-u8 tx 2 (to-i32 (* (abs (get-duty)) 100.0))) ; Percent, byte 2
    (can-send-sid 0x55 tx) ; can-send-eid for an extended ID
    (sleep 0.05) ; 20 times per second
})
