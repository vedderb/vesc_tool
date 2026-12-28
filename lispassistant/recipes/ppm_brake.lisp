; Drive with the positive side of an input and brake with the negative side, such as PPM
; when: ^(?=[\s\S]*\bbrak)[\s\S]*?\b(ppm|joystick|remote|nunchuk|both directions|negative (side|half|values?))\b
; instead of: throttle_ppm, throttle_adc, throttle_points, map_voltage

(loopwhile t {
    (app-disable-output 100) ; Take over from the app for the next 100 ms
    ; -1.0 to 1.0. The last value stays when the signal is lost, and only its age tells.
    (var x (if (< (get-ppm-age) 0.5) (get-ppm) 0.0))
    ; Only one of them in each round, as the last command counts
    (if (< x 0.0)
        (set-brake (* -30.0 x)) ; Up to 30 A
        (set-current-rel x) ; Up to the maximum current
    )
    (sleep 0.01)
})
