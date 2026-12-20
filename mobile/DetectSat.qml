/*
    Copyright 2026 Jeffrey M. Friesen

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
import QtQuick.Layouts

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.configparams 1.0
import Vedder.vesc.utility 1.0

// The flux observer or the HFI Saturation detection, like the panels of the FOC page of VESC Tool. It runs
// on the controller connected by USB and puts the result in the motor configuration.
Item {
    id: satDetect
    property bool flux: false
    property var dialogParent: Overlay.overlay
    // ok, text and values of the last detection
    property var result: null

    property Commands mCommands: VescIf.commands()
    property ConfigParams mMcConf: VescIf.mcConfig()

    readonly property string title: flux ? qsTr("Detect Flux Observer Parameters") :
                                           qsTr("Detect HFI Saturation Parameters")
    readonly property string iconFile: flux ? "Detect FOC-96.png" : "Pulse Width-96.png"

    function openDialog() {
        dialog.open()
    }

    // The checks and messages of the panels on the FOC page
    function canRun() {
        if (!VescIf.isPortConnected()) {
            VescIf.emitMessageDialog(qsTr("Connection Error"),
                                     qsTr("The device is not connected. Please connect it."), false, false)
            return false
        }

        if (!VescIf.hasSatDetect()) {
            VescIf.emitMessageDialog(title, flux ? qsTr("The firmware of the device has no flux observer detection.") :
                                                   qsTr("The firmware of the device has no HFI Saturation detection."),
                                     false, false)
            return false
        }

        if (!mCommands.satDetect()) {
            VescIf.emitMessageDialog(title, qsTr("Detection runs only on the controller connected by USB."), false, false)
            return false
        }

        // HFI Saturation starts from Sensorless or HFI Saturation (10), as written to the controller
        var saved = mMcConf.getReference()
        var mode = (saved ? saved : mMcConf).getParamEnum("foc_sensor_mode")
        if (!flux && mode !== 0 && mode !== 10) {
            VescIf.emitMessageDialog(title, qsTr("Select Sensorless in General and press Write first."), false, false)
            return false
        }

        return true
    }

    function unsavedMotorSettings() {
        var changed = mMcConf.changedParams
        return ["foc_motor_r", "foc_motor_l", "foc_motor_ld_lq_diff", "foc_motor_flux_linkage",
                "l_current_max", "l_current_min", "l_current_max_scale", "l_current_min_scale",
                "l_abs_current_max"].some(name => changed.indexOf(name) >= 0)
    }

    SheetDialog {
        id: dialog
        fullHeight: true
        title: satDetect.title
        iconSource: "qrc" + Utility.getThemePath() + "icons/" + satDetect.iconFile

        ScrollView {
            id: scroll
            anchors.fill: parent
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12

                SectionHeader {
                    Layout.topMargin: 0
                    text: qsTr("Measurement")
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Utility.getAppHexColor("normalText")
                    font.pointSize: 11
                    text: flux ? qsTr("Measures resistance, inverter dead time and q-axis saturation, and selects the " +
                                      "saturated flux observer. Run motor detection first. Leave the shaft free to turn.") :
                                 qsTr("Measures the HFI profile of the motor, at rest and under load. Run it with the " +
                                      "shaft free to turn.")
                }

                SectionHeader {
                    text: qsTr("Detect")
                }

                Button {
                    Layout.fillWidth: true
                    text: qsTr("Run detection")
                    highlighted: !result || !result.ok
                    onClicked: {
                        if (canRun()) {
                            detectDialog.open()
                        }
                    }
                }

                SectionHeader {
                    text: qsTr("Results")
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pointSize: 11
                    color: Utility.getAppHexColor(!result ? "normalText" : result.ok ? "positiveText" : "dangerText")
                    text: result ? result.text : "–"
                }

                Repeater {
                    model: result ? result.values : []

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Utility.getAppHexColor("lightText")
                        font.pointSize: 11
                        text: modelData
                    }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Utility.getAppHexColor("normalText")
                    font.pointSize: 11
                    text: qsTr("Detection puts the results in the motor configuration. Write it to save them on the ESC.")
                }
            }
        }
    }

    SheetDialog {
        id: detectDialog
        acceptText: qsTr("Detect")
        title: satDetect.title
        iconSource: "qrc" + Utility.getThemePath() + "icons/" + satDetect.iconFile

        WarningBanner {
            width: parent.width
            text: qsTr("The motor will turn. Keep the shaft clear.") +
                  (unsavedMotorSettings() ? " " + qsTr("Unsaved motor settings will be ignored.") : "")
        }

        onAccepted: {
            result = null
            busyDialog.open()
            // After the sheet has closed
            startTimer.start()
        }
    }

    Timer {
        id: startTimer
        interval: 0
        repeat: false

        onTriggered: {
            result = Utility.satDetectRun(VescIf, flux)
            busyDialog.close()
        }
    }

    BusyDialog {
        id: busyDialog
        title: qsTr("Detecting…")
        cancelText: qsTr("Stop")

        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: Utility.getAppHexColor("normalText")
            font.pointSize: 11
            text: qsTr("The motor will turn. Keep the shaft clear.")
        }

        onRejected: {
            Utility.satDetectStop(VescIf)
        }
    }
}
