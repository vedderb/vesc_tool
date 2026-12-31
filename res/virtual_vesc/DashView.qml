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

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Vedder.vesc.utility 1.0
import Vedder.vesc.virtualdisplay 1.0

// The display of the Virtual VESC with its buttons, and how much of its time and memory the code uses. It is on the Sim
// page and in the window that the page opens.
FocusScope {
    id: view

    property bool inWindow: false
    property var remote: null // Sends a sim command to a simulation that does not run in this program
    readonly property var dash: display.dash
    readonly property var load: display.load
    readonly property bool on: dash.on === true
    readonly property int buttons: dash.name ? dash.buttons : 4
    property var held: ({}) // The buttons that a hand presses: mouse and keyboard

    implicitHeight: column.implicitHeight

    function sim(cmd) {
        if (!display.sim(cmd) && remote) {
            remote(cmd)
        }
    }

    function press(button, by, on) {
        var others = held[button] || []
        var now = others.filter(function(h) { return h !== by })
        if (on) {
            now.push(by)
        }
        held[button] = now
        if ((others.length > 0) !== (now.length > 0)) {
            sim("button " + button + (on ? " on" : " off"))
        }
    }

    function release(by) {
        for (var b in held) {
            if (held[b].length > 0 && (!by || held[b].includes(by))) {
                if (by) {
                    press(b, by, false)
                } else {
                    sim("button " + b + " off")
                }
            }
        }
    }

    function percent(part, all) {
        return all > 0 ? (100 * part / all).toFixed(0) + " %" : "-"
    }

    Component.onDestruction: release()

    // The number keys, in the window only as the main window has other uses for keys
    Keys.enabled: inWindow
    Keys.onPressed: function(event) {
        var b = event.key - Qt.Key_0
        if (b >= 0 && b < buttons) {
            event.accepted = true
            if (!event.isAutoRepeat) {
                press(b, "key", true)
            }
        }
    }
    Keys.onReleased: function(event) {
        var b = event.key - Qt.Key_0
        if (b >= 0 && b < buttons) {
            event.accepted = true
            if (!event.isAutoRepeat) {
                press(b, "key", false)
            }
        }
    }
    onActiveFocusChanged: if (!activeFocus) release("key")

    component SmallButton: Button {
        flat: true
        padding: 2
        topInset: 2
        bottomInset: 2
        implicitHeight: 28
        font.pixelSize: 12
        focusPolicy: Qt.NoFocus
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }

    component LoadRow: RowLayout {
        property string name
        property real value: 0
        property real highest: 0
        property bool high: false
        visible: display.dash.name !== undefined

        Text {
            Layout.preferredWidth: 80
            color: Utility.getAppHexColor("lightText")
            text: parent.name
        }

        ProgressBar {
            Layout.fillWidth: true
            value: parent.value
        }

        Text {
            Layout.preferredWidth: 150
            horizontalAlignment: Text.AlignRight
            color: Utility.getAppHexColor(parent.high ? "warningText" : "lightText")
            text: view.percent(parent.value, 1) + ", highest " + view.percent(parent.highest, 1)
        }
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        height: view.inWindow ? view.height : implicitHeight

        Rectangle {
            id: frame
            property real ratio: view.dash.name ? view.dash.height / view.dash.width : 2 / 3
            Layout.fillWidth: true
            // It does not depend on the messages, as the buttons below it would move away from the mouse
            Layout.preferredHeight: Math.min(width * ratio, view.inWindow ? Math.max(100, view.height - (gnssRow.visible ? 310 : 270)) : 480)
            color: "black"

            VirtualDisplay {
                id: display
                anchors.centerIn: parent
                width: Math.min(parent.width, parent.height / frame.ratio)
                height: width * frame.ratio
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: !view.on
                color: "white"
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                text: view.inWindow ? "Not connected to the Virtual VESC" :
                                      "The picture is only shown in the VESC Tool that runs the simulation"
            }
        }

        RowLayout {
            enabled: view.on || view.remote !== null
            spacing: 8

            Repeater {
                model: view.buttons

                ColumnLayout {
                    id: buttonColumn
                    required property int index
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    spacing: 0

                    Button {
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: view.dash.buttons === 4 ? ["M", "-", "+", "PWR"][buttonColumn.index] : "Button " + buttonColumn.index
                        down: hand.pressed || (view.load.pressed >> buttonColumn.index & 1) === 1

                        // Pressed until it is let go, also when the mouse moves and the page could scroll or swipe
                        MouseArea {
                            id: hand
                            anchors.fill: parent
                            preventStealing: true
                            onPressedChanged: view.press(buttonColumn.index, "mouse", pressed)
                        }
                    }

                    RowLayout {
                        spacing: 4

                        SmallButton {
                            text: "Double"
                            onClicked: view.sim("button " + buttonColumn.index + " double")
                        }

                        SmallButton {
                            text: "Long"
                            onClicked: view.sim("button " + buttonColumn.index + " long")
                        }
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            visible: view.inWindow
            color: Utility.getAppHexColor("disabledText")
            elide: Text.ElideRight
            text: "The keys 0 to " + (view.buttons - 1) + " are the buttons from left to right, and can be held"
        }

        RowLayout {
            visible: view.dash.lever === true
            enabled: view.on

            Text {
                color: Utility.getAppHexColor("lightText")
                text: "Lever"
            }

            Slider {
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                to: 100
                onMoved: view.sim("lever " + value.toFixed(0))
                onPressedChanged: {
                    if (!pressed) {
                        value = 0
                        view.sim("lever 0")
                    }
                }
            }
        }

        // The Sim page has it for all devices
        RowLayout {
            id: gnssRow
            visible: view.inWindow && view.dash.gnss === true
            enabled: view.on

            Text {
                color: Utility.getAppHexColor("lightText")
                text: "Route"
            }

            ComboBox {
                id: routeBox
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                focusPolicy: Qt.NoFocus
                property var names: ["city_ride", "hill_climb", "low_battery", "file"]
                property string now: view.load.route || ""
                model: ["City ride", "Hill climb", "Low battery", "Log file..."]
                onNowChanged: currentIndex = names.indexOf(now)
                onActivated: currentIndex < 3 ? view.sim("route " + names[currentIndex]) : routeDialog.open()
            }

            FileDialog {
                id: routeDialog
                nameFilters: ["*.csv"]
                onAccepted: {
                    view.sim("route " + decodeURIComponent(selectedFile.toString().replace(/^file:\/\/(\/(?=.:))?/, "")))
                    routeBox.currentIndex = routeBox.names.indexOf(routeBox.now) // When the log had no positions
                }
                onRejected: routeBox.currentIndex = routeBox.names.indexOf(routeBox.now)
            }

            Text {
                color: Utility.getAppHexColor("lightText")
                text: "GNSS signal"
            }

            ComboBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                focusPolicy: Qt.NoFocus
                model: ["Good", "Poor", "No signal"]
                property int now: view.load.gnss || 0
                onNowChanged: currentIndex = now < count ? now : -1
                displayText: currentIndex < 0 ? "Set by command" : currentText
                onActivated: view.sim("gnss " + ["good", "poor", "off"][currentIndex])
            }
        }

        LoadRow {
            name: "Processor"
            value: view.load.load || 0
            highest: view.load.loadMax || 0
            high: view.load.load > 0.9
        }

        LoadRow {
            name: "Memory"
            value: view.load.memoryUsed / view.load.memory || 0
            highest: view.load.memoryUsedMax / view.load.memory || 0
            high: view.load.memoryUsedMax > 0.85 * view.load.memory
        }

        LoadRow {
            name: "Heap"
            value: view.load.cellsUsedMax / view.load.cells || 0
            highest: view.load.cellsUsedMax / view.load.cells || 0
            high: view.load.cellsUsedMax > 0.9 * view.load.cells
        }

        RowLayout {
            visible: view.dash.name !== undefined
            enabled: view.on

            Button {
                focusPolicy: Qt.NoFocus
                text: view.dash.terminal === false ? "Report in Console" : "Report in Terminal"
                onClicked: view.sim("report")
            }

            Button {
                focusPolicy: Qt.NoFocus
                text: "Reset Highest"
                onClicked: view.sim("report reset")
            }

            Button {
                visible: folderButton.visible
                focusPolicy: Qt.NoFocus
                text: "Check"
                onClicked: {
                    display.check()
                    checkPopup.open()
                }
            }

            Button {
                id: folderButton
                visible: Qt.platform.os !== "ios" && Qt.platform.os !== "android"
                focusPolicy: Qt.NoFocus
                text: "Open Folder"
                onClicked: Qt.openUrlExternally(view.dash.dir)
            }
        }

        // What there is no room for in the window can be scrolled to
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: view.inWindow
            implicitHeight: view.inWindow ? 0 : messages.implicitHeight
            contentHeight: messages.implicitHeight
            clip: true
            interactive: contentHeight > height
            ScrollBar.vertical: ScrollBar {}

            Column {
                id: messages
                width: parent.width
                spacing: 6

                Repeater {
                    model: [["warningText", view.problems()], ["lightText", view.sentences(view.load.notes || [])]]

                    Text {
                        width: messages.width
                        visible: text !== ""
                        color: Utility.getAppHexColor(modelData[0])
                        wrapMode: Text.WordWrap
                        text: modelData[1]
                    }
                }
            }
        }
    }

    Popup {
        id: checkPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 20, 600)
        height: parent.height - 20
        modal: true
        background: Rectangle {
            radius: 12
            color: Utility.getAppHexColor("cardBackground")
        }

        ColumnLayout {
            anchors.fill: parent

            Text {
                Layout.fillWidth: true
                color: Utility.getAppHexColor("lightText")
                wrapMode: Text.WordWrap
                text: display.checks.length === 0 ? "There is no code on the display." :
                      "Runs the code of the display in what it can meet on a vehicle, which takes about a minute. The " +
                      "pictures are from the end of each."
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                model: display.checks
                ScrollBar.vertical: ScrollBar {}

                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width - 12
                    spacing: 10

                    Image {
                        Layout.preferredWidth: 120
                        Layout.preferredHeight: 80
                        fillMode: Image.PreserveAspectFit
                        cache: false
                        source: modelData.picture

                        BusyIndicator {
                            anchors.centerIn: parent
                            running: !modelData.done
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        color: Utility.getAppHexColor(modelData.problems ? "warningText" : "lightText")
                        wrapMode: Text.WordWrap
                        text: modelData.name + (modelData.problems ? "\n" + modelData.problems : (modelData.done ? ": OK" : ""))
                    }
                }
            }

            RowLayout {
                Button {
                    Layout.fillWidth: true
                    visible: Qt.platform.os !== "ios" && Qt.platform.os !== "android"
                    text: "Open Folder"
                    onClicked: Qt.openUrlExternally(display.checkDir())
                }

                Button {
                    Layout.fillWidth: true
                    text: "Close"
                    onClicked: checkPopup.close()
                }
            }
        }
    }

    function problems() {
        var lines = (load.problems || []).slice()
        if (load.errors > 0) {
            lines.unshift(load.errors + (load.errors === 1 ? " error" : " errors") + " in the Lisp terminal")
        }
        if (load.hostLoad > 1) {
            lines.push("this computer is too slow for the speed of the display")
        }
        return sentences(lines)
    }

    function sentences(lines) {
        return lines.map(function(l) { return l[0].toUpperCase() + l.slice(1) }).join("\n")
    }
}
