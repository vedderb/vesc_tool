# Simulated Displays

The simulated vehicle of the Virtual VESC has a Dash35B, Dash35S or Dash16 on CAN ID 4. It runs LispBM code and packages for these displays without changes, with the memory of the real display and at about its speed. Use it to try a package before it is on a display, and to write new ones.

## From the Tools menu

**Simulated Dash35B**, **Simulated Dash35S** and **Simulated Dash16** in the **Tools** menu open the window of a display and start it with what it has stored, such as an installed package. Nothing is erased.

When nothing else is connected the display is connected while its window is open, as CAN ID 4 of the Virtual VESC and selected in the list of CAN devices. Packages can then be installed on it as on a real display, with their page. A device that is already connected stays connected. Closing the window stops the simulation.

## From the LispBM page

The arrow at the **Upload** button of the LispBM Scripting page selects where the button runs the code. Select one of the simulated displays, and the button starts the open file with its imports on it and opens the window of the display. It does the same again each time, and the window stays where it is.

The display is connected as when it is opened from the Tools menu. A device that is already connected gets nothing of the code that runs on the display. Packages are always installed on the connected device.

What the code prints is in the console, and so is **Report in Console**. As with **Upload** on a real display, the code replaces the one of an installed package, but not its page and EEPROM.

While a display is selected the REPL below the console, **Run** and **Stop**, and the shortcuts that run the selected code or the whole file are for that display too, and never for the connected device. The prompt shows its name, such as `Dash35S>`. Special commands such as `:info` and `:ctxs` work as well. **Stream**, **Read** and **Erase** are only for a connected device, so they are off.

The rest of the vehicle runs too, with the code that is installed on the Virtual VESC. Connect to it, or select it in the list of CAN devices, to change the throttle or to install the Dash ESC package.

## What the devices store

The simulated devices keep what real ones do, however the display is opened. **Open Simulated Devices Folder** in the **Tools** menu opens the folder, and **Open Folder** at a display the one of that display. Each device has its own folder in it: `ESC`, `ESC2`, `Express`, `BMS`, `Dash35B`, `Dash35S` and `Dash16`.

| File | Description |
| --- | --- |
| `lisp.bin`, `qml.bin` | The installed package or uploaded code, and its page |
| `eeprom.bin` | What the `eeprom-` functions store |
| `flash.bin` | Displays: the flash for LispBM with the image from `image-save`, which the display starts from the next time. A new image is made when the code or the simulated firmware has changed, or when this file is deleted while the display does not run. |
| `conf.ini` | Displays: the configuration that `conf-store` stores |
| `sdcard` | Express and Dash35S: the memory card, for the `f-` functions and the file commands of VESC Tool. On the Dash35S it also has the maps in `NAV` and the logs in `log_can`. The code can change and remove the files in it. VESC Tool adds the example logs of the documentation in `example_logs` when it lists the files, for the log viewers. |

Close the window of the display before its files are changed, except for the ones on the memory card. A copy of the folder of a display keeps its state.

## With the Virtual VESC

1. Connect to the Virtual VESC and open its Sim page.
2. Select the display under **Display**.
3. Scan the CAN-bus, select the display (ID 4) and install its package or upload code, as with a real display. Install the Dash ESC package on the main ESC too if the display package needs it.

The page shows the picture and has the buttons, which can be held. **Double** presses a button twice and **Long** presses it for 1.3 seconds, which is a long press in the packages. **Open Window** moves all of it to a window of its own, so that it can be seen next to the code. The window stays open and works when another CAN device is selected, and shows that the display is off while VESC Tool is not connected. The number keys are the buttons there. Each display keeps its own code and settings.

Without the Dash ESC package on the ESC the display packages show the speed in kERPM, as they do not know the motor poles, the gearing and the wheel. With Dash ESC they show km/h or mph.

The display that runs a package needs 10 to 30 % of one processor core of a laptop, and up to about 75 % when its code is busy all the time. It needs nothing without code, or when VESC Tool is not connected to the Virtual VESC and the window of a display from the LispBM page is closed.

The bars show the processor load, the LispBM memory and the heap. Below them are the errors that were printed, and what would be a problem on the display. **Report in Terminal** prints more in the VESC Terminal, such as the load of each thread.

## Situations that are hard to get

The Sim page and the `sim` commands in the VESC Terminal change what the vehicle reports to the display:

| Command | Description |
| --- | --- |
| `sim force temp_motor 130` | Replace a value: `speed`, `current`, `current_in`, `duty`, `voltage`, `temp_fet`, `temp_motor`, `soc`, `lat`, `lon`, `altitude` or `accuracy`. `off` as the value ends it, and `sim force off` ends all of them. |
| `sim play ride.csv` | Replace them with a recorded log over and over, or with one of the example logs `city_ride`, `hill_climb` and `low_battery`. `sim play off` ends it. |
| `sim route ride.csv` | Drive along the positions of a log, or of one of the example logs, `city_ride` without it. The speed is the one of the ride, so the throttle and the scenario work. At the end it goes back the same way, or around again when the log is a round trip. |
| `sim gnss poor` | How good the position is: `good`, `poor` with jumps of up to 25 m and a high HDOP, or `off` for no signal. It is also in the window of the Dash35S, as the route is. |
| `sim set charge 8` | Charge with 8 A |
| `sim bms off` | A vehicle without BMS |
| `sim can off` | The CAN-bus is lost |
| `sim fault 5` | A fault code |

`sim help` lists all of them.

## Check

**Check** at a display runs its code in all these situations, at the same time and without changing what the display stores: every button in every way, no Dash ESC package, WiFi and BLE on, a CAN-bus that is lost, a display that starts before the ESC, a poor or lost GNSS signal, no BMS, a restart, charging, and values at their limits. It takes about a minute and shows a picture of the end of each one with what went wrong. It is not there on phones.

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
| `--simFiles folder` | Another folder as the memory card of the Dash35S, `/sdcard/`, e.g. with maps in `NAV`. See below. |
| `--loadQml file` | Load a page connected to the display, a QML file or the page of a `.vescpkg`. See below. |
| `--qmlWindowSize 400:800` | The size of that page |
| `--simData folder` | Keep the code, settings and EEPROM of all devices in a folder. Without it they start empty. |
| `--simNew` | Start with the settings of a new display, where WiFi and BLE take half of the memory |
| `--simCheck folder` | Do what **Check** does, and save the pictures and what was printed in the folder |
| `--simServer name` | Run until the action `quit`, and take actions from other calls with `--simTo` |
| `--simTo name` | Give the actions from `--simDo` to the simulation with that name, with the times from now, and print what it has printed since the last time |
| `--simSource` | Run the code as it is, not compiled to bytecode |
| `--tcpServer port` | Let another VESC Tool connect, see below |

The actions for `--simDo`:

| Action | Description |
| --- | --- |
| `press 3 0.2` | Press button 3 for 0.2 seconds. 0 to 3 are M, -, + and PWR. |
| `png file.png` | Save the picture, at full brightness |
| `gnss poor` | The same as `sim gnss`: `good`, `poor` or `off` |
| `gnss 59.33 18.07 15 90` | Set the position of the display instead of the one on the route. With a speed in m/s and a heading in degrees it moves on from there. `gnss good` goes back to the route. |
| `load file` | Replace the code, a LispBM file with its imports or a `.vescpkg` |
| `lisp (+ 1 2)` | Run an expression on the display, as in the REPL |
| `sim button 0 double` | A terminal command of the simulation, here two presses of button 0. `help` in the VESC Terminal lists them. |
| `qmlpng file.png` | Save a picture of the page from `--loadQml` |
| `qml button.clicked()` | Run JavaScript in the page and print the result. It can use the ids, properties and functions of the page. |
| `report` | Print the report |
| `reset` | Forget the highest values and the problems, e.g. to leave out the start |
| `quit` | Stop |

The exit code is 0 when all went well, 1 when it could not run, and 2 when there was a problem: an error was printed, the code is too slow, or it uses too much memory.

### One step at a time

`--simServer` keeps a display running between the calls, so that a program such as a coding agent can look at a picture before it decides what to do next:

```
vesc_tool --simDash 35b --simLisp main.lisp --simServer ui &
vesc_tool --simTo ui --simDo "0:press 1 0.2" --simDo "0.5:png page2.png"
vesc_tool --simTo ui --simDo "0:load main.lisp" --simDo "3:png new.png"
vesc_tool --simTo ui --simDo "0:quit"
```

### Before a package is released

```
vesc_tool --simDash 35b --simLisp dash35b.vescpkg --simCheck check
```

The exit code is 2 when there was a problem in one of the situations. The text file of each situation in the folder has the command that repeats it and what was printed.

## Files and maps

```
vesc_tool --simDash 35s --simFiles sdcard --simLisp dash35s.vescpkg --simTime 20 --simDo "0:gnss 59.33 18.07 15 90" --simDo "15:png map.png"
```

The `f-` functions, the maps and the file commands of VESC Tool work on the folder, and change the files in it. Use a copy when that matters. Code cannot leave the folder, also not with links in it. The maps are drawn by the code of the firmware. Without `--simFiles` the memory card is empty, or the one in the folder from `--simData`.

## The page of a package

```
vesc_tool --simDash 35s --simFiles sdcard --simLisp dash35s.vescpkg --loadQml dash35s.vescpkg --qmlWindowSize 500:900 --simTime 10 --simDo "8:qmlpng page.png" --simDo "9:qml listMaps()"
```

This runs the code on the display and loads the page of the package connected to it, as in VESC Tool. No graphical desktop is needed. Errors in the page count as problems for the exit code. The settings of VESC Tool are not read or changed.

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
- **Speed:** estimated. The instructions are counted, but how long the flash and the external memory take and what the other tasks of the firmware need are assumptions. On the Dash35S the 3D examples run at nearly the same speed as on a real one. On the Dash35B, which has the same chip as the Dash16, a 3D example had 11 images per second in the simulator and 8.5 on a real one with WiFi running, and the ratio between compiled and interpreted code was the same. So leave some margin when the code is close to the limit, also because WiFi and BLE are not simulated. `calibrate.lisp` measures the speed of a display and of the simulator, so that they can be compared.
- **Buttons:** a press lasts as long on the display as the hand made it, also when this computer is slower than the display. A press of about a second lasts slightly longer, so that it counts as a long press. It is not lost between two reads of the code, which can happen on a real display when it is shorter than about 0.1 seconds.
- **Values from CAN:** each ESC sends the status messages that are selected in its App Settings, at their rate. The `canget-` functions give 0 for what is not sent, and keep the last value when the CAN-bus is lost. The simulated ESCs send messages 1 to 4, as after the setup wizard. `canget-vin` needs message 5, and the report has a note when code uses a value that no ESC sends. The Dash ESC package sends its values by itself.
- **Speed and distance of an ESC:** `canget-speed` and `canget-dist` give the ERPM and the tachometer value on a display, as in its firmware, and not m/s and meters. The report has a note when code uses them.
- **Logs:** only on the memory card of the Dash35S, with `-2` as the CAN ID. Logs on other devices and in VESC Tool are not recorded.
- **Files:** about as fast as assumed for the memory card, which is not measured. Names with different case are different files when they are so on this computer, but not on the display. `(f-rm "")` is refused, on the display it erases everything.
- **GNSS:** the Dash35S has the position of the vehicle, with the time of this computer. The other displays have no receiver, and only get the positions of a log that is played and those from `gnss`.
- **Backlight, CAN-bus, EEPROM and flash** work as on the display. An image from `image-save` starts after a reboot.
- **Not simulated:** WiFi, BLE and TCP functions, sleep modes and native libraries. These functions return nil, and the report has a note with their names.
- The colors are those that the code sends, a real display looks a bit different.

## For developers

- `rv32.cpp`: the processor. `dashsim.cpp`: the display around it, with the assumed times at the top. `dashcli.cpp`: the command line. `dashcheck.cpp`: the check, which starts VESC Tool with the command line for each situation.
- `dash_c3.bin` and `dash_s31.bin`: the program that runs on the simulated chips. They have to be built again when LispBM is updated: `dashsim/guest/build.sh ../vesc_express`, which needs the compiler of ESP-IDF 6 and takes about 10 seconds. The files and maps of the Dash35S use the code in that checkout, so build them again when it changes too. VESC Tool itself builds without it.
- `test.sh`: tests with the command line, takes about 50 seconds: `dashsim/test.sh build/lin/vesc_tool_<version>`.
