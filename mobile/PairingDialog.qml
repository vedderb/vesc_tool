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
import QtQuick.Layouts 1.3

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.configparams 1.0
import Vedder.vesc.utility 1.0

Item {
    property var dialogParent: Overlay.overlay

    function openDialog() {
        dialog.open()
        loadUuids()
    }

    function loadUuids() {
        pairModel.clear()
        var uuids = VescIf.getPairedUuids()
        for (var i = 0;i < uuids.length;i++) {
            pairModel.append({"uuid": uuids[i]})
        }
    }

    SheetDialog {
        property ConfigParams mAppConf: VescIf.appConfig()
        property Commands mCommands: VescIf.commands()

        id: dialog
        title: qsTr("Paired devices")
        rejectText: ""
        fullHeight: true

        ColumnLayout {
            anchors.fill: parent

            Text {
                id: text
                Layout.fillWidth: true
                color: Utility.getAppHexColor("normalText")
                text: qsTr("These are the devices paired to this instance of VESC Tool.")
                wrapMode: Text.WordWrap
            }

            ListModel {
                id: pairModel
            }

            ListView {
                id: pairList
                Layout.fillWidth: true
                Layout.fillHeight: true
                focus: true
                clip: true

                spacing: 5

                Text {
                    anchors.centerIn: parent
                    visible: pairModel.count === 0
                    text: qsTr("No paired devices")
                    color: Utility.getAppHexColor("disabledText")
                }

                Component {
                    id: pairDelegate

                    Rectangle {
                        property variant modelData: model

                        width: pairList.width
                        height: 60
                        color: "#30000000"
                        radius: Utility.squareCorners ? 0 : 5

                        RowLayout {
                            anchors.fill: parent
                            spacing: 10

                            Image {
                                id: image
                                fillMode: Image.PreserveAspectFit
                                mipmap: true
                                Layout.preferredWidth: 40
                                Layout.preferredHeight: 40
                                Layout.alignment: Qt.AlignVCenter
                                Layout.leftMargin: 10
                                source: "qrc:/res/icon.svg"
                            }

                            Text {
                                Layout.fillWidth: true
                                color: Utility.getAppHexColor("lightText")
                                text: uuid
                                wrapMode: Text.Wrap
                            }

                            UiControls.Button {
                                Layout.alignment: Qt.AlignVCenter
                                Layout.rightMargin: 10
                                text: "Delete"

                                onClicked: {
                                    deleteDialog.open()
                                }

                                SheetDialog {
                                    id: deleteDialog
                                    acceptText: qsTr("Delete")
                                    property int indexNow: 0
                                    title: "Delete paired device"

                                    Text {
                                        color: Utility.getAppHexColor("lightText")
                                        verticalAlignment: Text.AlignVCenter
                                        anchors.fill: parent
                                        wrapMode: Text.WordWrap
                                        text: "This is going to delete this device from the paired list. If that device " +
                                              "has the pairing flag set you won't be able to connect to it over BLE " +
                                              "any more. Are you sure?"
                                    }

                                    onAccepted: {
                                        VescIf.deletePairedUuid(uuid)
                                        VescIf.storeSettings()
                                    }
                                }
                            }
                        }
                    }
                }

                model: pairModel
                delegate: pairDelegate
            }

            RowLayout {
                Layout.fillWidth: true
                UiControls.Button {
                    Layout.preferredWidth: 50
                    Layout.fillWidth: true
                    text: "..."
                    onClicked: menu.open()

                    PopupMenu {
                        id: menu
                        width: 500

                        MenuEntry {
                            text: "Add current without pairing"
                            iconFile: "Plus Math-96.png"
                            onTriggered: {
                                if (VescIf.isPortConnected()) {
                                    VescIf.addPairedUuid(VescIf.getConnectedUuid());
                                    VescIf.storeSettings()
                                } else {
                                    VescIf.emitMessageDialog("Add UUID",
                                                             "You are not connected to a device. Connect in order to add it.",
                                                             false, false)
                                }
                            }
                        }

                        MenuEntry {
                            text: "Add from UUID"
                            iconFile: "icons8-edit-96.png"
                            onTriggered: {
                                uuidEnter.open()
                            }
                        }

                        MenuEntry {
                            text: "Unpair connected"
                            iconFile: "Delete-96.png"
                            onTriggered: {
                                if (VescIf.isPortConnected()) {
                                    if (mCommands.isLimitedMode()) {
                                        VescIf.emitMessageDialog("Unpair device",
                                                                 "The fiwmare must be updated to unpair this device.",
                                                                 false, false)
                                    } else {
                                        unpairConnectedDialog.open()
                                    }
                                } else {
                                    VescIf.emitMessageDialog("Unpair device",
                                                             "You are not connected to a device. Connect in order to unpair it.",
                                                             false, false)
                                }
                            }
                        }
                    }
                }

                UiControls.Button {
                    id: pairConnectedButton
                    text: "Pair device"
                    highlighted: true
                    Layout.fillWidth: true
                    onClicked: {
                        if (VescIf.isPortConnected()) {
                            if (mCommands.isLimitedMode()) {
                                VescIf.emitMessageDialog("Pair device",
                                                         "The fiwmare must be updated to pair this device.",
                                                         false, false)
                            } else {
                                pairConnectedDialog.open()
                            }
                        } else {
                            VescIf.emitMessageDialog("Pair device",
                                                     "You are not connected to a device. Connect in order to pair it.",
                                                     false, false)
                        }
                    }
                }

                UiControls.Button {
                    text: "Close"
                    Layout.fillWidth: true
                    onClicked: {
                        dialog.close()
                    }
                }
            }
        }
    }

    SheetDialog {
        id: pairConnectedDialog
        acceptText: qsTr("Pair")
        property int indexNow: 0
        title: "Pair connected device"

        Text {
            color: Utility.getAppHexColor("lightText")
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text: "This is going to pair the connected device with this instance of VESC Tool. VESC Tool instances " +
                  "that are not paired with this device will not be able to connect over bluetooth any more. Continue?"
        }

        onAccepted: {
            VescIf.addPairedUuid(VescIf.getConnectedUuid());
            VescIf.storeSettings()
            mAppConf.updateParamBool("pairing_done", true, null)
            mCommands.setAppConf()
            if (Utility.waitSignal(mCommands, "2ackReceived(QString)", 2000)) {
                VescIf.emitMessageDialog("Pairing Successful!",
                                         "Pairing is done! Please note the UUID if this device (or take a screenshot) in order " +
                                         "to add it to VESC Tool instances that are not paired in the future. The UUID is:\n" +
                                         VescIf.getConnectedUuid(),
                                         true, false)
            }
        }
    }

    SheetDialog {
        id: unpairConnectedDialog
        acceptText: qsTr("Unpair")
        property int indexNow: 0
        title: "Unpair connected device"

        Text {
            color: Utility.getAppHexColor("lightText")
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text: "This is going to unpair the connected device. Continue?"
        }

        onAccepted: {
            VescIf.deletePairedUuid(VescIf.getConnectedUuid());
            VescIf.storeSettings()
            mAppConf.updateParamBool("pairing_done", false, null)
            mCommands.setAppConf()
        }
    }

    SheetDialog {
        id: uuidEnter
        acceptText: qsTr("Add")
        title: "Add UUID"

        fullHeight: true

        Rectangle {
            anchors.fill: parent
            height: 20
            border.width: 2
            border.color: Utility.getAppHexColor("disabledText")
            color: Utility.getAppHexColor("lightBackground")
            radius: Utility.squareCorners ? 0 : 3
            TextInput {
                id: stringInput
                color: Utility.getAppHexColor("lightText")
                anchors.fill: parent
                anchors.margins: 7
                font.pointSize: 12
                focus: true
            }
        }

        onAccepted: {
            if (stringInput.text.length > 0) {
                VescIf.addPairedUuid(stringInput.text)
            }
        }
    }

    Connections {
        target: VescIf

        function onPairingListUpdated() {
            loadUuids()
        }
    }
}
