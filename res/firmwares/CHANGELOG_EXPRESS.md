### 8.00
#### Beta, release TBD
* Added this changelog. It starts with what is new since 7.00. From now on the version follows that of the firmware for motor controllers and VESC Tool.
* LispBM:
	* Bytecode VM: VESC Tool compiles scripts to bytecode before the upload. Compiled functions ran 13 to 52 times faster than interpreted ones in the speed test. Code that mostly calls built-in functions, such as drawing, gains less. Code that is not compiled runs as before. See https://github.com/vedderb/vesc_express/pull/180
	* Native libraries can be loaded, as on the motor controllers. See https://github.com/vedderb/vesc_express/pull/107 and https://github.com/vedderb/vesc_express/pull/111
	* Packages can have their own configuration pages in VESC Tool.
	* BLE: scripts can connect to other devices with the ble-client extensions, also while VESC Tool is connected, and be a HID device such as a gamepad.
	* Maps and navigation with the nav extensions, and a tool that makes the maps.
	* Several UARTs at the same time with uart-select.
	* pkt-enc and pkt-dec for VESC packets.
	* f-write and uart-write can write a part of an array, with an offset and a length.
	* task-wdt-enable and task-wdt-disable: a script can let the watchdog restart the device when it hangs.
	* More LED strips at the same time with the rgbled extensions.
* New chips: ESP32, ESP32-P4 and ESP32-S31.
* New hardware: Dash35S, VBMS-INF-MAS, VBMS-INF-SAT, JFBMS32, rESCue Mini, LilyGO T-Watch S3 Plus, Seeed Studio XIAO ESP32-C3 and S31 TwinCAN.
* New display drivers: ST7701 and JD9165.
* New touch drivers: AXS5106L and FT6x36, and support for several fingers.
* Display drivers, SPI and software SPI work with pin 32 and up.
* VESC Tool can show the files on the memory card with the free space. Uploads continue after a lost reply, and a full card gives an error.
* The CAN analyzer of VESC Tool shows the CAN frames that the VESC Express receives.
* hw_status shows where each core was at the last crash, and how many CAN frames were lost.
* Faster BLE connection, and shorter stalls over WiFi when BLE is enabled.
* Shorter startup time.
* Boards with 4 MB flash are built for size, which frees more than 100 kB.
* Moved to ESP-IDF 6.1.1, and from Bluedroid to NimBLE for BLE.
* Bug fix where CAN did not recover after bus-off, and where errors on the bus could freeze the CPU.
* Bug fix where replies were sent back and forth on CAN without end. See https://github.com/vedderb/vesc_express/pull/178
* Bug fix where sending with ESP-NOW could stop until a restart. See https://github.com/vedderb/vesc_express/pull/175
* Bug fix where WiFi scans never returned.
* Bug fix where sleep-deep and sleep-light did not work for more than 71 minutes.
* Bug fix where LED strips flickered.
* Bug fix where streaming code hung when the script stopped reading.
* Bug fix where send-data with more than 511 bytes overwrote other memory. It gives an error now.
* recv-data, can-recv-sid, can-recv-eid and esp-now-recv give an error for wrong arguments instead of waiting.
