; Average and median of the last samples
; when: \bfilter\w*\b(?!.*\b(frames?|messages?|ids?)\b)|\bmedian\b|\baverag\w*\b|\bmean\b|\b(moving|running|rolling) (average|mean|window)\b|\blast \d+\b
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

(loopwhile-thd 150 t { ; Takes 10 samples per second, so 7 are from the last 0.7 seconds
    (add-sample (get-temp-fet) 7)
    (sleep 0.1)
})

(sleep 0.3) ; Until there are some samples
(loopwhile t { ; Uses the result more slowly
    (print (list (average window) (median window)))
    (sleep 1.0)
})
