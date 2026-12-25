; The sum and the CRC of bytes in a buffer
; when: \b(check-?sums?|crc\w*|sum of (the )?(first )?(\w+ )?bytes|xor of)\b

; The lowest 8 bits of the sum of the first n bytes
(defun checksum (buf n) {
    (var sum 0)
    (looprange i 0 n (setq sum (+ sum (bufget-u8 buf i))))
    (mod sum 256)
})

; (crc16 buf n) gives the CRC of the first n bytes, as the packets of VESC have it at their end
