/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

// The Virtual VESC serves this page as the QML UI of its hardware. It uses the
// sim terminal command, so everything here can also be done from the terminal.

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.utility 1.0
import Vedder.vesc.virtualdisplay 1.0
import "qrc:/mobile"

Item {
    id: root
    anchors.fill: parent

    property string tabTitle: "Sim"
    property Commands mCommands: VescIf.commands()
    property var values: ({}) // Lines of sim get by name: name, value, unit, min, max, decimals

    function sim(cmd) {
        mCommands.sendTerminalCmd("sim " + cmd)
    }

    function filePath(url) {
        return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=.:))?/, ""))
    }

    function value(name, fallback) {
        return values[name] ? values[name][1] : fallback
    }

    Component.onCompleted: sim("get")
    onVisibleChanged: if (visible) sim("get")

    // Values change after every sim command, also from the terminal
    Timer {
        id: refreshTimer
        interval: 100
        onTriggered: sim("get")
    }

    Connections {
        target: mCommands

        function onPrintReceived(str) {
            if (str.startsWith("-> sim ") && !str.startsWith("-> sim get")) {
                refreshTimer.restart()
            }

            var t = str.trim().split(/\s+/)
            if ((t.length === 6 && !isNaN(t[1])) ||
                    (t.length === 2 && ["scenario", "throttle", "fault", "can", "bms", "play", "route", "gnss", "imu", "dash"].includes(t[0]))) {
                var v = Object.assign({}, values)
                v[t[0]] = t
                values = v
            }
        }
    }

    // Rows for the values of sim get, model: [name, label]. Not an inline
    // component, as the page is created from a string.
    Component {
        id: valueRow

        RowLayout {
            id: row
            property string name: modelData[0]
            property var line: root.values[name]
            property bool updating: false

            Layout.fillWidth: true
            visible: line !== undefined

            // The range is set first, the spin box clamps the value to it
            onLineChanged: {
                if (line) {
                    updating = true
                    box.decimals = Number(line[5])
                    box.realStepSize = Math.pow(10, -box.decimals)
                    box.realFrom = Number(line[3])
                    box.realTo = Number(line[4])
                    box.suffix = " " + line[2]
                    box.realValue = Number(line[1])
                    updating = false
                }
            }

            Text {
                Layout.fillWidth: true
                text: modelData[1]
                color: Utility.getAppHexColor("lightText")
                elide: Text.ElideRight
            }

            DoubleSpinBox {
                id: box
                Layout.preferredWidth: 190
                decimals: 0 // The text only updates with the value, so it is right for values that start at 0

                onRealValueChanged: {
                    if (row.line && !row.updating && realValue.toFixed(decimals) !== row.line[1]) {
                        root.sim("set " + row.name + " " + realValue.toFixed(decimals))
                    }
                }
            }
        }
    }

    // For the window of the display, which is not part of the page as it stays open without it
    VirtualDisplay {
        id: dash
        visible: false
    }

    // A Flickable rather than a ScrollView, which rounds the scroll position to whole pixels, so that scrolling
    // glides smoothly, and which does not scroll with a mouse drag on the desktop
    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: grid.height + 20
        clip: true
        ScrollBar.vertical: ScrollBar {
            // Only an indicator on phones, as from a ScrollView after a touch
            interactive: Qt.platform.os !== "ios" && Qt.platform.os !== "android"
        }

        GridLayout {
            id: grid
            x: 10
            width: scroll.width - 20
            columns: width > 700 ? 2 : 1
            columnSpacing: 16

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                Layout.preferredWidth: 1 // Equal columns

                SectionHeader { text: "Motor" }

                Text {
                    Layout.fillWidth: true
                    color: Utility.getAppHexColor("disabledText")
                    wrapMode: Text.WordWrap
                    text: "Detection measures these values, the motor configuration does not change."
                }

                Repeater {
                    model: [["motor_r", "Resistance"], ["motor_l", "Inductance"], ["motor_ld_lq", "Ld - Lq"],
                        ["motor_flux", "Flux linkage"], ["hall_offset", "Hall sensor offset"],
                        ["enc_offset", "Encoder offset"]]
                    delegate: valueRow
                }

                SectionHeader { text: "Ride" }

                RowLayout {
                    Text {
                        Layout.fillWidth: true
                        color: Utility.getAppHexColor("lightText")
                        text: "Scenario"
                    }

                    ComboBox {
                        Layout.preferredWidth: 190
                        property var names: ["cruise", "hill", "stopgo", "idle"]
                        model: ["Cruise", "Hill", "Stop and go", "Idle"]
                        property var line: root.values.scenario
                        onLineChanged: currentIndex = names.indexOf(line[1])
                        onActivated: root.sim("scenario " + names[currentIndex])
                    }
                }

                RowLayout {
                    Text {
                        color: Utility.getAppHexColor("lightText")
                        text: "Throttle"
                    }

                    Slider {
                        id: throttleSlider
                        Layout.fillWidth: true
                        enabled: !autoBox.checked
                        from: -1.0
                        to: 1.0
                        property var line: root.values.throttle
                        onLineChanged: value = Number(line[1]) || 0 // 0 when auto
                        onMoved: mCommands.sendTerminalCmd("sim throttle " + value.toFixed(2))
                    }

                    Switch {
                        id: autoBox
                        text: "Rider"
                        checked: true
                        property var line: root.values.throttle
                        onLineChanged: checked = line[1] === "auto"
                        onToggled: root.sim("throttle " + (checked ? "auto" : throttleSlider.value.toFixed(2)))
                    }
                }

                RowLayout {
                    Text {
                        Layout.fillWidth: true
                        color: Utility.getAppHexColor("lightText")
                        text: "Route"
                    }

                    ComboBox {
                        id: routeBox
                        Layout.preferredWidth: 190
                        property var names: ["city_ride", "hill_climb", "low_battery", "file"]
                        model: ["City ride", "Hill climb", "Low battery", "Log file..."]
                        property var line: root.values.route
                        onLineChanged: currentIndex = names.indexOf(line[1])
                        onActivated: currentIndex < 3 ? root.sim("route " + names[currentIndex]) : routeDialog.open()
                    }

                    FileDialog {
                        id: routeDialog
                        nameFilters: ["*.csv"]
                        onAccepted: root.sim("route " + root.filePath(selectedFile))
                        onRejected: root.sim("get") // Shows the route that is used again
                    }
                }

                RowLayout {
                    Text {
                        Layout.fillWidth: true
                        color: Utility.getAppHexColor("lightText")
                        text: "GNSS signal"
                    }

                    ComboBox {
                        Layout.preferredWidth: 190
                        property var names: ["good", "poor", "off"]
                        model: ["Good", "Poor", "No signal"]
                        property var line: root.values.gnss
                        onLineChanged: currentIndex = names.indexOf(line[1])
                        displayText: currentIndex < 0 ? "Set by command" : currentText
                        onActivated: root.sim("gnss " + names[currentIndex])
                    }
                }

                Repeater {
                    model: [["mass", "Mass"]]
                    delegate: valueRow
                }

                RowLayout {
                    Text {
                        Layout.fillWidth: true
                        color: Utility.getAppHexColor("lightText")
                        text: "Fault"
                    }

                    ComboBox {
                        Layout.preferredWidth: 190
                        // In the order of mc_fault_code
                        model: ["None", "Over voltage", "Under voltage", "DRV", "ABS over current",
                            "FET over temp", "Motor over temp"]
                        property var line: root.values.fault
                        onLineChanged: currentIndex = Number(line[1]) < count ? Number(line[1]) : -1
                        displayText: currentIndex < 0 ? "Code " + root.value("fault", 0) : currentText
                        onActivated: root.sim("fault " + currentIndex)
                    }
                }

                Switch {
                    text: "CAN devices"
                    checked: true
                    property var line: root.values.can
                    onLineChanged: checked = line[1] === "on"
                    onToggled: root.sim("can " + (checked ? "on" : "off"))
                }

                SectionHeader { text: "Forced values" }

                Text {
                    Layout.fillWidth: true
                    color: Utility.getAppHexColor("disabledText")
                    wrapMode: Text.WordWrap
                    text: "What the devices report instead of what the model has, e.g. to see the warnings of a display. " +
                          "A log replaces the speed, currents, voltage, temperatures, faults and the position that it has."
                }

                RowLayout {
                    ComboBox {
                        id: forceBox
                        Layout.fillWidth: true
                        textRole: "text"
                        // Name, unit, lowest, highest, decimals, start
                        model: [["speed", "Speed", "km/h", -200, 200, 0, 25], ["voltage", "Voltage", "V", 1, 150, 1, 38],
                            ["current", "Motor current", "A", -1000, 1000, 0, 60],
                            ["current_in", "Battery current", "A", -1000, 1000, 0, 30], ["duty", "Duty", "", -1, 1, 2, 0.9],
                            ["temp_fet", "FET temperature", "°C", -40, 200, 0, 90],
                            ["temp_motor", "Motor temperature", "°C", -40, 250, 0, 110]].map(function(v) {
                                return {name: v[0], text: v[1], unit: v[2], from: v[3], to: v[4], decimals: v[5], start: v[6]}
                            })
                        property var now: model[currentIndex]
                    }

                    DoubleSpinBox {
                        id: forceValue
                        Layout.preferredWidth: 190
                        decimals: forceBox.now.decimals
                        realStepSize: Math.pow(10, -decimals)
                        realFrom: forceBox.now.from
                        realTo: forceBox.now.to
                        realValue: forceBox.now.start
                        suffix: " " + forceBox.now.unit
                    }
                }

                RowLayout {
                    Button {
                        Layout.fillWidth: true
                        text: "Set"
                        onClicked: root.sim("force " + forceBox.now.name + " " + forceValue.realValue.toFixed(forceBox.now.decimals))
                    }

                    Button {
                        Layout.fillWidth: true
                        text: "Clear"
                        onClicked: root.sim("force " + forceBox.now.name + " off")
                    }

                    Button {
                        Layout.fillWidth: true
                        text: "Clear All"
                        onClicked: root.sim("force off")
                    }
                }

                RowLayout {
                    ComboBox {
                        id: logBox
                        Layout.fillWidth: true
                        property var names: ["city_ride", "hill_climb", "low_battery"]
                        model: ["City ride", "Hill climb", "Low battery", "Log file..."]
                    }

                    Button {
                        text: "Play"
                        onClicked: logBox.currentIndex < 3 ? root.sim("play " + logBox.names[logBox.currentIndex]) : logDialog.open()
                    }

                    Button {
                        enabled: root.value("play", "off") === "on"
                        text: "Stop"
                        onClicked: root.sim("play off")
                    }

                    FileDialog {
                        id: logDialog
                        nameFilters: ["*.csv"]
                        onAccepted: root.sim("play " + root.filePath(selectedFile))
                    }
                }

                Switch {
                    text: "Use phone IMU"
                    visible: root.value("imu", "none") !== "none"
                    property var line: root.values.imu
                    onLineChanged: checked = line[1] === "phone"
                    onToggled: root.sim("imu " + (checked ? "phone" : "model"))
                }
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                Layout.preferredWidth: 1 // Equal columns

                SectionHeader { text: "Battery and BMS" }

                Repeater {
                    model: [["cells", "Cells in series"], ["cell_res", "Cell resistance"],
                        ["soc", "State of charge"], ["soh", "State of health"], ["pack_temp", "Temperature"],
                        ["charge", "Charge current"]]
                    delegate: valueRow
                }

                Switch {
                    text: "BMS connected"
                    checked: true
                    property var line: root.values.bms
                    onLineChanged: checked = line[1] === "on"
                    onToggled: root.sim("bms " + (checked ? "on" : "off"))
                }

                RowLayout {
                    Text {
                        Layout.fillWidth: true
                        color: Utility.getAppHexColor("lightText")
                        text: "Override cell"
                    }

                    DoubleSpinBox {
                        id: cellBox
                        Layout.preferredWidth: 190
                        decimals: 0
                        realFrom: 1
                        realTo: Number(root.value("cells", 1))
                        realValue: 1
                    }
                }

                RowLayout {
                    DoubleSpinBox {
                        id: cellVoltageBox
                        Layout.fillWidth: true
                        decimals: 2
                        realFrom: 2.5
                        realTo: 4.5
                        realStepSize: 0.05
                        realValue: 3.3
                        suffix: " V"
                    }

                    Button {
                        text: "Set"
                        onClicked: root.sim("cell " + cellBox.realValue + " " + cellVoltageBox.realValue.toFixed(2))
                    }

                    Button {
                        text: "Clear"
                        onClicked: root.sim("cell " + cellBox.realValue + " off")
                    }
                }

                // Only in builds with LispBM
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.values.dash !== undefined

                    SectionHeader { text: "Display" }

                    Text {
                        Layout.fillWidth: true
                        color: Utility.getAppHexColor("disabledText")
                        wrapMode: Text.WordWrap
                        text: "On CAN ID 4. It runs its Lisp code on a simulated chip with the memory and about the speed " +
                              "of the display, e.g. the package for it. Each display keeps its own code and settings."
                    }

                    RowLayout {
                        ComboBox {
                            Layout.fillWidth: true
                            property var ids: ["35b", "35s", "16"]
                            model: ["Dash35B", "Dash35S", "Dash16"]
                            property var line: root.values.dash
                            onLineChanged: currentIndex = ids.indexOf(line[1])
                            onActivated: root.sim("dash " + ids[currentIndex])
                        }

                        Button {
                            visible: Qt.platform.os !== "ios" && Qt.platform.os !== "android"
                            text: dash.windowOpen ? "Close Window" : "Open Window"
                            onClicked: dash.windowOpen = !dash.windowOpen
                        }
                    }

                    Loader {
                        Layout.fillWidth: true
                        active: !dash.windowOpen
                        visible: active
                        source: "qrc:/res/virtual_vesc/DashView.qml"
                        onLoaded: item.remote = root.sim
                    }
                }

                Button {
                    Layout.fillWidth: true
                    Layout.topMargin: 10
                    text: "Restore All Values"
                    onClicked: root.sim("reset")
                }
            }
        }
    }
}
