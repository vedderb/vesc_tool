/*
    Copyright 2019 Benjamin Vedder	benjamin@vedder.se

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

import QtQuick 2.7
import QtQuick.Controls 2.10
import QtQuick.Layouts

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.utility 1.0

Item {
    id: settingsPage
    UiMetrics { id: metrics; item: settingsPage }
    property var rideSession: null
    property bool mLastDarkMode: false
    property var dialogParent: Overlay.overlay

    function openDialog() {
        mLastDarkMode = Utility.isDarkMode()
        dialog.open()
    }

    component SettingSwitch: UiControls.SwitchDelegate {
        id: control
        property string hint: ""

        Layout.fillWidth: true

        contentItem: Item {
            implicitHeight: labels.implicitHeight

            Column {
                id: labels
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - control.indicator.width - control.spacing
                spacing: 2

                Text {
                    width: parent.width
                    text: control.text
                    color: Utility.getAppHexColor("titleText")
                    wrapMode: Text.WordWrap
                }

                Text {
                    width: parent.width
                    visible: control.hint !== ""
                    text: control.hint
                    font.pointSize: 9
                    color: Utility.getAppHexColor("normalText")
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    component SettingGroup: Rectangle {
        default property alias content: groupColumn.data

        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        implicitHeight: groupColumn.implicitHeight
        radius: Utility.squareCorners ? 0 : 12
        color: Utility.getAppHexColor("cardBackground")
        border.color: Utility.getAppHexColor("raisedBackground")

        ColumnLayout {
            id: groupColumn
            width: parent.width
            spacing: 0
        }
    }

    Dialog {
        id: dialog
        modal: true
        focus: true
        title: "VESC Tool Settings"

        Overlay.modal: Rectangle {
            color: Utility.getAppHexColor("overlay")
        }

        // Landscape phones: over the app bars too, only inside the safe area
        readonly property bool fullWindow: metrics.phoneLandscape
        parent: fullWindow ? Overlay.overlay : dialogParent
        x: fullWindow ? metrics.left : 0
        y: fullWindow ? metrics.top : 0
        width: parent.width - (fullWindow ? metrics.left + metrics.right : 0)
        height: parent.height - (fullWindow ? metrics.top + metrics.bottom : 0)
        leftInset: fullWindow ? -metrics.left : 0
        rightInset: fullWindow ? -metrics.right : 0
        topInset: fullWindow ? -metrics.top : 0
        bottomInset: fullWindow ? -metrics.bottom : 0
        closePolicy: Popup.CloseOnEscape
        leftPadding: 14
        rightPadding: 14
        topPadding: 0

        background: Rectangle {
            color: Utility.getAppHexColor("darkBackground")
        }

        header: PageHeader {
            title: dialog.title
            onCloseClicked: dialog.close()
        }

        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth

            GridLayout {
                width: parent.width
                flow: GridLayout.TopToBottom
                // Header and group pairs must stay in one column, so rows is even. Two columns on tablets and in landscape
                rows: 2 * Math.ceil(children.length / (metrics.tablet || metrics.horizontal ? 4 : 2))
                uniformCellWidths: true
                columnSpacing: 14
                rowSpacing: 8

                SectionHeader {
                    text: "Units"
                }

                SettingGroup {
                    SettingSwitch {
                        id: imperialBox
                        text: "Use Imperial Units"
                        hint: qsTr("Speed and distance in mph and miles")
                        checked: VescIf.useImperialUnits()
                    }

                    SettingSwitch {
                        id: negativeSpeedBox
                        text: "Use Negative Speed"
                        hint: qsTr("Show reverse as negative speed")
                        checked: VescIf.speedGaugeUseNegativeValues()
                    }
                }

                SectionHeader {
                    text: "Display"
                }

                SettingGroup {
                    SettingSwitch {
                        id: darkModeBox
                        text: "Use Dark Mode"
                        hint: qsTr("Applies after restart")
                        checked: Utility.isDarkMode()
                        onCheckedChanged: {
                            Utility.setDarkMode(checked)
                        }
                    }

                    SettingSwitch {
                        id: squareCornersBox
                        text: qsTr("Square Corners")
                        checked: Utility.squareCorners
                        onToggled: Utility.squareCorners = checked
                    }

                    SettingSwitch {
                        id: wrapTabsBox
                        text: qsTr("Wrap parameter tabs")
                        hint: qsTr("All tabs of a parameter group on several rows instead of one sliding row")
                        checked: VescIf.wrapSubgroupTabs()
                    }

                    SettingSwitch {
                        id: screenOnBox
                        text: "Keep Screen On"
                        checked: VescIf.keepScreenOn()
                        visible: Qt.platform.os !== "ios"
                        enabled: Qt.platform.os !== "ios"
                    }

                    SettingSwitch {
                        id: screenRotBox
                        text: "Allow Screen Rotation"
                        checked: VescIf.getAllowScreenRotation()
                        visible: Qt.platform.os !== "ios"
                        enabled: Qt.platform.os !== "ios"
                    }
                }

                SectionHeader {
                    text: "Connection"
                }

                SettingGroup {
                    SettingSwitch {
                        id: reconnectLastCanBox
                        text: "Reconnect CAN on connect"
                        checked: VescIf.reconnectLastCan()
                    }

                    SettingSwitch {
                        id: scanCanConnectBox
                        text: "Scan CAN on connect"
                        checked: VescIf.scanCanOnConnect()
                    }

                    SettingSwitch {
                        id: bleHighPriorityBox
                        text: "Faster Bluetooth connection"
                        hint: qsTr("Uses more battery")
                        checked: VescIf.bleAlwaysHighPriority()
                        visible: Qt.platform.os === "android"
                        enabled: Qt.platform.os === "android"
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: reconnectLastCanBox.leftPadding
                        Layout.rightMargin: reconnectLastCanBox.rightPadding
                        Layout.topMargin: reconnectLastCanBox.topPadding
                        Layout.bottomMargin: reconnectLastCanBox.bottomPadding

                        Column {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                width: parent.width
                                text: qsTr("Reconnect window")
                                color: Utility.getAppHexColor("titleText")
                                wrapMode: Text.WordWrap
                            }

                            Text {
                                width: parent.width
                                text: Qt.platform.os === "android" ?
                                          qsTr("How long to wait for the board after the link drops. In the background this needs the ride display.") :
                                          qsTr("How long to wait for the board after the link drops")
                                font.pointSize: 9
                                color: Utility.getAppHexColor("normalText")
                                wrapMode: Text.WordWrap
                            }
                        }

                        UiControls.ComboBox {
                            id: bleReconnectBox
                            Binding on background {
                                when: Utility.squareCorners
                                value: InputBackground {}
                            }
                            model: [1, 5, 15, 30, 60].map(m => ({text: qsTr("%1 min").arg(m), value: m}))
                            textRole: "text"
                            valueRole: "value"
                            currentIndex: indexOfValue(VescIf.bleReconnectMinutes())
                        }
                    }

                    SettingSwitch {
                        visible: rideSession !== null && rideSession.supported
                        text: qsTr("Ride display on connect")
                        hint: Qt.platform.os === "android" ? qsTr("Notification with speed, battery and trip") :
                                                             qsTr("Live Activity with speed, battery and trip")
                        checked: rideSession !== null && rideSession.autoStart
                        onToggled: rideSession.autoStart = checked
                    }
                }

                SectionHeader {
                    text: "Scripting"
                }

                SettingGroup {
                    SettingSwitch {
                        id: compileLispBox
                        text: "Compile LispBM to bytecode"
                        hint: qsTr("Faster scripts and packages, when the firmware supports it")
                        checked: VescIf.compileLisp()
                    }
                }

                SectionHeader {
                    text: "Custom UI & Notifications"
                }

                SettingGroup {
                    SettingSwitch {
                        id: qmlUiBox
                        text: "Load QML UI on Connect"
                        checked: VescIf.getLoadQmlUiOnConnect()
                    }

                    SettingSwitch {
                        id: qmlUiAskBox
                        text: "Ask before loading QML UI"
                        hint: qsTr("Code from the device is not verified")
                        checked: VescIf.askQmlLoad()
                    }

                    SettingSwitch {
                        id: qmlUiShowBox
                        text: "Switch to QML UI on Connect"
                        checked: VescIf.showQmlUiOnConnect()
                    }

                    SettingSwitch {
                        id: fwUpdateAvailableBox
                        text: "Show firmware update message"
                        checked: VescIf.showFwUpdateAvailable()
                    }
                }

                SectionHeader {
                    text: "Storage"
                }

                SettingGroup {
                    ItemDelegate {
                        Layout.fillWidth: true
                        onClicked: cachedFiles.open()

                        contentItem: Text {
                            text: qsTr("Cached Files")
                            color: Utility.getAppHexColor("titleText")
                        }
                    }
                }
            }
        }

        onOpened: {
            imperialBox.checked = VescIf.useImperialUnits()
            negativeSpeedBox.checked = VescIf.speedGaugeUseNegativeValues()
            wrapTabsBox.checked = VescIf.wrapSubgroupTabs()
            screenOnBox.checked = VescIf.keepScreenOn()
            screenRotBox.checked = VescIf.getAllowScreenRotation()
            qmlUiBox.checked = VescIf.getLoadQmlUiOnConnect()
            qmlUiAskBox.checked = VescIf.askQmlLoad()
            qmlUiShowBox.checked = VescIf.showQmlUiOnConnect()
            reconnectLastCanBox.checked = VescIf.reconnectLastCan()
            compileLispBox.checked = VescIf.compileLisp()
            scanCanConnectBox.checked = VescIf.scanCanOnConnect()
            bleHighPriorityBox.checked = VescIf.bleAlwaysHighPriority()
            bleReconnectBox.currentIndex = bleReconnectBox.indexOfValue(VescIf.bleReconnectMinutes())
            fwUpdateAvailableBox.checked = VescIf.showFwUpdateAvailable()
        }

        onClosed: {
            VescIf.setUseImperialUnits(imperialBox.checked)
            VescIf.setSpeedGaugeUseNegativeValues(negativeSpeedBox.checked)
            VescIf.setWrapSubgroupTabs(wrapTabsBox.checked)
            VescIf.setKeepScreenOn(screenOnBox.checked)
            VescIf.setAllowScreenRotation(screenRotBox.checked)
            VescIf.setLoadQmlUiOnConnect(qmlUiBox.checked)
            VescIf.setAskQmlLoad(qmlUiAskBox.checked)
            VescIf.setShowQmlUiOnConnect(qmlUiShowBox.checked)
            VescIf.setReconnectLastCan(reconnectLastCanBox.checked)
            VescIf.setCompileLisp(compileLispBox.checked)
            VescIf.setScanCanOnConnect(scanCanConnectBox.checked)
            VescIf.setBleAlwaysHighPriority(bleHighPriorityBox.checked)
            VescIf.setBleReconnectMinutes(bleReconnectBox.currentValue)
            VescIf.setShowFwUpdateAvailable(fwUpdateAvailableBox.checked)
            VescIf.storeSettings()

            Utility.keepScreenOn(VescIf.keepScreenOn())

            if (VescIf.useWakeLock()) {
                VescIf.setWakeLock(VescIf.isPortConnected())
            }

            if (Utility.isDarkMode() !== mLastDarkMode) {
                darkChangedDialog.open()
            }

            VescIf.commands().emitEmptySetupValues()
        }
    }

    CachedFiles {
        id: cachedFiles
    }

    SheetDialog {
        id: darkChangedDialog
        acceptText: qsTr("Quit now")
        rejectText: qsTr("Later")
        title: "Theme Changed"

        Text {
            id: detectRlLabel
            color: Utility.getAppHexColor("lightText")
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text:
                "The theme has been changed. This requires restarting VESC Tool to take effect. " +
                "Do you want to close VESC Tool now?"
        }

        onAccepted: {
            Qt.quit()
        }
    }
}
