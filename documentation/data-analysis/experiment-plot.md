---
title: Experiment Plot
keywords: experiment plot, plot from lisp, lispbm plot, plot-init, plot-add-graph, plot-send-points, graph own data, scatter, export plot, png, pdf, csv, hall_analyze, hfi plot
sources: vesc_tool widgets/experimentplot.cpp, bldc lispBM README plot-init plot-add-graph plot-set-graph plot-send-points, bldc terminal.c hall_analyze, bldc motor/mcpwm_foc.c foc_plot_hfi_en
---

# Experiment Plot

Shows plots that a script or the firmware sends. The page has nothing to start by itself: it fills when something plots. The same plot is also on the LispBM Scripting page.

## Plotting from LispBM

```clj
(def start (systime))

(plot-init "Time (s)" "Current (A)")
(plot-add-graph "Motor")
(plot-add-graph "Battery")

(loopwhile t {
        (var time (secs-since start))
        (plot-set-graph 0)
        (plot-send-points time (get-current))
        (plot-set-graph 1)
        (plot-send-points time (get-current-in))
        (sleep 0.05)
})
```

- `plot-init` clears the page and names the axes. Call it once, not in the loop.
- `plot-add-graph` adds a line. The first one has index 0.
- `plot-set-graph` chooses the line that the next points go to.
- `plot-send-points` sends one point with its x and y value.

The line joins the points in the order of their x values, not in the order they arrive. A curve that goes back in x, such as a circle, is only right with points and without the line.

## Plots from the firmware

Some terminal commands plot here. `foc_plot_hfi_en` shows the signals of HFI. `hall_analyze` shows the hall sensors over the electrical angle, and **it turns the motor** to do that, so the motor must be free to turn. Type `help` in the terminal to see how to use them.

## The page

- The buttons **1** to **6** hide and show the first six lines. Lines after those always show.
- The next two buttons turn lines and points on and off. Use only points for measurements without an order.
- **History** is the number of points that are kept for each line, 2000 by default and at most 10000. The oldest are removed first.
- **Clear data** removes the points, but keeps the lines and their names.

## Export

These buttons save the plot to a file:

| Button | Gives |
|---|---|
| XML | A file that this page can open again with **Import** |
| CSV | An x and a y column for each line, for a spreadsheet |
| PNG, PDF | A picture with the size in **W** and **H**. **Scale** makes a PNG sharper. |

## Problems

- **The plot stays empty**: the script must run on the connected device, and VESC Tool must be connected when `plot-init` runs. Start the script again.
- **The start of the plot is missing**: more points than **History** were sent. Make it larger before you start.
- **The plot is slow or the script is late**: send fewer points. 20 points per second are enough for most things.
