; Plot one signal against another
; when: plot.*(against|versus|\bvs\b|as a function|over (e?rpm|speed|duty|current))

(plot-init "Duty cycle" "Input current (A)") ; The x axis first
(plot-add-graph "Input current")
(plot-set-graph 0)

(loopwhile t {
    (plot-send-points (get-duty) (get-current-in))
    (sleep 0.05)
})
