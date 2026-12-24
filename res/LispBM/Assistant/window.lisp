; Average and median of the last samples
; when: filter|median|average|mean|moving|last \d+
(def window nil)

(defun add-sample (x num)
    (setq window (take (cons x window) num))
)

(defun average (lst)
    (/ (foldl + 0.0 lst) (length lst))
)

(defun median (lst)
    (ix (sort < lst) (/ (length lst) 2))
)

(loopwhile-thd 150 t { ; Takes samples at 100 Hz
    (add-sample (get-temp-fet) 7)
    (sleep 0.01)
})

(sleep 0.1) ; Until there are some samples
(loopwhile t { ; Uses the result more slowly
    (print (list (average window) (median window)))
    (sleep 1.0)
})
