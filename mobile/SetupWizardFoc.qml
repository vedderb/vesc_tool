/*
    Copyright 2018 - 2019 Benjamin Vedder	benjamin@vedder.se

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
import QtQuick.Controls.Material 2.2

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.configparams 1.0
import Vedder.vesc.utility 1.0

Item {
    id: topItem
    UiMetrics { id: metrics; item: topItem }

    property ConfigParams mMcConf: VescIf.mcConfig()
    property Commands mCommands: VescIf.commands()
    property var dialogParent: Overlay.overlay
    property bool isHorizontal: width > height
    property var canDevs: []
    // Utility.findMotors for the local ESC and canDevs
    property var motors: []
    property real inputVoltage: 0
    property int battCells: mMcConf.getParamInt("si_battery_cells")
    property string detectResult: ""
    property bool detecting: false
    // Results of Utility.calibrateFoc for the detected motors
    property var calibration: []
    // Values that the motors stored after detection by ID. They replace the ones in detectResult.
    property var stored: ({})
    // The motors that calibration turns at the moment
    property var calibrating: []
    // Keep STOP latched through detection and all subsequent calibrations.
    property bool stopped: false
    property bool connected: VescIf.isPortConnected()
    // Set by the desktop: a wide and low dialog in the look of the desktop pages
    property bool desktop: false
    // The layouts for landscape phones and for tablets, the desktop always has the tablet one
    readonly property bool landscapePhone: metrics.phoneLandscape && !desktop
    readonly property bool tablet: metrics.tablet || desktop
    // Title and hint per step, the direction step has its hint in DirectionSetup
    readonly property var stepHints: [
        [qsTr("What will the motor drive?"),
         qsTr("Tunes fault handling, battery limits and other defaults for the application.")],
        [qsTr("Pick the motor closest in size to yours"),
         qsTr("Its size sets the current limits. Picking a much larger motor can damage yours during detection.")],
        [qsTr("Describe your battery"),
         qsTr("Used for the voltage cutoffs. The cell count is estimated from the measured voltage, check that it matches your pack.")],
        [qsTr("Describe the drivetrain"),
         qsTr("Used for speed and distance. Run Detection then measures the motors.")],
        [qsTr("Check the motor direction"), ""]
    ]
    // The parameters the steps edit before detection and the values to restore on cancel,
    // the device values once a read or write replaced the edits
    readonly property var stepParams: [
        "l_duty_start", "m_fault_stop_time_ms", "bms.limit_mode", "si_motor_poles", "si_battery_type",
        "si_battery_cells", "si_battery_ah", "si_wheel_diameter", "m_motor_temp_sens_type", "m_ntc_motor_beta"
    ]
    property var openValues: []

    signal dialogClosed()

    property alias opened: dialog.opened

    function openDialog() {
        // A new controller or motor can have very different current limits.
        overrideBox.checked = false
        motorList.currentIndex = -1
        resetMotorSettings()
        dialog.open()
        openTimer.start()
    }

    Timer {
        id: openTimer

        running: false
        // The desktop asks about the defaults as soon as the wizard is open
        interval: desktop ? 0 : 100
        repeat: false

        onTriggered: {
            disableDialog()
            scanMotors()
            enableDialog()

            if (!Utility.isConnectedToHwVesc(VescIf)) {
                if (canDevs.length > 0) {
                    mCommands.setSendCan(true, canDevs[0])
                }
            }

            openValues = stepParams.map(p => mMcConf.getParamCopy(p))
            updateUsageListParams()
            loadDefaultDialog.open()
        }
    }

    function resetMotorSettings() {
        var preset = motorList.currentIndex >= 0 ? motorModel.get(motorList.currentIndex) : null
        maxPowerLossBox.realValue = preset ? preset.maxLosses : 10
        openloopErpmBox.realValue = preset ? preset.openloopErpm : 500
        sensorlessBox.realValue = preset ? preset.sensorlessErpm : 1500
        motorPolesBox.realValue = preset ? preset.poles : 2
    }

    function scanMotors() {
        canDevs = Utility.scanCanVescOnly(VescIf)
        motors = Utility.findMotors(VescIf, canDevs)
    }

    // Check the motors the rider confirmed, including both outputs of a dual ESC.
    // Another controller can take an old CAN ID while the dialog is open.
    function sameMotors(selected, all) {
        var ids = Utility.scanCanVescOnly(VescIf)
        var now = Utility.findMotors(VescIf, ids)
        if (!selected.length || (all && (selected.length !== now.length ||
                                         ids.length !== now.filter(m => m.canId >= 0).length))) {
            return false
        }
        return selected.every(function(m) {
            var n = now.find(other => other.canId === m.canId)
            return n && m.id >= 0 && m.uuid && n.id === m.id && n.uuid === m.uuid &&
                    n.controller === m.controller && n.supported === m.supported &&
                    n.hfiSettings === m.hfiSettings && n.hfi === m.hfi
        })
    }

    // Stock and HFI firmware can report the same version but use different settings.
    function compatibleMotors(selected, all, confirmedId) {
        var target = mCommands.getSendCan() ? mCommands.getCanSendId() : -1
        if ((confirmedId !== undefined && (target !== confirmedId || !selected.some(m => m.canId === target))) ||
                !sameMotors(selected, all)) {
            VescIf.emitMessageDialog(qsTr("Motor Setup"),
                                     qsTr("The selected controllers or CAN IDs changed. Reopen motor setup and check the connections."), false, false)
            return false
        }
        var unsupported = selected.filter(m => !m.supported)
        if (unsupported.length) {
            VescIf.emitMessageDialog(qsTr("Motor Setup"),
                                     qsTr("ESC %1 has an incompatible firmware version. Check the firmware before setup.")
                                     .arg(motorNames(unsupported)), false, false)
            return false
        }
        var hfi = mMcConf.hasParam("foc_hfi_sat_mode")
        var incompatible = selected.filter(m => m.hfiSettings !== hfi)
        if (!incompatible.length) {
            return true
        }

        VescIf.emitMessageDialog(qsTr("Motor Setup"),
                                 qsTr("ESC %1 uses a different motor configuration format. Run setup separately for controllers with and without HFI firmware.")
                                 .arg(motorNames(incompatible)), false, false)
        return false
    }

    function updateUsageListParams() {
        mMcConf.updateParamDouble("l_duty_start", usageModel.get(usageList.currentIndex).duty_start, null)
        mMcConf.updateParamInt("m_fault_stop_time_ms", usageModel.get(usageList.currentIndex).fault_stop_ms, null)
        mMcConf.updateParamInt("bms.limit_mode", usageModel.get(usageList.currentIndex).bms_limit_mode, null)
    }

    function stepSummaries() {
        return [usageModel.get(usageList.currentIndex).name,
                motorList.currentIndex < 0 ? "" :
                    motorModel.get(motorList.currentIndex).name + (overrideBox.checked ? qsTr(" (custom)") : ""),
                battCells + "S " + mMcConf.getParamDouble("si_battery_ah").toFixed(1) + " Ah",
                (directDriveBox.checked ? qsTr("Direct") : motorPulleyBox.value + ":" + wheelPulleyBox.value) + ", " +
                (mMcConf.getParamDouble("si_wheel_diameter") * 1000).toFixed(0) + " mm"]
    }

    Connections {
        target: mCommands

        function onMotorEstopSent() {
            stopped = true
        }
    }

    Connections {
        target: VescIf

        function onPortConnectedChanged() {
            connected = VescIf.isPortConnected()
            if (!connected) {
                stopped = true
            }
        }
    }

    Connections {
        target: mMcConf

        function onParamChangedInt(src, name, newParam) {
            if (name === "si_battery_cells") {
                battCells = newParam
            }
        }

        function onUpdated() {
            battCells = mMcConf.getParamInt("si_battery_cells")
        }

        function onReferenceStored() {
            openValues = stepParams.map(p => mMcConf.getReference().getParamCopy(p))
        }
    }

    Component.onCompleted: {
        paramListUsage.addEditorMc("bms.limit_mode")
        paramListUsage.addEditorMc("l_duty_start")
        paramListUsage.addEditorMc("m_fault_stop_time_ms")

        paramListBatt.addEditorMc("si_battery_type")
        paramListBatt.addEditorMc("si_battery_cells")
        paramListBatt.addEditorMc("si_battery_ah")

        paramListSetup.addEditorMc("si_wheel_diameter")
        paramListSetup.addSeparator("↓ Only change if needed ↓")
        paramListSetup.addEditorMc("si_motor_poles")
        paramListSetup.addEditorMc("m_motor_temp_sens_type")
        paramListSetup.addEditorMc("m_ntc_motor_beta")
    }

    Dialog {
        id: dialog
        modal: true
        focus: true
        property bool isHorizontal: topItem.isHorizontal
        // Covers the app bars on landscape phones
        readonly property bool fullWindow: landscapePhone
        width: parent.width - 10 - metrics.left - metrics.right
        height: parent.height - 10 - (fullWindow ? metrics.top + metrics.bottom : 0)
        closePolicy: Popup.NoAutoClose
        x: 5 + metrics.left
        y: 5 + (fullWindow ? metrics.top : 0)
        parent: fullWindow ? Overlay.overlay : dialogParent
        bottomMargin: 0
        rightMargin: 0
        padding: 10
        Overlay.modal: Rectangle {
            color: Utility.getAppHexColor("overlay")
        }

        background: Rectangle {
            color: Utility.getAppHexColor("darkBackground")
            radius: desktop ? 12 : 20
            border.width: desktop ? 1 : 0
            border.color: Utility.getAppHexColor("lineStrong")
        }

        // Body size for the controls, Material gives them pixel sizes
        Binding {
            target: dialog
            property: "font.pointSize"
            when: desktop
            value: 12
        }

        StackLayout {
            id: stackLayout
            anchors.fill: parent

            Item {
                ListModel {
                    id: usageModel
                    Component.onCompleted: {
                        append({name: "Generic", usageImg: "qrc:/res/images/motors/usage_generic.png",
                                   duty_start: 1.0, hfi_start: false, fault_stop_ms: 500,
                                   bms_limit_mode: 3, batt_cut_cautious: true})
                        append({name: "E-Skate", usageImg: "qrc:/res/images/motors/usage_esk8.png",
                                   duty_start: 0.85, hfi_start: true, fault_stop_ms: 50,
                                   bms_limit_mode: 3, batt_cut_cautious: true})
                        append({name: "Balance", usageImg: "qrc:/res/images/motors/usage_balance.png",
                                   duty_start: 1.0, hfi_start: false, fault_stop_ms: 50,
                                   bms_limit_mode: 0, batt_cut_cautious: false})
                        append({name: "Propeller", usageImg: "qrc:/res/images/motors/usage_propeller.png",
                                   duty_start: 1.0, hfi_start: false, fault_stop_ms: 500,
                                   bms_limit_mode: 3, batt_cut_cautious: true})
                    }
                }

                GridLayout {
                    id: usageColumn
                    anchors.fill: parent
                    columns: dialog.isHorizontal ? 2 : 1
                    rows: dialog.isHorizontal ? 1 : 2
                    GridView {
                        id: usageList
                        focus: true
                        clip: true
                        Layout.row: 0
                        Layout.fillHeight: true
                        Layout.preferredHeight: desktop ? cellWidth : -1
                        Layout.maximumHeight: desktop ? cellWidth : Infinity
                        Layout.preferredWidth:  dialog.isHorizontal ? parent.width/2 : parent.width
                        Layout.column: dialog.isHorizontal ? 1 : 0
                        currentIndex: 0
                        cellWidth: width / (desktop ? 4 : 2)
                        // All four fit beside the options on landscape phones, in one row of square cards on the desktop
                        cellHeight: landscapePhone ? height / 2 : desktop ? Math.min(height, cellWidth) : 170

                        Component {
                            id: usageDelegate

                            Item {
                                property bool selected: GridView.isCurrentItem
                                width: usageList.cellWidth
                                height: usageList.cellHeight

                                Rectangle {
                                    id: card
                                    anchors.fill: parent
                                    anchors.margins: 5
                                    radius: desktop ? 10 : 12
                                    color: Utility.getAppHexColor("cardBackground")
                                    border.color: Utility.getAppHexColor(desktop ? "line" : "raisedBackground")

                                    Rectangle {
                                        width: parent.width
                                        height: parent.height - 44
                                        topLeftRadius: card.radius
                                        topRightRadius: card.radius
                                        color: Utility.getAppHexColor("raisedBackground")

                                        Image {
                                            anchors.fill: parent
                                            anchors.margins: 4
                                            fillMode: Image.PreserveAspectFit
                                            source: usageImg
                                            sourceSize: Qt.size(width, height)
                                        }
                                    }

                                    Text {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 12
                                        text: name
                                        elide: Text.ElideRight
                                        color: Utility.getAppHexColor("lightText")
                                    }

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: card.radius
                                        color: "transparent"
                                        border.width: 2
                                        border.color: Material.accent
                                        visible: selected

                                        Rectangle {
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 8
                                            width: 24
                                            height: 24
                                            radius: 12
                                            color: Material.accent

                                            Text {
                                                anchors.centerIn: parent
                                                text: "\u2713"
                                                color: Utility.getAppHexColor("white")
                                            }
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onPressed: {
                                        usageList.currentIndex = index
                                        usageList.focus = true
                                    }
                                }
                            }
                        }

                        model: usageModel
                        delegate: usageDelegate

                        onCurrentIndexChanged: {
                            updateUsageListParams()
                        }
                    }

                    ColumnLayout {
                        Layout.preferredHeight: overrideUsageBox.checked && !dialog.isHorizontal ? parent.height * 0.5 : implicitHeight
                        Layout.fillHeight: (landscapePhone || desktop) && overrideUsageBox.checked
                        Layout.fillWidth: true
                        Layout.column: 0
                        Layout.row: dialog.isHorizontal ? 0 : 1
                        Layout.alignment: Qt.AlignTop

                        StepHint {
                            Layout.fillWidth: true
                            visible: landscapePhone
                            title: stepHints[0][0]
                            hint: stepHints[0][1]
                        }

                        CheckBox {
                            id: overrideUsageBox
                            Layout.fillWidth: true
                            Layout.preferredHeight: desktop ? 32 : -1
                            checked: false
                            text: qsTr("Override (Advanced)")
                        }

                        ScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            // Only the height left under the hint on landscape phones
                            Layout.preferredHeight: landscapePhone ? 0 : -1
                            visible: overrideUsageBox.checked
                            clip: true

                            ParamList {
                                id: paramListUsage
                                enabled: overrideUsageBox.checked
                                anchors.fill: parent
                            }
                        }
                    }

                    // The space left on the desktop goes under the options, not between them and the list
                    Item {
                        Layout.row: 2
                        Layout.fillHeight: true
                        visible: desktop && !overrideUsageBox.checked
                    }
                }
            }

            Item {

                ListModel {
                    id: motorModel
                    Component.onCompleted: {
                        [
                        ["Mini Outrunner (~75 g)", "qrc:/res/images/motors/outrunner_mini.png", 20, 1400, 4000, false, 14],
                        ["Small Outrunner (~200 g)", "qrc:/res/images/motors/outrunner_small.png", 50, 1400, 4000, false, 14],
                        ["Medium Outrunner (~750 g)", "qrc:/res/images/motors/outrunner_medium.png", 120, 700, 4000, true, 14],
                        ["Large Outrunner (~2000 g)", "qrc:/res/images/motors/outrunner_large.png", 400, 700, 4000, false, 14],
                        ["Small Inrunner (~200 g)", "qrc:/res/images/motors/inrunner_small.png", 50, 1400, 4000, false, 2],
                        ["Medium Inrunner (~750 g)", "qrc:/res/images/motors/inrunner_medium.png", 140, 1400, 4000, false, 4],
                        ["Large Inrunner (~2000 g)", "qrc:/res/images/motors/inrunner_large.png", 400, 1000, 4000, false, 4],
                        ["E-Bike DD hub motor (~6 kg)", "qrc:/res/images/motors/ebike_dd.png", 150, 300, 2000, false, 46],
                        ["EDF Inrunner Small (~200 g)", "qrc:/res/images/motors/edf_small.png", 110, 1400, 4000, false, 6]
                        ].forEach(function(element) {
                            append({
                                       name: element[0],
                                       motorImg: element[1],
                                       maxLosses: element[2],
                                       openloopErpm: element[3],
                                       sensorlessErpm: element[4],
                                       hfi_start: element[5],
                                       poles: element[6]
                                   });
                        });
                    }
                }

                GridLayout {
                    id: motorColumn
                    anchors.fill: parent
                    columns: dialog.isHorizontal ? 2 : 1
                    rows: dialog.isHorizontal ? 1 : 2

                    GridView {
                        id: motorList
                        property int cols: desktop ? Math.max(1, Math.floor(width / 280)) : tablet && dialog.isHorizontal ? 2 : 1
                        focus: true
                        clip: true
                        cellWidth: width / cols
                        cellHeight: landscapePhone ? 70 : desktop ? 64 : 95
                        Layout.row: 0
                        Layout.fillHeight: true
                        Layout.preferredHeight: desktop ? Math.ceil(count / cols) * cellHeight : -1
                        Layout.maximumHeight: desktop ? Layout.preferredHeight : Infinity
                        Layout.preferredWidth:  dialog.isHorizontal ? parent.width/2 : parent.width
                        Layout.column: dialog.isHorizontal ? 1 : 0

                        Component {
                            id: motorDelegate

                            Rectangle {
                                id: imgRect
                                property variant modelData: model
                                readonly property int imgSize: height - 10

                                width: motorList.cellWidth - (desktop ? 8 : motorList.cols > 1 ? 5 : 0)
                                height: motorList.cellHeight - (desktop ? 8 : 5)
                                color: Utility.getAppHexColor("cardBackground")
                                border.width: GridView.isCurrentItem ? 2 : 1
                                border.color: GridView.isCurrentItem ? Material.accent : Utility.getAppHexColor(desktop ? "line" : "raisedBackground")
                                radius: desktop ? 10 : 12
                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 10

                                    Image {
                                        Layout.preferredWidth: imgRect.imgSize
                                        Layout.preferredHeight: imgRect.imgSize
                                        Layout.leftMargin: 5
                                        opacity: motorList.currentIndex < 0 || imgRect.GridView.isCurrentItem ? 1.0 : 0.5
                                        fillMode: Image.PreserveAspectFit
                                        source: motorImg
                                        sourceSize: Qt.size(width, height)
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: name
                                        color: Utility.getAppHexColor("lightText")
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onPressed: {
                                        motorList.currentIndex = index
                                        motorList.focus = true
                                    }
                                }
                            }
                        }

                        model: motorModel
                        delegate: motorDelegate

                        onCurrentIndexChanged: {
                            if (currentIndex >= 0) {
                                resetMotorSettings()
                            }
                        }
                    }

                    SidePane {
                        Layout.column: 0
                        Layout.row: dialog.isHorizontal ? 0 : 1
                        // In line with the motor cards, which leave a gap after the last column
                        Layout.rightMargin: desktop ? 8 : 0
                        title: stepHints[1][0]
                        hint: stepHints[1][1]

                        CheckBox {
                            id: overrideBox
                            Layout.preferredHeight: desktop ? 32 : -1
                            checked: false
                            text: qsTr("Override (Advanced)")

                            onToggled: {
                                if (!checked) {
                                    resetMotorSettings()
                                }
                            }
                        }

                        // Tiles show the values from the selected motor, the boxes replace them when overriding
                        GridLayout {
                            Layout.fillWidth: true
                            columns: desktop && dialog.width >= 560 ? 4 : 2
                            columnSpacing: 8
                            rowSpacing: 8
                            uniformCellWidths: true

                            StepTile {
                                Layout.fillWidth: true
                                visible: !overrideBox.checked
                                title: qsTr("Max power loss")
                                value: maxPowerLossBox.realValue.toFixed(0)
                                unit: "W"
                            }

                            StepTile {
                                Layout.fillWidth: true
                                visible: !overrideBox.checked
                                title: qsTr("Openloop ERPM")
                                value: openloopErpmBox.realValue.toFixed(0)
                            }

                            StepTile {
                                Layout.fillWidth: true
                                visible: !overrideBox.checked
                                title: qsTr("Sensorless ERPM")
                                value: sensorlessBox.realValue.toFixed(0)
                            }

                            StepTile {
                                Layout.fillWidth: true
                                visible: !overrideBox.checked
                                title: qsTr("Motor poles")
                                value: motorPolesBox.realValue.toFixed(0)
                            }

                            LabeledSpinBox {
                                id: maxPowerLossBox
                                Layout.fillWidth: true
                                visible: overrideBox.checked
                                label: qsTr("Max power loss")
                                labelFont.pointSize: desktop ? 12 : 11
                                decimals: 1
                                realFrom: 0.1
                                realTo: 20000
                                realValue: 10
                                suffix: " W"
                            }

                            LabeledSpinBox {
                                id: openloopErpmBox
                                Layout.fillWidth: true
                                visible: overrideBox.checked
                                label: qsTr("Openloop ERPM")
                                labelFont.pointSize: desktop ? 12 : 11
                                decimals: 0
                                realFrom: 0
                                realTo: 50000
                                realValue: 500
                            }

                            LabeledSpinBox {
                                id: sensorlessBox
                                Layout.fillWidth: true
                                visible: overrideBox.checked
                                label: qsTr("Sensorless ERPM")
                                labelFont.pointSize: desktop ? 12 : 11
                                decimals: 0
                                realFrom: 0
                                realTo: 50000
                                realValue: 1500
                            }

                            LabeledSpinBox {
                                id: motorPolesBox
                                Layout.fillWidth: true
                                visible: overrideBox.checked
                                label: qsTr("Motor poles")
                                labelFont.pointSize: desktop ? 12 : 11
                                decimals: 0
                                realFrom: 2
                                realTo: 512
                                realValue: 2
                                realStepSize: 2
                            }
                        }
                    }

                    Item {
                        Layout.row: 2
                        Layout.fillHeight: true
                        visible: desktop
                    }
                }
            }

            Item {
                GridLayout {
                    anchors.fill: parent
                    columns: dialog.isHorizontal ? 2 : 1
                    rows: dialog.isHorizontal ? 1 : 2

                    ScrollView {
                        Layout.row: 0
                        Layout.fillHeight: true
                        Layout.preferredHeight: desktop ? contentHeight : -1
                        Layout.maximumHeight: desktop ? contentHeight : Infinity
                        Layout.preferredWidth:  dialog.isHorizontal ? parent.width/2 : parent.width
                        Layout.column: dialog.isHorizontal ? 1 : 0
                        contentWidth: dialog.isHorizontal ? parent.width/2 : parent.width
                        clip: true

                        ColumnLayout {
                            anchors.fill: parent

                            ParamList {
                                id: paramListBatt
                                Layout.fillWidth: true
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: topItem.inputVoltage > 0 && battCells > 0
                                color: Utility.getAppHexColor("normalText")
                                font.pointSize: desktop ? 12 : 11
                                wrapMode: Text.WordWrap
                                text: qsTr("Input %1 V = %2 V per cell at %3S").arg(topItem.inputVoltage.toFixed(1))
                                      .arg((topItem.inputVoltage / battCells).toFixed(2)).arg(battCells)
                            }
                        }
                    }

                    SidePane {
                        Layout.column: 0
                        Layout.row: dialog.isHorizontal ? 0 : 1
                        title: stepHints[2][0]
                        hint: stepHints[2][1]

                        CheckBox {
                            id: overrideBattBox
                            Layout.preferredHeight: desktop ? 32 : -1
                            checked: false
                            text: qsTr("Advanced (0 = defaults)")

                            onToggled: {
                                if (!checked) {
                                    currentInMinBox.realValue = 0
                                    currentInMaxBox.realValue = 0
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 10
                            rowSpacing: 10
                            uniformCellWidths: true
                            enabled: overrideBattBox.checked

                            LabeledSpinBox {
                                id: currentInMinBox
                                Layout.fillWidth: true
                                label: qsTr("Battery current regen")
                                labelFont.pointSize: desktop ? 12 : 11
                                decimals: 1
                                realStepSize: 5
                                realFrom: 0
                                realTo: -9999
                                realValue: 0
                                suffix: " A"
                            }

                            LabeledSpinBox {
                                id: currentInMaxBox
                                Layout.fillWidth: true
                                label: qsTr("Battery current max")
                                labelFont.pointSize: desktop ? 12 : 11
                                decimals: 1
                                realStepSize: 5
                                realFrom: 0
                                realTo: 9999
                                realValue: 0
                                suffix: " A"
                            }
                        }
                    }

                    Item {
                        Layout.row: 2
                        Layout.fillHeight: true
                        visible: desktop
                    }
                }
            }

            Item {
                GridLayout {
                    anchors.fill: parent
                    columns: dialog.isHorizontal ? 2 : 1
                    SidePane {
                        Layout.preferredWidth: parent.width / 2
                        Layout.column: 0
                        Layout.row: 0
                        title: stepHints[3][0]
                        hint: stepHints[3][1]

                        SectionHeader {
                            Layout.topMargin: 0
                            text: qsTr("Gear ratio") + "  " + (directDriveBox.checked ? 1 :
                                  wheelPulleyBox.value / motorPulleyBox.value).toFixed(2) + " : 1"
                        }

                        CheckBox {
                            id: directDriveBox
                            text: "Direct Drive"
                            Layout.fillWidth: true
                            Layout.preferredHeight: desktop ? 32 : -1
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 10
                            rowSpacing: 10
                            uniformCellWidths: true

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    color: Utility.getAppHexColor("normalText")
                                    font.pointSize: desktop ? 12 : 11
                                    text: qsTr("Motor pulley")
                                }

                                SpinBox {
                                    enabled: !directDriveBox.checked
                                    id: motorPulleyBox
                                    Layout.fillWidth: true
                                    background: InputBackground {}
                                    from: 1
                                    to: 999
                                    value: 13
                                    editable: true

                                    textFromValue: function(value) {
                                        return !directDriveBox.checked ? value : 1
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    color: Utility.getAppHexColor("normalText")
                                    font.pointSize: desktop ? 12 : 11
                                    text: qsTr("Wheel pulley")
                                }

                                SpinBox {
                                    enabled: !directDriveBox.checked
                                    id: wheelPulleyBox
                                    Layout.fillWidth: true
                                    background: InputBackground {}
                                    from: 1
                                    to: 999
                                    value: 36
                                    editable: true

                                    textFromValue: function(value) {
                                        return !directDriveBox.checked ? value : 1
                                    }
                                }
                            }
                        }
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.row: dialog.isHorizontal ? 0 : 1
                        Layout.column: dialog.isHorizontal ? 1 : 0
                        Layout.preferredWidth:  dialog.isHorizontal ? parent.width/2 : parent.width
                        contentWidth: availableWidth
                        clip: true
                        ParamList {
                            id: paramListSetup
                            anchors.fill: parent

                        }
                    }
                }
            }

            Item {
                GridLayout {
                    // The result beside the list, also on a wide desktop dialog
                    readonly property bool resultBeside: dialog.isHorizontal || desktop && dialog.width >= 860
                    anchors.fill: parent
                    columns: tablet && resultBeside ? 2 : 1

                    DirectionSetup {
                        id: dirSetup
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        dialogParent: topItem.dialogParent
                        // Only shown beside the list on landscape phones, the header has it on the desktop
                        title: desktop ? "" : stepHints[4][0]
                        textPointSize: desktop ? 12 : 11
                    }

                    // Detection result, stays visible while testing directions
                    ScrollView {
                        id: resultPane
                        visible: tablet
                        Layout.preferredWidth: parent.resultBeside ? (desktop ? 480 : 360) : -1
                        Layout.preferredHeight: parent.resultBeside ? -1 : Math.min(implicitHeight, parent.height * 0.4)
                        Layout.fillWidth: !parent.resultBeside
                        Layout.fillHeight: parent.resultBeside
                        contentWidth: availableWidth
                        clip: true
                        padding: 12

                        background: Rectangle {
                            radius: desktop ? 10 : 12
                            color: Utility.getAppHexColor("cardBackground")
                            border.color: Utility.getAppHexColor(desktop ? "line" : "raisedBackground")
                        }

                        DetectResultView {
                            width: resultPane.availableWidth
                            result: detectResult
                            calibration: topItem.calibration
                            stored: topItem.stored
                        }
                    }
                }
            }
        }

        header: ColumnLayout {
            spacing: 0

            WizardHeader {
                Layout.fillWidth: true
                // Title, steps and count in one row where the desktop dialog is wide enough
                compact: landscapePhone || topItem.desktop && dialog.width >= 720
                desktop: topItem.desktop
                title: qsTr("Setup Motors")
                steps: ["Usage", "Motor", "Battery", "Setup", "Direction"]
                currentIndex: stackLayout.currentIndex
                summaries: tablet && stackLayout.currentIndex > 0 ? stepSummaries() : []

                onStepClicked: (index) => {
                    stackLayout.currentIndex = index
                    updateButtonText()
                }
            }

            // Landscape phones lack the height, the steps show it beside their content there
            StepHint {
                Layout.fillWidth: true
                Layout.margins: 14
                Layout.bottomMargin: 0
                visible: !landscapePhone
                hintFont.pointSize: desktop ? 12 : 11
                title: stepHints[stackLayout.currentIndex][0]
                hint: stepHints[stackLayout.currentIndex][1]
            }
        }

        footer: RowLayout {
            spacing: 0

            // The desktop has the buttons on the right, as the Welcome page buttons
            Item {
                visible: desktop
                Layout.fillWidth: true
            }

            Button {
                id: prevButton
                Layout.margins: 10
                Layout.rightMargin: 5
                Layout.topMargin: desktop ? 2 : 10
                Layout.fillWidth: !desktop
                Layout.preferredWidth: desktop ? 110 : 500
                Layout.preferredHeight: desktop ? 32 : -1
                topInset: desktop ? 0 : 6
                bottomInset: topInset
                text: "Cancel"
                flat: true

                Binding {
                    target: prevButton
                    property: "background"
                    when: desktop
                    value: Rectangle {
                        radius: 8
                        color: Utility.getAppHexColor(prevButton.hovered ? "raisedBackground" : "wellBackground")
                        border.color: Utility.getAppHexColor("lineStrong")
                        opacity: prevButton.enabled ? 1 : 0.4
                    }
                }

                onClicked: {
                    if (stackLayout.currentIndex == 0) {
                        // Nothing is written before detection, undo what the steps edited
                        if (openValues.length > 0) {
                            stepParams.forEach((p, i) => mMcConf.updateParamFromOther(p, openValues[i], null))
                        }
                        dialog.close()
                        dialogClosed()
                    } else {
                        stackLayout.currentIndex--
                    }

                    updateButtonText()
                }
            }

            Button {
                id: nextButton
                Layout.margins: 10
                Layout.leftMargin: 5
                Layout.topMargin: desktop ? 2 : 10
                Layout.fillWidth: !desktop
                Layout.preferredWidth: desktop ? 130 : 500
                Layout.preferredHeight: desktop ? 32 : -1
                topInset: desktop ? 0 : 6
                bottomInset: topInset
                text: "Next"
                highlighted: true

                Binding {
                    target: nextButton
                    property: "background"
                    when: desktop
                    value: Rectangle {
                        radius: 8
                        color: Utility.getAppHexColor(nextButton.hovered ? "accent" : "accentFill")
                        opacity: nextButton.enabled ? 1 : 0.4
                    }
                }

                onClicked: {
                    if (stackLayout.currentIndex == 0) {
                        stackLayout.currentIndex++
                    } else if (stackLayout.currentIndex == 1) {
                        // Nothing is selected until a motor is tapped, detection would use the limits of no motor
                        if (motorList.currentIndex < 0 && !overrideBox.checked) {
                            VescIf.emitMessageDialog(qsTr("Select a Motor"),
                                                     qsTr("Pick the motor closest in size to yours first."),
                                                     false, false)
                        } else {
                            startWarningDialog.open()
                        }
                    } else if (stackLayout.currentIndex == 2) {
                        if (overrideBattBox.checked) {
                            stackLayout.currentIndex++
                        } else {
                            batteryWarningDialog.open()
                        }
                    } else if (stackLayout.currentIndex == 3) {
                        if (stackLayout.currentIndex == (stackLayout.count - 2)) {
                            if (VescIf.isPortConnected()) {
                                detectDialog.open()
                            } else {
                                VescIf.emitMessageDialog("Detect Motors",
                                                         "Not connected to the ESC. Please connect in order to run detection.",
                                                         false, false)
                            }
                        }
                    } else if (stackLayout.currentIndex == 4) {
                        stackLayout.currentIndex = 0
                        dialog.close()
                        dialogClosed()
                    }

                    updateButtonText()
                }
            }
        }
    }

    SheetDialog {
        id: loadDefaultDialog
        card: desktop
        acceptText: qsTr("Restore defaults")
        rejectText: qsTr("Keep current")
        title: "Load Default Parameters"

        Text {
            color: {color = Utility.getAppHexColor("lightText")}
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text: "Would you like to restore this ESC, and all ESCs on the CAN-bus (if any), " +
                  "to their default settings before proceeding?"
        }

        onAccepted: {
            disableDialog()
            workaroundTimerLoadDefaultDialog.start()
        }
        Timer {
            id: workaroundTimerLoadDefaultDialog
            interval: 0
            repeat: false
            running: false
            onTriggered: {
                if (!compatibleMotors(motors, true)) {
                    enableDialog()
                    return
                }
                if (!Utility.restoreConfAll(VescIf, true, true, true)) {
                    VescIf.emitMessageDialog(qsTr("Motor Setup"), qsTr("Could not restore all defaults. Check the connection."), false, false)
                }
                // The CAN IDs can be other ones now
                scanMotors()
                enableDialog()
            }
        }
    }

    SheetDialog {
        id: startWarningDialog
        card: desktop
        acceptText: qsTr("Continue")
        property int indexNow: 0
        title: "Motor Selection"

        WarningBanner {
            width: parent.width
            text: qsTr("Use %1 W of winding loss to set the current limit? A value that is too high can damage the motor during detection.")
                  .arg(Number(maxPowerLossBox.realValue.toFixed(1)))
        }

        onAccepted: {
            mMcConf.updateParamInt("si_motor_poles", motorPolesBox.realValue, null)
            stackLayout.currentIndex++
            updateButtonText()

            // Check if a 12s battery seems to be used and set the default number of cells accordingly.
            // The reason is that this is one of the most common configurations and several people
            // have damaged their battery by forgetting to set this number properly and overdischarge
            // their battery.
            disableDialog()
            workaroundTimerStartWarningDialog.start()
        }
        Timer {
            id: workaroundTimerStartWarningDialog
            interval: 0
            repeat: false
            running: false
            onTriggered: {
                var val = Utility.getMcValuesBlocking(VescIf)
                enableDialog()
                if (val.v_in > 39.0 && val.v_in < 51.0) {
                    mMcConf.updateParamInt("si_battery_cells", 12)
                } else {
                    // Roughly work out by dividing by 4.2 (most common max voltage) and ceil
                    // This will give the minimum cell count
                    var cells = Math.ceil(val.v_in / 4.2)
                    mMcConf.updateParamInt("si_battery_cells", cells)
                }
            }
        }
    }

    SheetDialog {
        id: batteryWarningDialog
        card: desktop
        acceptText: qsTr("Continue")
        property int indexNow: 0
        title: "Battery Settings"

        WarningBanner {
            width: parent.width
            text: "You have not specified battery current limits (advanced box). This means that " +
                  "the battery current will only be limited if, the battery voltage drops so much from the " +
                  "internal resistance of the battery that it falls below the battery cutoff voltage. " +
                  "This is fine in most cases, but check with your battery and BMS specification to be safe. " +
                  "Keep in mind that you have to divide the battery current settings by the number of ESCs."
        }

        onAccepted: {
            stackLayout.currentIndex++
            updateButtonText()
        }
    }

    SheetDialog {
        id: detectDialog
        card: desktop
        acceptText: qsTr("Run detection")
        title: "Detect FOC Parameters"
        iconSource: "qrc" + Utility.getThemePath() + "icons/Detect FOC-96.png"
        property bool canCalibrate: false
        // CAN ID of the selected motor, -1 is the local one
        property int selected: -1
        readonly property var selectedMotor: motors.find(m => m.canId === selected)
        // Detection always turns both motors of a dual controller
        readonly property var detected: motors.filter(m => detectCanBox.checked ||
                                                      (selectedMotor && m.controller === selectedMotor.controller))
        // Only the controller connected by USB can calibrate
        readonly property var calibrated: detected.filter(m => canCalibrate && m.hfi && m.controller < 0)
        readonly property bool calibrate: calibrateBox.checked

        onAboutToShow: {
            selected = mCommands.getSendCan() ? mCommands.getCanSendId() : -1
            canCalibrate = mCommands.hfiLab()
            calibrateBox.visible = VescIf.hasHfiCalibration()
        }

        ColumnLayout {
            anchors.fill: parent

            WarningBanner {
                Layout.fillWidth: true
                text: (detectCanBox.checked ? qsTr("All motors will spin. Make sure nothing is in the way.") :
                                             qsTr("All motors on the selected controller (ESC %1) will spin. Make sure nothing is in the way.").
                                             arg(motorNames(detectDialog.detected))) +
                      " " + qsTr("The selected battery settings will be saved before the motors spin.") +
                      (detectDialog.calibrate ? " " + calibrationWarning(detectDialog.calibrated) : "")
            }

            CheckBox {
                id: detectCanBox
                checked: true
                text: "Detect all motors over CAN Bus"
            }

            CheckBox {
                id: calibrateBox
                property bool wanted: true
                enabled: detectDialog.calibrated.length > 0
                checked: enabled && wanted
                onToggled: wanted = checked
                text: enabled ? qsTr("Calibrate flux observer and HFI") :
                                detectDialog.canCalibrate ? qsTr("Calibrate flux observer and HFI (only on the controller connected by USB)") :
                                                            qsTr("Calibrate flux observer and HFI (needs a computer connected by USB)")
            }
        }

        onAccepted: {
            disableDialog()

            mMcConf.updateParamDouble("si_gear_ratio", directDriveBox.checked ?
                                          1 : (wheelPulleyBox.value / motorPulleyBox.value), null)
            workaroundTimerDetectDialog.start()
        }
        Timer {
            id: workaroundTimerDetectDialog
            interval: 0
            repeat: false
            running: false

            onTriggered: {
                if (!compatibleMotors(detectDialog.detected, detectCanBox.checked, detectDialog.selected) || stopped) {
                    enableDialog()
                    return
                }

                // Save the cutoffs with the pack settings. A previous pack's
                // higher threshold can inhibit the measurement current.
                var params = ["m_motor_temp_sens_type", "m_ntc_motor_beta", "si_battery_type", "si_battery_cells"]
                if (Utility.updateBatteryCut(mMcConf, usageModel.get(usageList.currentIndex).batt_cut_cautious)) {
                    params.push("l_battery_cut_start", "l_battery_cut_end")
                }
                if (!Utility.writeConfigBlocking(VescIf, true)) {
                    if (!stopped) {
                        VescIf.emitMessageDialog(qsTr("Detect Motors"),
                                                 qsTr("Could not save the setup. Check the motor settings and connection."), false, false)
                    }
                    enableDialog()
                    return
                }

                if (stopped || !Utility.setFocMotorParams(VescIf, detectDialog.detected, params, true) ||
                        !compatibleMotors(detectDialog.detected, detectCanBox.checked, detectDialog.selected)) {
                    enableDialog()
                    return
                }

                calibration = []
                stored = {}
                var res = ""
                if (!stopped) {
                    detecting = true
                    res = Utility.detectAllFoc(VescIf, detectCanBox.checked,
                                               maxPowerLossBox.realValue,
                                               currentInMinBox.realValue,
                                               currentInMaxBox.realValue,
                                               openloopErpmBox.realValue,
                                               sensorlessBox.realValue)
                    detecting = false
                }

                if (stopped) {
                    res = qsTr("Detection interrupted. Run detection again.")
                }

                var resDetect = false
                if (res.startsWith("Success!")) {
                    if (!compatibleMotors(detectDialog.detected, detectCanBox.checked, detectDialog.selected)) {
                        enableDialog()
                        return
                    }
                    resDetect = true

                    var updateAllParams = ["l_duty_start"]

                    // Temperature compensation means that the motor can be tracked at lower
                    // speed across a broader temperature range. Therefore openloop_erpm
                    // can be decreased.
                    if (mMcConf.getParamBool("foc_temp_comp")) {
                        var openloopErpm = mMcConf.getParamDouble("foc_openloop_rpm")
                        mMcConf.updateParamDouble("foc_openloop_rpm", openloopErpm / 2.0, null)
                        updateAllParams.push("foc_openloop_rpm")
                    }

                    if (!Utility.setFocMotorParams(VescIf, detectDialog.detected, updateAllParams, false)) {
                        enableDialog()
                        return
                    }

                    if (!forgetCalibration(detectDialog.detected)) {
                        enableDialog()
                        return
                    }
                    if (detectDialog.calibrate) {
                        calibrateMotors(detectDialog.detected)
                    }
                    setHfiStart(detectDialog.detected, true)
                }
                enableDialog()

                if (resDetect) {
                    stackLayout.currentIndex++
                    updateButtonText()
                }

                resultDialog.title = "Detection Result"
                detectResult = res
                resultDialog.open()
            }
        }
    }

    function motorNames(motors) {
        return motors.map(m => m.id).join(qsTr(" and "))
    }

    function calibrationWarning(motors) {
        return qsTr("Calibration turns ESC %1 again. Keep the shafts clear.").arg(motorNames(motors))
    }

    function calibrateMotors(motors) {
        if (!stopped) {
            calibrating = motors.filter(m => m.hfi && m.controller < 0)
            commDialog.open()
        }

        var res = Utility.calibrateFoc(VescIf, motors, stopped)
        calibrating = []
        calibration = calibration.filter(c => !motors.some(m => m.id === c.id)).concat(res)
        res.forEach(c => setStored(c.id, c.values))
    }

    function setStored(id, values) {
        stored = Object.assign({}, stored, {[id]: Object.assign({}, stored[id], values)})
    }

    // Set sensor mode to HFI start where the motor is sensorless, if the firmware supports it
    // and the motor and application suggest it. Or back to sensorless, which calibration needs.
    function setHfiStart(motors, start) {
        var motorType = motorList.currentIndex >= 0 ? motorModel.get(motorList.currentIndex) : null
        if (!VescIf.isPortConnected() || mMcConf.getParamEnumNames("foc_sensor_mode").length < 5 ||
                !usageModel.get(usageList.currentIndex).hfi_start || !motorType || !motorType.hfi_start) {
            return true
        }

        return changeMotors(motors, function() {
            if (mMcConf.getParamEnum("foc_sensor_mode") !== (start ? 0 : 4)) {
                return false
            }

            mMcConf.updateParamEnum("foc_sensor_mode", start ? 4 : 0, null)
            return true
        })
    }

    // Detection may have measured another motor than the one that was calibrated before
    function forgetCalibration(motors) {
        if (!mMcConf.hasParam("foc_hfi_sat_mode")) {
            return true
        }

        return changeMotors(motors, function() {
            var flux = mMcConf.getParamEnum("foc_observer_type") === 7
            if (!flux && mMcConf.getParamInt("foc_hfi_sat_mode") === 0) {
                return false
            }

            if (flux) {
                mMcConf.updateParamEnum("foc_observer_type", 3, null)
                mMcConf.updateParamEnum("foc_sat_comp_mode", 0, null)
            }
            mMcConf.updateParamInt("foc_hfi_sat_mode", 0, null)
            return true
        })
    }

    // Read the configuration of each motor and write it where change returns true
    function changeMotors(motors, change) {
        var ok = motors.every(function(motor) {
            VescIf.canTmpOverride(motor.canId >= 0, motor.canId)
            var uuid = Utility.uuid2Str(Utility.getFwVersionBlocking(VescIf).uuid, false)
            if (uuid !== motor.uuid || !readMcConf()) {
                return false
            }
            if (!change()) {
                return true
            }

            var mode = mMcConf.getParamEnum("foc_sensor_mode")
            var observer = mMcConf.getParamEnum("foc_observer_type")
            var method = mMcConf.hasParam("foc_hfi_sat_mode") ? mMcConf.getParamInt("foc_hfi_sat_mode") : 0
            if (!Utility.writeConfigBlocking(VescIf, true) || !readMcConf() ||
                    mMcConf.getParamEnum("foc_sensor_mode") !== mode ||
                    mMcConf.getParamEnum("foc_observer_type") !== observer ||
                    (mMcConf.hasParam("foc_hfi_sat_mode") && mMcConf.getParamInt("foc_hfi_sat_mode") !== method)) {
                return false
            }
            setStored(motor.id, {"Sensors": mMcConf.getParamEnumNames("foc_sensor_mode")[mode]})
            return true
        })
        VescIf.canTmpOverrideEnd()
        if (!readMcConf() || !ok) {
            VescIf.emitMessageDialog(qsTr("Motor Setup"), qsTr("Could not verify the motor settings. Check the connection and try again."), false, false)
            return false
        }
        return true
    }

    function readMcConf() {
        mCommands.getMcconf()
        return Utility.waitSignal(mMcConf, "2updated()", 4000)
    }

    // Options of a step. Beside the list on landscape phones, with the step hint and scrolling when taller than the dialog
    component SidePane: Flickable {
        id: pane
        default property alias content: paneColumn.data
        property alias title: paneHint.title
        property alias hint: paneHint.hint

        Layout.fillWidth: true
        Layout.fillHeight: landscapePhone
        Layout.preferredHeight: contentHeight
        Layout.alignment: Qt.AlignTop
        contentHeight: paneColumn.implicitHeight
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollIndicator.vertical: ScrollIndicator {}

        ColumnLayout {
            id: paneColumn
            width: pane.width
            spacing: 8

            StepHint {
                id: paneHint
                Layout.fillWidth: true
                visible: landscapePhone
            }
        }
    }

    // Values of the motor and of the detection result, on the desktop in its type sizes and tile look
    component StepTile: ValueTile {
        radius: desktop ? 10 : 12
        border.color: Utility.getAppHexColor(desktop ? "line" : "raisedBackground")
        valueFont.pointSize: desktop ? 18 : 15
    }

    // Utility.detectAllFoc returns text: a status line, then one block of "name : value" lines per VESC
    component DetectResultView: ColumnLayout {
        id: resultView
        property string result
        property var calibration: []
        property var stored: ({})
        readonly property bool success: result.startsWith("Success!")
        readonly property var devs: success ? devices() : []
        readonly property var names: ({"Motor current": qsTr("Max current"), "Motor R": qsTr("Resistance"),
                                         "Motor L": qsTr("Inductance"), "Motor Lq-Ld": qsTr("Lq - Ld"),
                                         "Motor Flux Linkage": qsTr("Flux linkage"), "Temp Comp": qsTr("Temp comp")})

        function devices() {
            var devs = []
            var can = false
            result.split("\n\n").forEach(function(block) {
                if (block.startsWith("VESCs on CAN-bus")) {
                    can = true
                } else if (block.startsWith("VESC ID")) {
                    var rows = block.split("\n").map(function(line) {
                        var sep = line.indexOf(":")
                        return [line.slice(0, sep).trim(), line.slice(sep + 1).trim()]
                    })
                    var id = Number(rows[0][1])
                    devs.push({id: id, can: can, rows: rows.slice(1).map(r => [r[0], (stored[id] || {})[r[0]] || r[1]])})
                }
            })
            return devs
        }

        spacing: 12

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: statusColumn.implicitHeight + 20
            radius: 12
            color: Qt.alpha(Utility.getAppHexColor(resultView.success ? "positive" : "danger"), 0.15)
            border.color: Qt.alpha(Utility.getAppHexColor(resultView.success ? "positiveText" : "dangerText"), 0.33)

            ColumnLayout {
                id: statusColumn
                anchors.fill: parent
                anchors.margins: 10
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    font.weight: Font.Medium
                    color: Utility.getAppHexColor(resultView.success ? "positiveText" : "dangerText")
                    text: resultView.success ? qsTr("Detection successful") : qsTr("Detection failed")
                }

                Text {
                    Layout.fillWidth: true
                    visible: !resultView.success
                    wrapMode: Text.WordWrap
                    color: Utility.getAppHexColor("lightText")
                    text: resultView.result.substring(resultView.result.indexOf("\n") + 1)
                }
            }
        }

        // Two cards per row when there is room, as in landscape
        GridLayout {
            Layout.fillWidth: true
            columns: resultView.devs.length > 1 && resultView.width >= 700 ? 2 : 1
            columnSpacing: 12
            rowSpacing: 12
            uniformCellWidths: true

            Repeater {
                model: resultView.devs

                // One card per motor: the sensor type in the header, the measured values and
                // the hall states beside them, below them when the card is narrow
                Rectangle {
                    id: motorCard
                    readonly property var values: modelData.rows.filter(r => r[0] !== "Sensors" && r[0] !== "Hall Table" &&
                                                                         (r[0] !== "Temp Comp" || r[1] === "True"))
                    readonly property var sensors: (modelData.rows.find(r => r[0] === "Sensors") || ["", ""])[1]
                    readonly property var hallTable: (modelData.rows.find(r => r[0] === "Hall Table") || ["", ""])[1]
                                                     .split(",").filter(v => v !== "").map(Number)
                    readonly property bool plotBeside: hallTable.length === 8 && width >= 440

                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    implicitHeight: cardColumn.implicitHeight + 24
                    radius: desktop ? 10 : 12
                    color: Utility.getAppHexColor("cardBackground")
                    border.color: Utility.getAppHexColor(desktop ? "line" : "raisedBackground")

                    ColumnLayout {
                        id: cardColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 12
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: qsTr("ESC %1").arg(modelData.id)
                                color: Utility.getAppHexColor("titleText")
                                font.weight: Font.Medium
                                font.pointSize: desktop ? 14 : 13
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: modelData.can
                                text: qsTr("on CAN")
                                color: Utility.getAppHexColor("normalText")
                                font.pointSize: desktop ? 12 : 11
                            }
                            Item { Layout.fillWidth: !modelData.can }
                            Chip {
                                visible: motorCard.sensors !== ""
                                enabled: false
                                topInset: 0
                                text: motorCard.sensors
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: motorCard.plotBeside ? 2 : 1
                            columnSpacing: 8
                            rowSpacing: 4

                            GridLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                columns: motorCard.plotBeside && motorCard.width < 600 ? 2 : 3
                                columnSpacing: 0
                                rowSpacing: 0
                                uniformCellWidths: true

                                Repeater {
                                    model: motorCard.values

                                    StepTile {
                                        // Number and unit, otherwise text such as On
                                        readonly property var number: modelData[1].match(/^(-?[\d.]+) (.+)$/)
                                        Layout.fillWidth: true
                                        color: "transparent"
                                        border.width: 0
                                        title: resultView.names[modelData[0]] || modelData[0]
                                        value: number ? number[1] : modelData[1] === "True" ? qsTr("On") : modelData[1]
                                        unit: number ? number[2] : ""
                                    }
                                }
                            }

                            HallPlot {
                                visible: motorCard.hallTable.length === 8
                                Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                                Layout.minimumWidth: 150
                                Layout.preferredWidth: 150
                                Layout.preferredHeight: 150
                                table: motorCard.hallTable
                            }
                        }

                        Repeater {
                            model: resultView.calibration.filter(c => c.id === modelData.id)

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: 10
                                spacing: 8

                                Text {
                                    Layout.preferredWidth: 110
                                    Layout.alignment: Qt.AlignTop
                                    text: modelData.name
                                    color: Utility.getAppHexColor("normalText")
                                    font.pointSize: desktop ? 12 : 11
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.text
                                    wrapMode: Text.WordWrap
                                    color: Utility.getAppHexColor(modelData.failed ? "dangerText" : "lightText")
                                    font.pointSize: desktop ? 12 : 11
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    SheetDialog {
        id: resultDialog
        card: desktop
        acceptText: qsTr("OK")
        rejectText: ""
        // Wide enough on the desktop for two cards with the hall plot beside the values
        sheetWidth: desktop ? Math.max(0, Math.min(parentWidth - 10, 940)) : Math.min(parentWidth, 640)
        iconSource: "qrc" + Utility.getThemePath() + "icons/Detect FOC-96.png"
        // Stays open under the busy card while calibration is tried again
        enabled: stackLayout.enabled
        readonly property var retry: motors.filter(m => calibration.some(c => c.failed && c.id === m.id))

        ScrollView {
            id: resultScroll
            anchors.fill: parent
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                width: resultScroll.availableWidth
                spacing: 12

                DetectResultView {
                    Layout.fillWidth: true
                    result: detectResult
                    calibration: topItem.calibration
                    stored: topItem.stored
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: resultDialog.retry.length > 0
                    spacing: 12

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Utility.getAppHexColor("normalText")
                        font.pointSize: desktop ? 12 : 11
                        text: connected ? calibrationWarning(resultDialog.retry) :
                                          qsTr("Not connected. Connect and run the wizard again to calibrate.")
                    }

                    Button {
                        visible: connected
                        text: qsTr("Retry calibration")
                        onClicked: {
                            disableDialog()
                            workaroundTimerRetry.start()
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: detectResult.startsWith("Success!")
                    wrapMode: Text.WordWrap
                    color: Utility.getAppHexColor("normalText")
                    font.pointSize: desktop ? 12 : 11
                    text: qsTr("Next, check that each motor spins the right way.")
                }
            }
        }

        onClosed: {
            if (stackLayout.currentIndex == (stackLayout.count - 1)) {
                workaroundNotFocusTimer.start()
            }
        }
    }

    Timer {
        id: workaroundTimerRetry
        interval: 0
        repeat: false
        running: false

        onTriggered: {
            var retry = resultDialog.retry
            if (!sameMotors(retry, false)) {
                calibration = calibration.filter(c => !retry.some(m => m.id === c.id)).concat(retry.map(m => ({
                    id: m.id, name: qsTr("Flux observer"), failed: true,
                    text: qsTr("Not calibrated, another controller is connected.")
                })))
            } else if (!stopped && setHfiStart(retry, false)) {
                calibrateMotors(retry)
                setHfiStart(retry, true)
            }
            enableDialog()
        }
    }

    Timer {
        id: workaroundNotFocusTimer
        interval: 0
        repeat: false
        running: false

        onTriggered: {
            var motors = detectDialog.detected
            if (!sameMotors(motors, false)) {
                dirSetup.setCanDevs([], -1)
                VescIf.emitMessageDialog(qsTr("Motor Setup"),
                                         qsTr("Check the connected controllers and run detection again before testing direction."), false, false)
                return
            }
            var local = motors.find(m => m.canId < 0)
            dirSetup.setCanDevs(motors.filter(m => m.canId >= 0).map(m => m.canId), local ? local.id : -1)
        }
    }

    function updateButtonText() {
        if (stackLayout.currentIndex == (stackLayout.count - 1)) {
            nextButton.text = "Finish"
        } else if (stackLayout.currentIndex == (stackLayout.count - 2)) {
            nextButton.text = "Run Detection"
        } else {
            nextButton.text = "Next"
        }

        if (stackLayout.currentIndex == 0) {
            prevButton.text = "Cancel"
        } else {
            prevButton.text = "Previous"
        }
    }

    function disableDialog() {
        stopped = false
        // On the desktop the busy card shows only for work that takes a while, a quick CAN scan does not blink
        if (desktop) {
            busyTimer.start()
        } else {
            commDialog.open()
        }
        stackLayout.enabled = false
        prevButton.enabled = false
        nextButton.enabled = false
    }

    function enableDialog() {
        busyTimer.stop()
        commDialog.close()
        stackLayout.enabled = true
        prevButton.enabled = true
        nextButton.enabled = true
    }

    Timer {
        id: busyTimer
        interval: 300
        onTriggered: commDialog.open()
    }

    BusyDialog {
        id: commDialog
        title: detecting ? qsTr("Detecting motors...") : calibrating.length ? qsTr("Calibrating motors...") : "Processing..."
        cancelText: calibrating.length ? qsTr("Stop") : ""
        // The wizard dims the window already
        dim: !desktop

        Text {
            Layout.fillWidth: true
            visible: detecting || calibrating.length > 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: Utility.getAppHexColor("normalText")
            font.pointSize: desktop ? 12 : 11
            text: detecting ? qsTr("The motors make some noise and then spin. This can take a minute or two.") :
                              calibrationWarning(calibrating)
        }

        // The button closes the card, show it again if stopping takes a while
        onRejected: {
            stopped = true
            Utility.calibrateFocStop(VescIf)
            busyTimer.start()
        }
    }
}
