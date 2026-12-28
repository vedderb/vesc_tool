; Plot signals over time
; when: plot|over time

(plot-init "Time (s)" "Value")
(plot-add-graph "Voltage")
(plot-add-graph "Temperature")

(def start (systime))
(loopwhile (< (secs-since start) 5.0) { ; Use t instead of the condition to plot until the code is stopped
    (var time (secs-since start))
    (plot-set-graph 0)
    (plot-send-points time (get-vin))
    (plot-set-graph 1)
    (plot-send-points time (get-temp-fet))
    (sleep 0.05)
})
