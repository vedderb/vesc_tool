; Play tones with the motor, which also works while it runs
; when: \b(melod\w*|tune|song|notes?|jingle|foc-play-tone|play\w* (a |the |some )?(tones?|sounds?|melody|tune|notes?))\b

; The frequency in Hz and the time in seconds of each note
(def melody '((523 0.2) (659 0.2) (784 0.4)))

(defun play (notes) {
    (loopforeach note notes {
        (foc-play-tone 0 (ix note 0) 5.0) ; Channel 0 with 5 V, until the next tone or the stop
        (sleep (ix note 1))
    })
    (foc-play-stop)
})

(play melody)
