; Send and receive bytes on the UART
; when: \b(uart|serial|rs-?232|rs-?485|baud\w*)\b

(uart-start 115200) ; On the COMM port. Writing gives an error before this.
(def rx (bufcreate 20))
(def tx (bufcreate 4))

; A frame of four bytes: a start byte, two bytes of data and the sum of those three
(defun send-frame (value) {
    (bufset-u8 tx 0 0xAA)
    (bufset-u16 tx 1 value)
    (bufset-u8 tx 3 (mod (+ 0xAA (bufget-u8 tx 1) (bufget-u8 tx 2)) 256))
    (uart-write tx)
})

; In a thread of its own, as reading waits for the bytes
(loopwhile-thd 150 t {
    (var num (uart-read rx 20 0 10 0.5)) ; At most 20 bytes, until a line feed, which is 10, or for 0.5 seconds
    (if (> num 0)
        (print (list "Received" num "bytes, the first is" (bufget-u8 rx 0)))
        (sleep 0.01)
    )
})

(loopwhile t {
    (send-frame (to-i (* (get-vin) 10.0)))
    (sleep 0.1)
})
