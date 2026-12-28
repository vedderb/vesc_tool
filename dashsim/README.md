# Simulated Displays

The simulated vehicle of the Virtual VESC has a Dash35B, Dash35S or Dash16 on CAN ID 4. It runs LispBM code and packages for these displays without changes, with the memory of the real display and at about its speed. Use it to try a package before it is on a display, and to write new ones.

## From the LispBM page

The arrow at the **Upload** button of the LispBM Scripting page selects where the button runs the code. Select one of the simulated displays, and the button starts the open file with its imports on it and opens the window of the display. It does the same again each time, and the window stays where it is.

This works without a connection, and also while another device is connected, which gets nothing of it. What the code prints is in the console, and so is **Report in Console**. Nothing is stored, except what the code writes to the EEPROM, which is kept until the window is closed. That also stops the simulation.

While a display is selected the REPL below the console, **Run** and **Stop**, and the shortcuts that run the selected code or the whole file are for that display too, and never for the connected device. The prompt shows its name, such as `Dash35S>`. Special commands such as `:info` and `:ctxs` work as well. **Stream**, **Read** and **Erase** are only for a connected device, so they are off.

The rest of the vehicle runs too, with the code that is installed on the Virtual VESC. Connect to it to change the throttle or to install the Dash ESC package.

## With the Virtual VESC

1. Connect to the Virtual VESC and open its Sim page.
2. Select the display under **Display**.
3. Scan the CAN-bus, select the display (ID 4) and install its package or upload code, as with a real display. Install the Dash ESC package on the main ESC too if the display package needs it.

The page shows the picture and has the buttons, which can be held. **Double** presses a button twice and **Long** presses it for 1.3 seconds, which is a long press in the packages. **Open Window** moves all of it to a window of its own, so that it can be seen next to the code. The window stays open and works when another CAN device is selected, and shows that the display is off while VESC Tool is not connected. The number keys are the buttons there. Each display keeps its own code and settings.

Without the Dash ESC package on the ESC the display packages show the speed in kERPM, as they do not know the motor poles, the gearing and the wheel. With Dash ESC they show km/h or mph.

The display that runs a package needs 10 to 30 % of one processor core of a laptop, and up to about 75 % when its code is busy all the time. It needs nothing without code, or when VESC Tool is not connected to the Virtual VESC and the window of a display from the LispBM page is closed.

The bars show the processor load, the LispBM memory and the heap. Below them are the errors that were printed, and what would be a problem on the display. **Report in Terminal** prints more in the VESC Terminal, such as the load of each thread.

## On the command line

```bash
vesc_tool --simDash 35b --simLisp main.lisp --simTime 15 --simDo "8:press 3 0.2" --simDo "9:png page2.png"
```

This starts the display with the code, presses button 3 for 0.2 seconds after 8 seconds, saves a picture and stops after 15 seconds. What the code prints is shown with the time, and the report is at the end. No window or graphical desktop is needed.

| Option | Description |
| --- | --- |
| `--simDash 35b` | The display: `35b`, `35s` or `16` |
| `--simLisp file` | The code, a LispBM file with its imports or a `.vescpkg` |
| `--simLispMain file` | Code for the ESC, e.g. the Dash ESC package |
| `--simTime 15` | Seconds to run, 10 without it |
| `--simDo "time:action"` | Do something at a time in seconds, can be used many times |
| `--simData folder` | Keep the code, settings and EEPROM of all devices in a folder. Without it they start empty. |
| `--simNew` | Start with the settings of a new display, where WiFi and BLE take half of the memory |
| `--simSource` | Run the code as it is, not compiled to bytecode |
| `--tcpServer port` | Let another VESC Tool connect, see below |

The actions for `--simDo`:

| Action | Description |
| --- | --- |
| `press 3 0.2` | Press button 3 for 0.2 seconds |
| `png file.png` | Save the picture, at full brightness |
| `lisp (+ 1 2)` | Run an expression on the display, as in the REPL |
| `sim button 0 double` | A terminal command of the simulation, here two presses of button 0. `help` in the VESC Terminal lists them. |
| `report` | Print the report |
| `reset` | Forget the highest values and the problems, e.g. to leave out the start |
| `quit` | Stop |

The exit code is 0 when all went well, 1 when it could not run, and 2 when there was a problem: an error was printed, the code is too slow, or it uses too much memory.

## Over TCP

With `--tcpServer 65102` the simulation runs until it is stopped, or for `--simTime`. VESC Tool and other programs can connect to it at that port as to a real device: scan the CAN-bus, upload code, use the REPL and send terminal commands such as `sim button 0 on`. The picture is only shown in the VESC Tool that runs the simulation, so save it with `--simDo`.

## What is a problem

- **Too slow:** LispBM had no time left in 8 of the last 10 seconds. Other threads, such as the one for the buttons, have to wait then. Waiting in `disp-render` counts too, as no other thread runs meanwhile. Give loops a `sleep`, draw only what changed and use smaller images.
- **Too much memory:** less than 5 % of the LispBM memory was free after a garbage collection. LispBM keeps 10 % for itself, so code has run out at 90 %.
- **Too many heap cells:** less than 10 % of the cells were free after a garbage collection.
- **Errors** in the code, and a crash of the program on the chip.

**Longest time without a pause** in the report is how long a real display can miss a button press. Reading the code when it starts counts too, which is not a problem.

## How exact it is

The display runs the same LispBM as the firmware, compiled for its chip, on a simulated processor that counts clock cycles.

- **Memory:** the heap cells, the LispBM memory and what everything takes in them are the same as on the display. This is 5120 cells and 64 kB on the Dash35B and Dash16 with WiFi off, 2560 cells and 32 kB with both WiFi and BLE on, and 32768 cells and 2 MB on the Dash35S.
- **Speed:** estimated, and not compared with real displays yet. The instructions are counted, but how long the flash and the external memory take and what the other tasks of the firmware need are assumptions. Do not rely on a margin that is small. `calibrate.lisp` measures the speed of a display and of the simulator, so that they can be compared.
- **Buttons:** a press lasts as long on the display as the hand made it, also when this computer is slower than the display. A press of about a second lasts slightly longer, so that it counts as a long press. It is not lost between two reads of the code, which can happen on a real display when it is shorter than about 0.1 seconds.
- **Speed and distance of an ESC:** `canget-speed` and `canget-dist` give the ERPM and the tachometer value on a display, as in its firmware, and not m/s and meters. The report has a note when code uses them.
- **Backlight, CAN-bus, EEPROM and flash** work as on the display. An image from `image-save` starts after a reboot.
- **Not simulated:** WiFi, BLE and TCP functions, files on the memory of the Dash35S, maps, sleep modes and native libraries. These functions return nil, and the report has a note with their names.
- The colors are those that the code sends, a real display looks a bit different.

## For developers

- `rv32.cpp`: the processor. `dashsim.cpp`: the display around it, with the assumed times at the top. `dashcli.cpp`: the command line.
- `dash_c3.bin` and `dash_s31.bin`: the program that runs on the simulated chips. They have to be built again when LispBM is updated: `dashsim/guest/build.sh ../vesc_express`, which needs the compiler of ESP-IDF 6 and takes about 10 seconds. VESC Tool itself builds without it.
- `test.sh`: tests with the command line, takes about 20 seconds: `dashsim/test.sh build/lin/vesc_tool_<version>`.
