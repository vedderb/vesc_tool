### 8.00
#### Beta, release TBD
* Redesigned mobile UI with new card, sheet, input and menu styles. Sheets can be closed by dragging them down.
* New mobile start page with a device summary card and shortcuts to common tasks.
* Restyled mobile gauges with metal rims and lit needles, plus a battery gauge on the dashboard.
* Ride display as a Live Activity on iOS and a notification on Android, with speed, distance, battery, range, ride time and a logging button. On Android 16 it shows as a Live Update.
* The ride display starts on connect and can be turned off in the settings.
* Mobile connect screen shows BLE signal strength and the last connected device. Any device type can be marked as preferred.
* Track unwritten config changes in the mobile UI, including custom configs, with a change count, review, revert and undo.
* Changed parameters are highlighted in VESC Tool parameter tables, with the value on the VESC as tooltip and revert in the right-click menu. Tabs, the page list and the write buttons mark unwritten changes.
* Reminder about unwritten changes when leaving a configuration page or disconnecting.
* The desktop tool lists unwritten changes and offers to write them before disconnecting, switching CAN device or closing.
* Mobile UI highlights the config backup before a firmware update and offers to restore it when the VESC reconnects after the update.
* Parameter search in the mobile UI covering parameters, pages and tools.
* Compact parameter rows on mobile configuration pages, with a group side list on tablets and in landscape.
* Status pill in the mobile UI showing connection state, device and live values. Tapping it shows connection details, copy diagnostics and the fault log.
* Message log in the mobile menu.
* Restyled motor detection and setup wizards in the mobile UI, with step headers and hints.
* IMU calibration in the mobile UI with live diagrams, and motor detection results with a hall sensor plot.
* Tablet layouts and landscape fixes in the mobile UI. On landscape tablets the CAN device list docks beside the page.
* Touchpad and mouse wheel switch pages in the mobile UI and on the welcome page.
* Mobile log viewer shows the map on iOS, with a direction arrow at the current position.
* Mobile log viewer shows faults on the graphs and map, with a side by side layout on tablets.
* Value picker with groups and search, units and Trip GNSS in the mobile log viewer.
* Log viewer tab on the VESC Tool welcome page.
* Fault codes show a short description in the mobile connection sheet, messages and terminal.
* Log lists in the mobile UI can be searched, show the distance of each log and sort by date, distance or size in either direction.
* Clearer RT logging card in the mobile UI.
* Fixed the RT log folder on iOS and ask for location permission before logging with position.
* Mobile terminal and LispBM REPL keep a command history, and the terminal colors fault codes.
* Redesigned BMS page with temperature bars, humidity, energy totals and SOH, also used in VESC Tool.
* BMS summary on the mobile start page when there is no motor controller.
* BMS tab in the mobile UI only shows while a BMS reports cell voltages.
* Restyled package store in the mobile UI.
* Mobile UI keeps the selected page when switching device.
* Redesigned PPM and ADC mapping in the mobile UI with a live input bar, the captured range and the mapped output.
* IMU view in VESC Tool and the mobile UI uses a 3D model of a paper plane.
* Virtual VESC to try VESC Tool without hardware. It simulates a full vehicle with CAN devices, BMS and LispBM, adjustable on a Sim page. Connect to it from the Virtual VESC tab of the Connection page, or with Connect Virtual VESC in the menu of the mobile connect screen.
* Device Files, in the Tools menu and on the mobile start page, shows the files on the memory card of the connected device. Files can be uploaded, also with drag and drop on the desktop, and many files and folders can be downloaded as one ZIP file. The free space is shown when the firmware supports it. Clean Up Logs finds the logs without movement and suggests to delete those shorter than a minute.
* Simulated Dash35B, Dash35S and Dash16 in the Virtual VESC, which run their packages without changes, with the buttons and the picture on the Sim page or in a window. They have the memory of the real displays and about their speed, and tell when code uses too much memory or is too slow. With the arrow at the Upload button of the LispBM page the open file runs on one of them with one click, also without a connection, and the REPL is for that display then. When nothing else is connected the display is in the list of CAN devices, and packages can be installed on it. With --simDash they run on the command line, to develop and test packages without a display and also with the page of a package. Check runs the code in all situations that a display meets, such as a lost CAN-bus, no BMS and every button. The vehicle drives along the route of a log with the speed that the throttle gives, for maps and the GNSS speed, and the GNSS signal can be poor or lost. The Tools menu opens them with the package that they have, and the folder with what the simulated devices store: packages, EEPROM, flash, configuration, and the memory cards with files, maps and logs. The code on the Express and the Dash35S can use the files on theirs, and they have example logs for LogView and Log Analysis.
* Sim page: values such as temperature, speed and state of charge can be forced, the battery can be charged, and logs can be played back as if the vehicle did the ride.
* The Lisp Assistant writes code for the Dash35B, Dash35S and Dash16, and tries it on the simulated display. The documentation has a guide and a starter for a user interface.
* More reliable config reads and writes when switching CAN devices.
* Markdown text supports tables and LispBM highlighting in code blocks.
* LispBM autocompletion shows the documentation of VESC and VESC Express extensions next to the list, and the highlighter knows all documented names.
* LispBM documentation window with links between documents, back and forward, a searchable outline, pinning and a toolbar button for the symbol at the cursor.
* Changelog of the VESC Express in the Help menu and on the firmware page when one is connected.
* Update Documentation in the Help menu downloads the newest pages, examples, LispBM reference, glossary and FAQ. All of them are also built in, and nothing is downloaded before that.
* The examples of the LispBM and QML pages are in folders, also in the mobile version. New examples for Bluetooth, such as driving a vehicle with two motors with an Xbox controller.
* LispBM editor: go to definition with F2 or Ctrl+click, also into the other files of the program, back and forward with Alt+Left/Right, documentation for the symbol at the cursor with F1, rename with Shift+F2 and highlighting of all occurrences of the symbol at the cursor.
* LispBM autocompletion includes definitions from the file and the other files of the program, with the comments above them as documentation. Local vars are only offered and found with F2 where they are in scope.
* LispBM auto-indentation (Ctrl+I) ignores brackets in strings, comments and character literals, is a single undo step and is much faster.
* LispBM auto-brackets only insert the closing bracket when it is missing.
* LispBM highlighting and bracket matching handle escaped quotes, multi-line strings and character literals.
* Much faster script editor in large files when opening, typing and scrolling, and faster opening of large documentation.
* C code blocks in LispBM files between @VESC_C_BEGIN and @VESC_C_END, translated to LispBM on upload and stream. Supports functions, scalar types with C arithmetic, arrays, pointer parameters, switch and preprocessor conditionals, and calls to VESC extensions and LispBM functions.
* C blocks get C highlighting and comments in the editor, a hover popup with the generated LispBM and underlined errors. C code can also be pasted as LispBM from the right-click menu.
* The help of the LispBM page is a part of the documentation, with pages about the editor and its keyboard commands, the simulation, the check, bytecode and C blocks. New C block examples.
* LispBM editor: a run button and Ctrl + Enter run the expression, function or selection at the cursor in a simulation, without a device. With Simulate checked the REPL uses the simulation too.
* LispBM editor: mistakes are underlined while typing, such as functions that do not exist or that the connected device does not have, missing arguments and code that never runs. A file is checked together with the files that it imports and the scripts that import it, and a comment such as ; @hw Express, ; @hw ESC Express or ; @hw ../conf/hw_conf.c tells what it runs on.
* LispBM page: the REPL suggests symbols and shows their documentation as the editor does, with what the open file defines.
* LispBM page: the check button lists the mistakes and warnings in all files of a program, and shows the bytecode of its functions.
* The check, the documentation and the completion of the LispBM editor work in other editors, such as VS Code and Neovim. They start vesc_tool --lispServer, or connect to the port that can be turned on in the preferences.
* The command line options --lispCheck, --lispDoc and --lispRun check the files of a LispBM program, print the documentation of functions and run code in a simulation.
* LispBM editor: code that was not saved can be opened again after VESC Tool crashed or was killed.
* Exit in the File menu asks about scripts that are not saved, as closing the window does.
* Fixed that scripts with Windows line endings always counted as not saved.
* Lisp Assistant next to the LispBM editor, which writes, changes and explains code with a language model. The code is checked and tried in a simulation, and the model is asked to fix what is found.
* Language models for the Lisp Assistant and the help panel can be downloaded and run on the computer, also without internet, or used from a server. They are set up in the preferences, only in the desktop version.
* The spelling of comments in the LispBM and QML editors and of the package description is checked with a dictionary, and with a language model the grammar too. What was typed is checked after a short pause, and Check Spelling in the right-click menu checks everything. Suggestions are underlined, the message in the corner goes from one to the next, and nothing is changed by itself.
* Check Program has a tab with the spelling suggestions of all files of the program.
* Help panel on the right side instead of help popups, with back and forward, documentation about faults, encoders, the VESC Labs controllers, the CAN-bus and the Data Analysis pages, a glossary and the VESC Labs FAQ, proposed below related help texts and available offline.
* The help panel can show a list of what is in the glossary, the LispBM reference and the other pages, with a filter, for moving between terms, functions and headings. The line between the list and the text can be dragged.
* Pictures in the documentation, such as the bytes of the CAN messages, and in the help texts of some settings.
* The search of the help panel covers the documentation, glossary, FAQ, help texts of the settings, fault codes and the changes of each version in the changelogs, with the best results first, and also finds words with typos. With a language model it also answers questions, about the page that is open too, and follow-up questions, with links to the parts of the help that the answer is from. When the log of the language model is on, an answer that did not help can be marked.
* Everything in the help panel has a Feedback button for writing down what is wrong or missing and what it should say, also without a language model. The first page and the search have I Cannot Find It instead, for what is not in the help and for feature requests. The feedback and the help questions in the log can be exported as text, to improve the documentation. The window for feedback has a link to the form on vesc-project.com, which sends it to us.
* Cleaner markdown styling of inline code, code blocks, tables, quotes and GitHub-style callouts.
* Only scan CAN once per connection in the mobile UI.
* Fixed the Roboto Bold font not loading.
* Fixed the BLE scan on Windows listing every device instead of only VESC devices.
* Added filter box to package store.
* Poll manager for more stable communication while polling.
* Improved motor and app config write reliability.
* Less UI reloads when working with old firmware.
* Config caching to reduce the probability of accidentally writing the default config.
* Validate Qml cache on connect and update if needed, see https://github.com/vedderb/vesc_tool/pull/475
* Support more ESP32 targets, see https://github.com/vedderb/vesc_tool/pull/477
* Moved to Qt 6.12.
* Added option to show firmware for all hardware version.
* Support for UI scale less than 1.
* Added Log Viewer to mobile UI.
* Package install progress display and cancel support.
* New look for VESC Tool on the desktop in dark and light, with a compact mode for small screens.
* Search in the sidebar (Ctrl+K) that finds parameters, pages, tabs, actions and help texts.
* Board setup window that updates, configures and checks a board.
* Right-click menu on plots.
* DBC viewer and editor on the CAN Tools page with frame layout, live values, sending of frames, generated LispBM code and PDF export. DBC files can be dropped on the window.
* CAN analyzer lists the frames on the bus by ID with count, rate and the bytes that change, and decodes them live with the open DBC file.
* CAN analyzer plots decoded signals, saves and opens candump logs and can show only the frames with new changes. The DBC editor shows the bits that change, and free bits can be marked to add a signal with them.
* CAN analyzer asks a VESC Express for the frames that it receives, which needs VESC Express firmware that forwards them.
* Modern layout for the RT data dashboard as an alternative to the classic one, with a wide version for tablets and desktop.
* Reconnect after a lost BLE connection for a time set in the settings, up to 60 minutes. The ride display and the RT log carry on after the reconnect.
* Faster BLE transfers with larger writes when the MTU allows it. On Android the connection priority is raised during transfers, with an option to keep it raised.
* Faster QML loading on connect and when switching CAN device.
* Mobile FOC detection shows Lq - Ld and the encoder result, and applies the encoder settings.
* The encoder detection says which fault stopped it, with firmware 8.00.
* IMU detection and direction setup work across firmware versions.
* Fixed profiles being sent to the VESC Express instead of the motor controller.
* Fixed LispBM upload in the mobile UI not erasing the old code first.
* The preferences have a list of sections in place of tabs, with the language model, the logs and the cached files among them.
* One download has the firmware of all versions and VESC Express, with 40 MB instead of 850 MB. An older version is unpacked when it is chosen.
* Firmware, configurations and packages are downloaded over HTTPS from vesc-project.com.
* Cached files manager in the preferences and the mobile settings, listing downloaded firmware, configurations, packages, documentation and device caches with size and date. Deleting them reloads what was loaded from them.
* Images that are next to a package description are stored in the package, so that they work without internet.
* Sampled Data: the frequency axes use the rate that the samples were taken with.
* Motor Analysis: fixed the gearing losses with several motors and when braking.
* Log Analysis: the folder for local logs is made when it is missing.
* A failed download of firmware, configurations or packages keeps the files from before.
* The configuration of firmware with other parameters than this VESC Tool has for its version, such as a test version, can be read and written. The parameters are found by the signature that the firmware sends, or downloaded when needed and kept for later.
* Sampled Data does not ask for its package on firmware 8.00 that takes the samples itself.
* Android: HTTPS works, with OpenSSL in the app.
* The AppImage for Linux has OpenSSL and the X11 libraries that Qt needs, so that they do not have to be installed.
* VESC Tool can be built without everything for language models with CONFIG += no_llm.
* Added the command line option --installPackageArchive to test a locally built package archive, and a Refresh button on the VESC Packages page that loads it without a restart.
* VESC Packages are built in, so that they are there without downloading the archive first.
* The QML UI of a package can be a folder with several files and images, with main.qml as the UI. It can use the widgets of VESC Tool with import Vedder.vesc.widgets 1.0, and only sees what it imports. Such packages need VESC Tool 8.00. Packages with one file work as before. See https://github.com/vedderb/vesc_tool/pull/542

---

### 7.00
#### 2026-05-15
* Firmwares are no longer included. They are now downloaded on demand.
* Drag and drop support of files from system.
* Added loganalysis source tab for local LBM logs and save them automatically when stopping the log.
* Added LispBM-page to mobile UI.
* Improved keyboard behavior on Android.
* Improved log analysis page thanks to https://github.com/vedderb/vesc_tool/pull/460

---

### 6.06
#### Released 2025-08-19
* Auto-save UI-state on regular intervals.
* Movable LispBM tabs and better tab behavior in general.
* Detect file system changes in script editor.
* Duplicate line shortcut in script editor.
* Use temperature convention on BMS page.
* Show Min, Max and Diff voltage on BMS page.
* Support building VESC Packages from QML description file.
* Filter package store based on rules from QML description.
* Added option to reduce LispBM file size by removing comments, spaces and imports.
* Disable motor commands after using the stop button or ESC key for 5 seconds (configurable in preferences).
* Show dialog with package description in mobile UI when installing from file.
* Better scrolling behavior in LispBM and QML console.

---

### 6.05
#### Released 2024-08-19
* Scripting-setting to select whether to upload the editor content or file content.
* Autocompletion and bracket matching completion improvements.
* Support for selecting multiple files when saving and deleting files from the log browser.
* Removed firmware and package tabs and replaced them with buttons.
* Shorter fault stop time for esk8 and balance in FOC wizard.
* Sanity-check motor parameters on write.
* Log analysis graph and table alignment fix.
* Disable BMS limits on balance vehicles in wizard.
* Ctrl+R to run selected code block LBM in repl.
* Script editor search improvements.
* Check if there are unsaved scripts before closing.
* Better lisp code read import handling.
* Added filter-box to example and recent lists in script editors.
* Limit output size in vesc and lbm terminal to prevent problems when printing too much.
* Use all 3 measured currents in sampled data instead of calculating one.
* Added support for loading sampled data CSV files.
* Always remove trailing whitespaces on save in CodeEditor.
* Comment block fix on windows and general improvements.
* Added custom config and QML cache for faster connecting and CAN device switching.
* Added option to reconnect to last CAN-device on connect.

---

### 6.02
#### Released 2023-03-12
* Improved experiment plot.
* Updated PPM and ADC mapping widgets.
* Better compatibility with old firmwares.
* LispBM
	* More examples
	* Rearranged UI
	* Added experiment plot
* Mobile custom package install support.
* Old firmware download RAM usage fix.
* Config backup/restore improvements.
* Automatically reload UI after installing and uninstalling packages.
* Automatically scan mobile CAN-list if empty.
* Changelogs updated and changed to markdown.
* Pixmap caching for faster start and config reload.
* Firmware archive added in mobile VESC Tool.
* Added display tool.
* QML upload bug fixes.

---

### 6.00
#### Released 2022-12-08
* Added support for compressed firmware upload.
* Reduce CPU usage by only plotting RT data when the plot is visible.
* Lisp scripting editor and integration.
	* Autocompletion.
	* Syntax highlighting.
	* Real-time binding, CPU and memory monitors.
	* Console for printing
	* Examples
* Added custom load code support to motor comparison tool.
* Added support for bitfield parameters.
* Added VESC UDP broadcast listener.
* Added VESC package creation and loading support.
* Added VESC package store. See https://github.com/vedderb/vesc_pkg
* Added TCP bridge.
* Custom config backup and restore.
* Connect screen on welcome page.
* Attempt at BLE-support on windows.
* Save and load support of configs on mobile.
* Custom config pages on mobile.
* Wizard and multisettings improvements when connected over CAN.

---

### 3.01
#### Released 2022-01-16
* Fixed simultaneous CAN FW upload when other devices (such as BMS) are on the CAN-bus.
* Fixed configuration backup and restore over CAN-bus.
* Added test version information to about dialog.
* Added scripting page
	* Syntax highlighting.
	* Recent files.
	* Example files.
	* Auto-completion tree.
	* Run in widget, window or full screen.
	* Debug print output.
	* Toggle line comment.
	* Auto-indentation of line or block.
	* Search, highlight and replace text.
* Only capture esc key for stopping the motor when connected.
* Fixed FOC detect all no can when connected over CAN.
* Increased motor and mosfet temperature limit editor range.
* Mobile RT display update. See: https://github.com/vedderb/vesc_tool/pull/115
* Added FOC wizard, setup data and profiles from mobile UI to desktop UI.
* Added usage page to FOC wizard.
* Added servo output control slider.
* Added support for loading custom UI from firmware.
* Dark theme.
* Mobile UI refactoring.
* Configurable data polling rates.
* Better DPI scaling.
* Configurable plot line thickness.
* Mobile:
	* New CAN forwarding bar.
	* Setting to disable screen rotation.
	* New RT Data page and gauges.
	* Statistics page.
* Upload bootloader before firmware if firmware has bootloader erase support.
* Added motor comparison tool.

---

### 3.00
#### Released 2021-01-11
* Focus for this release: External hardware and BMS support.
	* Added hw type setting.
	* Hide VESC settings when connected to other hardware.
	* Added BMS commands
* Other updates
	* Only allow uploading firmware to all VESCs when they have the same hardware version.
	* Added UDP server and client.
	* Added NRF52 UICR read and write support to SWDPROG page.
	* Realtime IMU and balance data. See: https://github.com/vedderb/vesc_tool/pull/91
	* Made CAN list resizeable.
	* Made FOC detection result dialog scrollable.
	* Added gamepad control support.
	* Use QStandardPaths::AppDataLocation for OSM tile cache.
	* Added more custom firmare paths to SWDPROG to easily switch between firmware files.

---

### 2.06
#### Released ?
* Prevent repeated test version notification dialogs.
* Made IMU calibration more compact to decrease the minimum horizontal size.

---

### 2.05
#### Released 2020-04-27
* FW 5.01 support:
	* Fixed PPM bug in previous release.

---

### 2.04
#### Released 2020-04-27
* FW 5.0 support:
	* Dual motor support, for e.g. unity.
* Added NRF pair to VESC Remote page.
* Added detect all without CAN button.
* Updated observer gain calculation.
* Added support for FW test build flag.
* Added unity firmwares.
* Added stormcore firmwares.
* Removed some uncommon firmwares.
* Disable LZO FW compression if 3 consecutive chunks fail.
* Added CAN-list with connected VESCs.
* Filter pages based on selected motor and app.
* Log setup values in desktop VESC Tool too.
* Added IMU orientation calibration widget.

---

### 2.03
#### Released ?
* App balance updates. See https://github.com/vedderb/bldc/pull/138.
* Changed back FOC time constant.
* Added test version warning.
* Remind user to switch on the location service on android 10 if BLE scan fails.
* Updated to Qt 5.12.7 for the android build.
* Start linux version without openssl on version mismatch.

---

### 2.02
#### Released ?
* Better autoconnect.
* Increased maximum file size for SWD prog.

---

### 2.01
#### Released ?
* Upadted NRF52 firmware to support NRF remotes at the same time as VESC Tool is connected.
* Fixed swdprog bootloader paths.
* Added option to remove experiment plot line.
* Disconnect port after firmware upload.
* Support for FW 4.00, which has HFI support.
* Try regular FW chunk write if LZO write fails.
* Use 4 ms current controller time constant by default.
* Added TCP server to desktop VESC Tool.
* Added CAN analyzer page.

---

### 2.00
#### Released ?
* Focus for this release: increase backwards compatibility with old firmwares.
	* Include XML files for old firmwares. Currently 3.60	* 3.66, but more will be added.
	* Store grouping information in XML files to allow changing the GUI dynamically based on firmware version.
	* Support for more commands in limited mode.
	* Support for reading and writing motor and app configuration in limited mode.
	* Updated _all_ configuration pages to use the grouping information, and to dynamically reload when the configuration changes.
	* Keep a record of known issues with old firmwares, and warn if a problematic firmware is in use.
	* Support for making/restoring backups of the motor and app configurations of all VESCs on the CAN Bus.
* Other updates
	* Store XML configurations with predefined parameter order instead of randomly.
	* Use OSM tile server by default as the higher resolution one is quite slow.
	* Added support for VESC 100/250.
	* Clear arrays in settings before writing to them.
	* Sync settings at end of write.
	* Fixed temperature plot visibility boxes.
	* Made yAxis2 visible on FOC RT data.
	* Better tooltip on keyboard control button.
	* Show message when configuration verification fails.

---

### 1.29
#### Released ?
* Replaced miniLZO with lzokay to resolve crash on Android, and to get a bit better compression ratio.

---

### 1.28
#### Released 2019-12-22
* FW 3.65:
	* Added support for PTC motor thermistors (such as the KTY84).
	* APP_PPM sleep fix. Should solve CAN issues.

---

### 1.27
#### Released ?
* Added option to truncate history in experiment plot.
* Disable optimization for LZO on android to prevent crash during FW update on 32-bit devices.
* Added HW60_MK3 FW.
* New wand firmware.

---

### 1.26
#### Released ?
* Log analysis:
	* Added ability to filter out outliers from map plot.
	* Added file browser tab.
* Renamed 75/300 bootloader so that it also matches with the R2.
* Added FW upload compression support for faster firmware uploads.
* Added clear data button to experiment plot.
* Added support for TS5700N8501 encoder.
* Better observer gain calculation.
* Disconnect BLE in destructor.

---

### 1.25
#### Released ?
* Renamed Nunchuk to VESC Remote.
* Log analysis:
	* Improved tile caching.
	* Option to not autozoom map when zooming data.
	* Only update ENU reference when loading data.
* Use statically linked openssl on linux build.

---

### 1.24
#### Released ?
* Log:
	* Fixed midnight bug.
	* Improved spanslider behavior.
	* Implemented scroll-to-zoom.
	* Improved performance when analyzing large logs.
	* Remember vertical line position.

---

### 1.23
#### Released ?
* Added more data to log analysis:
	* GNSS Accuracy.
	* Values for first VESC on CAN-bus.
	* Latitude and longitude.
	* GNSS vertical speed and accuracy.
	* Number of VESCs.

---

### 1.22
#### Released ?
* Use foregroud service to keep GNSS alive during logging.
* Always use wake lock during logging.

---

### 1.21
#### Released ?
* Only hide GUI when the application enters the hidden state.
* Opengl ES2 for static linux build.

---

### 1.20
#### Released 2019-09-27
* Added TCP server to mobile version.
* Remember log files location.
* Added comperhensive log analysis page.
* Added GNSS data to RT log.
* Added setup data to RT log.
* Added IMU data to RT log.
* Use imperial units in profiles as well when selected.
* Allow running in background.
* Added wake lock when VESC is connected on Android.
* Added flash verification option to SWD programming.
* Added IMU 3D view to desktop version.
* Fixed FW upload button flickering bug.
* EUC app support.
* FW 3.62 support:
	* EUC app.
	* Fixed NRF remote reverse bug.
	* Added COMM_BM_MEM_READ.
* New Wand firmware:
	* Possible freeze fix.
	* Added joystick error detection.
	* Switch between imperial and metric by holding both buttons.

---

### 1.19
#### Released 2019-09-09
* Display prefix and suffix correctly in mobile app.
* FW 3.61 support:
	* Added PPM_CTRL_TYPE_CURRENT_SMART_REV mode.

---

### 1.18
#### Released 2019-09-08
* Native CAN-bus fixes.
* Don't build with can-bus support in static mode as it breaks the linux serial port.
* FW 3.60 support:
	* Fixed IMU9x50 bug.
	* Unrigester ICM20948 terminal callbacks when unused.
	* Added experiment plot functions.
	* Added D and Q axis voltage to RT data.
	* Added smart reverse function to nunchuk app.
* Added experiment plots to RT data page.
* D and Q axis voltage in FOC RT plot.
* Updated wand firmware.
* More debug information from input reset CAN function.

---

### 1.17
#### Released 2019-09-03
* FOC wizard motor pole setting now only allows multiples of two.
* Native CAN-bus support.
* Added support for multiple SWD interfaces.
* FW 3.59 support.
* Added wand firmware and NRF52840 firmware for VESC HD.
* Added header to RT CSV log.
* Added VESC HD and UAVC Omega firmwares.
* Added NRF quick pair button.
* Support as many commands as possible in limited mode. This will make the app quite useful even if the FW is out of date.
* Ble improvements for NRF52 firmwares.
* Do not disconnect after bootloader update and show different message.
* Added IMU page with many IMU settings and live plots to adjust them.

---

### 1.16
#### Released ?
* Added support to export sampled data as CSV.
* Added erase only button to SWD prog.

---

### 1.15
#### Released ?
* Keep screen on setting on android.
* Added support for imperial units.
* Added battery current warning.

---

### 1.14
#### Released 2019-07-01
* FW 3.58 support:
	* Set motor to FOC mode after successful FOC detection instead of the default type for the hardware.
	* APP_ADC: Do not send brake command over CAN if config.multi_esc is not set.
	* APP_PPM: Make pulses invalid if they are above 150 % instead of 120 %.
	* APP_PPM: Introduced a new control mode that allows reverse with hysteria (@ackmaniac port).
* Moved to Qt 5.12 for the mobile version.
* Added arm64_v8a and x86 builds.
* Request file permission when opening log and fw files.
* Enable RT logging without having the RT data page active.
* Added help text about RT logging.
* Try to create RT logging path if it does not exist.

---

### 1.13
#### Released 2019-05-16
* FW 3.57 support:
	* Added CAN status message 5 with input voltage and tachometer data.
	* Fix github issue #94.
	* Use default F_SW for HW after autodetect FOC.

---

### 1.12
#### Released ?
* Fixed 16k_16m_rx11_tx9 NRF51 fw as well.

---

### 1.11
#### Released ?
* Added RT data logging to CSV file (desktop and mobile).
* Fixed 16K NRF51 firmware (again).

---

### 1.10
#### Released 2019-05-03
* FW 3.56 support.
	* Fixed current offset fault in BLDC mode.
	* Support for multiple IMUs and ICM-20948.
* Include working firmwares for 16K NRF51 modules.

---

### 1.09
#### Released 2019-04-26
* FW 3.55 support.
	* New ADC control mode.
	* Initial support for sin/cos encoders.
	* Nunchuk CC fixes.
	* PPM multi duty mode fix.
* Added more fault codes.

---

### 1.08
#### Released 2019-03-31
* FW 3.54 support.
* SWD programming support, using the VESC as a programmer.
	* Can be used to flash bricked VESCs from a working one.
	* Can be used to make a custom NRF5x module.
* Remember last custom firmware file path.

---

### 1.07
#### Released 2019-03-20
* FW 3.53 support.
* Updated parameters in default FOC detection.
* Added missing l_max_erpm_fbrake parameter.

---

### 1.06
#### Released 2019-03-10
* FW 3.52 support.
* Added setting to disable permanent UART.
* Added IMU page.
* Added 3D orientation visualization to mobile interface.

---

### 1.05
#### Released 2019-03-04
* Fixed bug with encoder detection command.
* FW 3.51 support.

---

### 1.04
#### Released ?
* Fixed crash when turning off BLE module while connected.

---

### 1.03
#### Released ?
* FW compatibility check on all devices on CAN-bus when performing simultaneous configurations.

---

### 1.02
#### Released 2019-03-01
* FW 3.50 support
* Signature in app and motor configuration.
* Generate parameter parser for firmware.
* Signature checks on configurations.

---

### 1.01
#### Released ?
* Save last connected port.
* Show UUID after pairing, and ask user to write it down.
* Clear version text on FW page when disconnected.

---

### 1.00
#### Released ?
* First build for VESC Tool on google play.
* Added direction setup to desktop version.
* Added direction setup to QML start tools.

---

### 0.99
#### Released 2019-02-18
* FW 3.48 support.
* Added (non-secure) BLE pairing support.
* Color adjustments.
* Highlight active profile.
* Several qml style improvements.

---

### 0.98
#### Released ?
* FW 3.47 support.
* Profiles based on current percentages.
* Removed input current from profiles.
* Made watt limit optional for profiles.

---

### 0.97
#### Released ?
* FW 3.46 support.
* CAN-bus scan support.
* New motor setup wizard.
* New QML connection page, with scroll and horizontal layout support.
* Horizontal screen support for motor cfg and app cfg.
* Invert direction setup tool.

---

### 0.96
#### Released ?
* Experiment page.
* Shorter FW Upload timeout.
* FW 3.44 support.
* FW 3.43 support.
* General Purpose Drive support.
* Setup info and profile support.
* Dark QML theme.
* Setup realtime data support.
* New style for gauges.
* Fixed bug in VByteArray.
* Some horizontal screen orientation support.
* Many QML changes and improvements in general.
* General purpose drive support.
* Added calc apply old settings button to FOC detection.

---

### 0.95
#### Released 2018-07-06
* FW 3.39: auxiliary output support.

---

### 0.94
#### Released ?
* Map detected BLE devices by address instead of by name to show multiple devices with the same name.

---

### 0.93
#### Released ?
* BLE device naming support.

---

### 0.92
#### Released 2018-04-22
* Added generic bootloader for all hardwares.
* FW 3.38 support.

---

### 0.91
#### Released 2018-03-24
* Mobile: Added controls dialog, which can be opened from drawer menu.
* FW 3.37 support.
* Current value ranges to 1000 A.

---

### 0.90
#### Released ?
* Mobile:
	* Added NRF pairing to mobile UI.
	* Added terminal page.
* FW 3.36 support: D term filter for position and speed controllers.

---

### 0.89
#### Released ?
* Added history to terminal text edit that can be accessed with the up and down arrows.
* Major mobile UI update:
	* MC configuration.
	* App configuration.
	* FOC parameter detection.
	* BLDC parameter detection.
	* FOC encoder detection.
	* FOC hall sensor detection.
	* PPM pulselength mapping.
	* ADC voltage mapping.
	* At this point the mobile UI should be able to do a full configuration.

---

### 0.88
#### Released ?
* Added Option in APP > NRF > Transmit Power for powering off the nRF module.
* Mobile: reload mc_config and app_config on fw rx change to rescale meters.

---

### 0.87
#### Released 2018-01-24
* RT plot time measurement improvement.
* First implementation of BLE support.
* Added poll command timeouts.
* Less frequent FW version and conf sampling.
* Better page list size calculation.
* Refactoring for accessing most backend functionality from QML.
* First implentation of mobile GUI preview, a lot of work left.
* Firmware display synchronization fix.
* FW 3.34 support.

---

### 0.86
#### Released 2017-11-08
* FW 3.33 support.
* Synchronized CAN FWD ID between connection pages.

---

### 0.85
#### Released 2017-11-08
* FW 3.32 support.
* Configurable CAN baud rate.

---

### 0.84
#### Released 2017-10-27
* FW 3.31 support.
* Input setup wizard improvements.

---

### 0.83
#### Released 2017-10-20
* Embedded fonts for consistency and static linking without fontconfig.
* Split PPM wizard page into two pages.
* Split ADC wizard page into two pages.
* Removed devicepixelratio support from QCustomPlot as it slows it down a lot.
* FW 3.30 support.
* Added firmware upload unplug power warning.

---

### 0.82
#### Released 2017-09-21
* Only show introduction if it has changed since the previous version.
* Proper fix for RT data time scale https://github.com/vedderb/vesc_tool/pull/5
* FW 3.29 support.

---

### 0.81
#### Released 2017-09-06
* Fixed RT data time scale.
* Individual throttle curves for acc and brake.
* Support for FW 3.28.

---

### 0.80
#### Released 2017-09-04
* Fixed C header export names (PPM_HYST).
* Fixed some typos.
* Added platinum version to build system.
* Increased maximum motor resistance in detection widget.
* Support for FW 3.27.

---

### 0.79
#### Released ?
* Made help dialogs for FOC and BLDC detect non-modal.
* Support for FW 3.26.

---

### 0.78
#### Released ?
* Added experimental bootloader upload support.
* Changed tab shape and fixed spelling mistake in additional motor info page.

---

### 0.77
#### Released ?
* Fixed bug in percentage display mode for floats that would cause rounding errors.
* Changed version check to assume a floating point number so that older online versions won't be considered as newer.
* Added support for FW 3.25 with ADC ramping and a new ADC control mode.

---

### 0.76
#### Released ?
* Changed default current controller gain calculation time constant.
* Support for FW 3.24

---

### 0.75
#### Released ?
* Improved UI scaling support for high DPI monitors.
* Realtime data text box fixes.
* FOC hall table read bug fix.
* Significantly improved observer gain calculation.
* Improved current controller gain calculation.
* QCustomPlot scale factor 1 for high-DPI monitors. This gives lower resolution, but plotting is much faster.

---

### 0.7
#### Released ?
* Check motor paramters after writing them and show dialog if they were truncated.
* FW 3.22 support.
* UI scaling support.
* New configuration page for VESC Tool.
* Updated wzards with scalable high resolution images.

---

### 0.6
#### Released ?
* Added firmware changelog to help menu.
* FW 3.20 support.
* ADC center throttle support.

---

### 0.5
#### Released ?
* FW 3.19 support.
* Sampled data is now transmitted in floating point with scaling done at the VESC.
* Updated setup wizard logos.

---

### 0.4
#### Released ?
* FW 3.18 support.
* Autoconnect support.
* Autoconnect buttons in welcome and connection page.
* Autoconnect function in wizards.
* Check for the latest VESC Tool version online.
* Poll serial port in addition to waiting for the readyRead signal since readyRead is not emitted recursively. This can be a problem when e.g. showing message boxes and data comes in.

---

### 0.3
#### Released ?
* FW 3.17 support.
* Automatic build support for different versions.
* VESC Project forum link in help menu.

---

### 0.2
#### Released ?
* First complete version of input setup wizard.
* Support for DRV configuration.
* Support for throttle curves.
* Bug fix in displaybar and displaybarpercentage which made them render incorrectly in scroll areas.

---

### 0.1
#### Released ?
* Added changelog.
* Created VTextBrowser for displaying rich text with more control.
	* Hyperlink support in help texts.
	* Correct cursor display.
* Image updates.
* Text updates and corrections.
* Updated welcome page.
