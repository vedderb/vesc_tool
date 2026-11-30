/*
    Copyright 2021 Benjamin Vedder	benjamin@vedder.se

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
import QtQuick.Layouts 1.3
import QtQuick.Controls.Material 2.2
import QtQuick.Window 2.2

import Vedder.vesc.utility 1.0
import "qrc:/mobile"

ApplicationWindow {
    id: mainWindow
    visible: true
    visibility: Window.Windowed
    width: 500
    height: 800
    title: qsTr("Motor Setup")

    // Full screen iPhone X workaround:
    property int notchLeft: 0
    property int notchRight: 0
    property int notchBot: 0
    property int notchTop: 0

    // Globals that the mobile components expect from mobile/main.qml
    property bool mainIsHorizontal: container.width > container.height
    property bool mainIsTablet: container.width >= 700 && Math.min(Screen.width, Screen.height) >= 600
    readonly property bool phoneLandscape: mainIsHorizontal && !mainIsTablet
    readonly property var rideSession: null
    property real rtVin: 0
    property string lastDeviceAddr: ""
    property string lastDeviceName: ""
    property string lastDeviceIcon: "icons/Connected-96.png"
    property real lastDeviceTime: 0

    Component.onCompleted: {
        x = Screen.width / 2 - width / 2
        y = Screen.height / 2 - height / 2

        if (!VescIf.isPortConnected()) {
            close()
            VescIf.emitMessageDialog("Setup motors FOC",
                                     "Not connected. Please connect in order to run the FOC wizard.",
                                     false, false)
        }

        focWizard.openDialog()
    }

    SetupWizardFoc {
        id: focWizard
        onDialogClosed: close()
    }
}
