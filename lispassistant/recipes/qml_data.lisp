; Send values to a QML page in VESC Tool or the app, and receive commands from it
; when: \b(qml|send-data|event-data-rx|custom app data|app ui|ui page|gui|phone|mobile app)\b

(def target 0.0)

; What the page sends with mCommands.sendCustomAppData arrives here as bytes
(defun proc-data (data)
    (if (= (bufget-u8 data 0) 1) ; Byte 0 is the command, and command 1 sets the target
        (setq target (* (bufget-i16 data 1) 0.01)) ; Bytes 1 and 2 in steps of 0.01
    )
)

(defun event-handler ()
    (loopwhile t
        (recv
            ((event-data-rx . (? data)) (proc-data data))
            (_ nil)
)))

(event-register-handler (spawn event-handler))
(event-enable 'event-data-rx)

(loopwhile t {
    ; Text with a name and numbers, which the page splits at the spaces
    (send-data (str-merge "values " (str-from-n (get-vin) "%.1f ") (str-from-n (get-speed) "%.2f ") (str-from-n target "%.2f")))
    (sleep 0.2)
})
