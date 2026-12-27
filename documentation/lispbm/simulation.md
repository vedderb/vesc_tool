---
title: Running code in a simulation
keywords: simulation, simulate, simulator, test without device, without hardware, offline, try code, run button, run selection, run function, evaluate, eval, ctrl enter, debug, repl, result, simulated display, virtual vesc, dash35b, dash35s, dash16, display package
sources: vesc_tool pages/pagelisp.cpp simulate setUploadDash createUploadMenu simulateBox, widgets/scripteditor.cpp updateRunButton, lisptools/lisptrial.cpp, preferences.cpp runButtonBox, virtualvesc.cpp dashNames
---

# Running code in a simulation

Parts of a script, and whole programs for displays, run without a device. A connected device is not touched.

## Running parts of the code

When the typing stops, a run button appears after the expression or function at the cursor, or after a selection. The button and Ctrl + Enter run that part and show the result in the **Console**.

It is the smallest expression at the cursor that does not need local variables from around it. Hover over the button to see which one that is. When there is none, or when the cursor is on the name of a function, it is the function that runs. If the function has parameters, a call with example arguments is put in the REPL, where they can be changed before pressing Enter.

Before that, the simulation gets the imports and definitions of the file and the calls above the expression, such as the one that starts a library. Loops, threads and output of the file are left out, so the main loop does not run. The simulation stops the code after 5 seconds. Besides what is printed and the result, the Console shows what the code would have sent to the motor, the outputs or other devices, and what it has drawn on a display.

The sensors have fixed values, such as an input voltage of 50.4 V and a speed of 0.

The button can be turned off with **Edit > Preferences > Show Run Button in the LispBM Editor**.

## The REPL

With **Simulate** checked, all that is typed in the REPL runs in the simulation. Running a part of the code checks it. Uncheck it to use the REPL with the connected device again.

## Simulated displays

The arrow next to **Upload** chooses where that button runs the code: on the connected device or on a simulated Dash35B, Dash35S or Dash16, in a window of its own. The code runs with its imports, as on the real display. **Run**, **Stop** and the REPL are for the simulated display then, and Erase, Stream and Read are off.

While a simulated display is chosen, the code is also [checked](checking.md) for it.
