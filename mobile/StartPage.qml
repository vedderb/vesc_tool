/*
    Copyright 2017 - 2019 Benjamin Vedder	benjamin@vedder.se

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

import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts
import QtCore as Core
import "firmware"
import "UiText.js" as UiText

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.bleuart 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.utility 1.0

Item {
    id: topItem
    UiMetrics { id: metrics; item: topItem }
    property Item dialogParent: Overlay.overlay
    property bool connected: false
    property LastDevice recentDevice: null
    property int reconnectLeft: 0
    property int localId: -1
    property var rideSession: null
    property alias device: deviceCard
    signal disconnectRequested()
    signal reconnectRequested()
    signal canRequested()
    signal changesRequested()
    signal logsRequested()
    property Commands mCommands: VescIf.commands()
    property bool isHorizontal: width > height
    readonly property int cols: metrics.tablet && width >= 1040 ? 3 : isHorizontal || metrics.tablet ? 2 : 1
    signal requestOpenControls()
    signal requestConnect()
    signal requestOpenMultiSettings()

    ScrollView {
        anchors.fill: parent
        contentWidth: parent.width
        contentHeight: grid.height + 30
        clip: true

        GridLayout {
            id: grid
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            columns: cols
            uniformCellWidths: cols > 1
            anchors.topMargin: 15
            anchors.bottomMargin: 15
            columnSpacing: 10
            rowSpacing: 5

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 10

                Image {
                    // No room for the logo next to the device card on a phone in landscape
                    visible: !connected || !metrics.phoneLandscape
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: Math.min(parent.width * (connected ? 0.45 : 0.7), 400)
                    Layout.preferredHeight: (sourceSize.height * Layout.preferredWidth) / sourceSize.width
                    Layout.bottomMargin: connected ? 0 : 8
                    source: "qrc" + Utility.getThemePath() + "/logo.png"
                    antialiasing: true
                }

                DeviceCard {
                    id: deviceCard
                    Layout.fillWidth: true
                    visible: topItem.connected
                    onDisconnectClicked: topItem.disconnectRequested()
                    onCanClicked: topItem.canRequested()
                    onUpdateClicked: firmwareDialog.open()
                    onChangesClicked: topItem.changesRequested()
                }

                Button {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 52
                    visible: !connected
                    text: qsTr("Connect")
                    highlighted: true
                    icon.source: "qrc" + Utility.getThemePath() + "icons/Connected-96.png"
                    onClicked: topItem.requestConnect()
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 52
                    radius: 12
                    visible: !connected && topItem.recentDevice !== null && topItem.recentDevice.name !== ""
                    color: Utility.getAppHexColor("cardBackground")
                    border.color: Utility.getAppHexColor("raisedBackground")

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                Layout.fillWidth: true
                                text: topItem.recentDevice ? topItem.recentDevice.name : ""
                                elide: Text.ElideRight
                                font.weight: Font.Medium
                                color: Utility.getAppHexColor("titleText")
                            }

                            Text {
                                text: reconnectLeft > 0 ? qsTr("Reconnecting, %1 left").arg(UiText.countdown(topItem.reconnectLeft)) :
                                                          qsTr("Last connected · %1").arg(UiText.timeAgo(topItem.recentDevice ? topItem.recentDevice.time : 0))
                                font.pointSize: 9
                                color: Utility.getAppHexColor(reconnectLeft > 0 ? "warningText" : "normalText")
                            }
                        }

                        Button {
                            Layout.rightMargin: 10
                            text: reconnectLeft > 0 ? qsTr("Cancel") : qsTr("Reconnect")
                            onClicked: {
                                if (reconnectLeft > 0) {
                                    VescIf.stopBleReconnect()
                                    return
                                }

                                // The connecting dialog, like Connect in the list
                                reconnectDialog.open()
                                Qt.callLater(topItem.reconnectRequested)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                id: wizardBox
                Layout.fillWidth: true
                Layout.alignment: cols > 2 ? Qt.AlignTop : 0

                SectionHeader {
                    text: qsTr("Configuration")
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 8

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Setup Motors"
                        hintText: qsTr("FOC wizard")
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/motor.png"

                        onClicked: {
                            wizardFoc.openDialog()
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Setup Input"
                        hintText: qsTr("PPM · ADC · Remote")
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Wizard-96.png"

                        onClicked: {
                            // Something in the opendialog function causes a weird glitch, probably
                            // caused by the eventloop in the can scan function. Disabling the button
                            // seems to help. TODO: figure out what the actual problem is.
                            enabled = false
                            wizardInput.openDialog()
                            enabled = true
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Setup IMU"
                        hintText: qsTr("Orientation · calibration")
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Gyroscope-96.png"

                        onClicked: {
                            wizardIMU.openDialog()
                        }
                    }

                    ImageButton {
                        id: nrfPairButton
                        visible: !nrfPair.visible
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "VESC Remote Quick Pair"
                        hintText: qsTr("NRF remotes")
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/icons8-fantasy-96.png"

                        onClicked: {
                            nrfPairStartDialog.open()
                        }
                    }

                    NrfPair {
                        id: nrfPair
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.columnSpan: 2
                        visible: false
                        hideAfterPair: true
                    }
                }
            }

            ColumnLayout {
                id: toolsBox
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                Layout.rowSpan: cols === 2 && !metrics.phoneLandscape ? 2 : 1
                Layout.columnSpan: metrics.phoneLandscape ? 2 : 1

                SectionHeader {
                    text: qsTr("Tools and Operations")
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: metrics.phoneLandscape ? 4 : 2
                    columnSpacing: 8
                    rowSpacing: 8

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Controls"
                        hintText: qsTr("Manual drive")
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Controller-96.png"

                        onClicked: {
                            requestOpenControls()
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Invert Motor Directions"
                        hintText: qsTr("All CAN devices")
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Process-96.png"

                        onClicked: {
                            enabled = false
                            directionSetupDialog.open()
                            directionSetup.scanCan()
                            enabled = true
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Backup Configs"
                        hintText: qsTr("Local and CAN")
                        enabled: FirmwareSession.canManageConfigs
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Save-96.png"

                        onClicked: {
                            FirmwareSession.backup(topItem.Overlay.overlay, topItem.localId)
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Restore Configs"
                        hintText: qsTr("By UUID")
                        enabled: FirmwareSession.canManageConfigs
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Open Folder-96.png"

                        onClicked: {
                            FirmwareSession.restore(topItem.Overlay.overlay, false, true)
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Setup Bluetooth Module"
                        hintText: qsTr("Name · PIN")
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/bluetooth.png"

                        onClicked: {
                            if (VescIf.getLastFwRxParams().nrfNameSupported &&
                                    VescIf.getLastFwRxParams().nrfPinSupported) {
                                bleSetupDialog.openDialog()
                            } else {
                                pairDialog.openDialog()
                            }
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Multi Settings"
                        hintText: qsTr("Write to all")
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Settings-96.png"

                        onClicked: {
                            requestOpenMultiSettings()
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Update Firmware"
                        hintText: badge ? "%1 → %2".arg(FirmwareSession.installed).arg(FirmwareSession.latest) : qsTr("Firmware and bootloader")
                        badge: connected && FirmwareSession.updateAvailable
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Electronics-96.png"

                        onClicked: {
                            firmwareDialog.open()
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Package Store"
                        hintText: qsTr("Packages and apps")
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Package-96.png"

                        onClicked: {
                            packageDialog.open()
                        }
                    }

                    ImageButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 500
                        Layout.preferredHeight: 62

                        buttonText: "Device Files"
                        hintText: qsTr("Logs and other files")
                        locked: !connected
                        imageSrc: "qrc" + Utility.getThemePath() + "icons/Open Folder-96.png"

                        onClicked: {
                            filesDialog.open()
                        }
                    }
                }

                Timer {
                    id: toolsTimer
                    interval: 100
                    repeat: true
                    running: true
                    onTriggered: {
                        logSection.status = VescIf.isRtLogOpen() ? qsTr("On") : qsTr("Off")
                        tcpSection.status = !VescIf.tcpServerIsRunning() ? qsTr("Off") :
                                            VescIf.tcpServerIsClientConnected() ? VescIf.tcpServerClientIp() : qsTr("On")
                    }
                }
            }

            CollapsibleSection {
                id: logSection
                Layout.alignment: cols > 2 || metrics.phoneLandscape ? Qt.AlignTop : 0
                title: qsTr("Realtime Data Logging")
                iconSource: "qrc" + Utility.getThemePath() + "icons/Line Chart-96.png"

                LogBox {
                    rideSession: topItem.rideSession
                    onLogsRequested: topItem.logsRequested()
                    Layout.fillWidth: true
                    dialogParent: topItem
                }
            }

            CollapsibleSection {
                id: tcpSection
                Layout.alignment: cols > 2 || metrics.phoneLandscape ? Qt.AlignTop : 0
                title: qsTr("Wireless Bridge to Computer (TCP)")
                iconSource: "qrc" + Utility.getThemePath() + "icons/LAN-96.png"

                TcpBox {
                    Layout.fillWidth: true
                }
            }

            CollapsibleSection {
                id: hubSection
                Layout.alignment: cols > 2 ? Qt.AlignTop : 0
                title: qsTr("TCP Hub (Internet Bridge)")
                iconSource: "qrc" + Utility.getThemePath() + "icons/Globe-96.png"
                Layout.bottomMargin: isHorizontal ? 0 : 10

                TcpHubBox {
                    Layout.fillWidth: true
                }
            }
        }
    }

    Core.Settings {
        category: "startPage"
        property alias logOpen: logSection.open
        property alias tcpOpen: tcpSection.open
        property alias hubOpen: hubSection.open
    }

    // Card that shows a status line and expands to show its content
    component CollapsibleSection: Rectangle {
        id: section
        property string title: ""
        property string status: ""
        property string iconSource: ""
        property bool open: false
        default property alias content: body.data

        Layout.fillWidth: true
        Layout.topMargin: 3
        implicitHeight: sectionColumn.implicitHeight
        radius: 12
        color: Utility.getAppHexColor("cardBackground")
        border.color: Utility.getAppHexColor("raisedBackground")

        ColumnLayout {
            id: sectionColumn
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 0

            ItemDelegate {
                Layout.fillWidth: true
                Layout.preferredHeight: 52
                icon.source: section.iconSource
                text: section.title
                onClicked: section.open = !section.open

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: section.status + (section.open ? "  ▴" : "  ▾")
                    color: Utility.getAppHexColor("normalText")
                }
            }

            ColumnLayout {
                id: body
                Layout.fillWidth: true
                Layout.margins: 12
                Layout.topMargin: 0
                visible: section.open
            }
        }
    }

    SetupWizardFoc {
        id: wizardFoc
        inputVoltage: deviceCard.rtVin
        dialogParent: topItem.dialogParent
        isHorizontal: metrics.horizontal
    }

    SetupWizardInput {
        id: wizardInput
        dialogParent: topItem.dialogParent
        isHorizontal: metrics.horizontal
    }

    PairingDialog {
        id: pairDialog
        dialogParent: topItem.dialogParent
    }

    BleSetupDialog {
        id: bleSetupDialog
        dialogParent: topItem.dialogParent
    }

    SetupWizardIMU {
        id: wizardIMU
        dialogParent: topItem.dialogParent
    }

    SheetDialog {
        id: directionSetupDialog
        title: "Invert Motor Directions"

        DirectionSetup {
            id: directionSetup
            anchors.fill: parent
            dialogParent: topItem
        }
    }

    SheetDialog {
        id: nrfPairStartDialog
        title: "NRF Pairing"
        iconSource: "qrc" + Utility.getThemePath() + "icons/icons8-fantasy-96.png"
        acceptText: qsTr("Start pairing")

        Text {
            color: Utility.getAppHexColor("lightText")
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text:
                "The ESC will be put in pairing mode for 10 seconds. Switch " +
                "on your remote during this time to complete the pairing process."
        }

        onAccepted: {
            nrfPair.visible = true
            nrfPair.startPairing()
        }
    }

    BusyDialog {
        id: reconnectDialog
        title: qsTr("Connecting...")
    }

    // A failed connection gives a BLE error or a status message. The timeout is for the ones that give neither.
    Timer {
        interval: 15000
        running: reconnectDialog.opened

        onTriggered: {
            reconnectDialog.close()
            VescIf.emitMessageDialog("Connect",
                                     "Connection timed out",
                                     false, false)
        }
    }

    Connections {
        target: VescIf

        function onPortConnectedChanged() {
            reconnectDialog.close()
        }

        function onStatusMessage(msg, isGood) {
            if (!isGood) {
                reconnectDialog.close()
            }
        }
    }

    Connections {
        target: VescIf.bleDevice()

        function onBleError(info) {
            reconnectDialog.close()
        }
    }

    Dialog {
        id: firmwareDialog
        closePolicy: Popup.CloseOnEscape
        modal: true
        focus: true
        title: qsTr("Update Firmware")

        // Landscape phones: over the app bars too, only inside the safe area
        readonly property bool fullWindow: metrics.phoneLandscape
        parent: fullWindow ? Overlay.overlay : topItem.dialogParent
        x: fullWindow ? metrics.left : 0
        y: fullWindow ? metrics.top : 0
        width: parent.width - (fullWindow ? metrics.left + metrics.right : 0)
        height: parent.height - (fullWindow ? metrics.top + metrics.bottom : 0)
        leftInset: fullWindow ? -metrics.left : 0
        rightInset: fullWindow ? -metrics.right : 0
        topInset: fullWindow ? -metrics.top : 0
        bottomInset: fullWindow ? -metrics.bottom : 0

        Overlay.modal: Rectangle {
            color: Utility.getAppHexColor("overlay")
        }

        background: Rectangle {
            color: Utility.getAppHexColor("darkBackground")
        }

        contentItem: FwUpdate {
            id: fwUpdate
            localId: topItem.localId
            anchors.fill: parent
            anchors.topMargin: firmwareDialog.header.height
        }

        header: PageHeader {
            title: firmwareDialog.title
            onCloseClicked: firmwareDialog.close()
        }
    }

    SheetDialog {
        id: filesDialog
        title: metrics.phoneLandscape ? "" : qsTr("Device Files")
        iconSource: "qrc" + Utility.getThemePath() + "icons/Open Folder-96.png"
        fullHeight: true
        sheetWidth: Math.min(parentWidth, metrics.tablet ? 1000 : 640)

        DeviceFileBrowser {
            anchors.fill: parent
        }
    }

    SheetDialog {
        id: packageDialog
        title: metrics.phoneLandscape ? "" : qsTr("Package Store")
        iconSource: "qrc" + Utility.getThemePath() + "icons/Package-96.png"
        fullHeight: true
        sheetWidth: Math.min(parentWidth, metrics.tablet ? 1000 : 640)

        Packages {
            anchors.fill: parent
            dialogParent: topItem.dialogParent
        }
    }
}
