; Values of the BMS: voltage, current, charge and the lowest and highest cell
; when: \b(bms|cell voltages?|balanc\w*)\b|(?<!\d )(?<!per )\bcells?\b(?! in (series|parallel)\b)(?![\s\S]*\bcells in (series|parallel)\b)

(loopwhile t {
    (var v-min 10.0)
    (var v-max 0.0)
    (looprange i 0 (get-bms-val 'bms-cell-num) {
        (var v (get-bms-val 'bms-v-cell i)) ; The cells count from 0
        (if (< v v-min) (setq v-min v))
        (if (> v v-max) (setq v-max v))
    })
    (print (str-merge (str-from-n (get-bms-val 'bms-v-tot) "%.1f V, ") (str-from-n (get-bms-val 'bms-i-in-ic) "%.1f A, ")
                      (str-from-n (* 100.0 (get-bms-val 'bms-soc)) "%.0f percent, cells ") ; bms-soc is 0.0 to 1.0
                      (str-from-n v-min "%.3f to ") (str-from-n v-max "%.3f V")))
    (sleep 1.0)
})
