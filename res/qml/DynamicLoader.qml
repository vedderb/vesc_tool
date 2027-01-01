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

import QtQuick 2.7
import QtQuick.Controls 2.0
import QtQuick.Layouts 1.3
import QtQuick.Controls.Material 2.2
import Vedder.vesc.utility 1.0

import "qrc:/mobile/DeviceUi.js" as DeviceUi

Item {
    // Keep the inset names available to older package and hardware UIs.
    property int notchLeft: 0
    property int notchRight: 0
    property int notchBot: 0
    property int notchTop: 0

    Rectangle {
        anchors.fill: parent
        color: Material.background
    }

    ColumnLayout {
        anchors.fill: parent

        TabBar {
            id: tabBar
            Layout.fillWidth: true
            implicitWidth: 0
            clip: true
            visible: false

            background: Rectangle {
                opacity: 1
                color: Utility.getAppHexColor("lightBackground")
            }

            TabButton {
                text: "Test"
            }
        }

        SwipeView {
            id: swipeView
            currentIndex: tabBar.currentIndex
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            visible: false
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            id: container
            objectName: "container"
            property var tabBarItem: tabBar
            property var swipeViewItem: swipeView
        }
    }

    Connections {
        target: QmlUi

        // The QML is created as its file, if it has one, for relative URLs in
        // it to resolve.
        function onReloadQml(str, fileUrl) {
            Qt.createQmlObject(str, container, fileUrl ? fileUrl : "myCode");
        }
    }

    // Device UIs and multi-file UIs are loaded from a URL, see DeviceUi.js.
    // Only some of the objects set as QmlUi have this signal.
    Connections {
        target: QmlUi
        ignoreUnknownSignals: true

        function onReloadQmlUrl(url) {
            try {
                DeviceUi.create(url, container, "UI")
            } catch (e) {
                console.error(e.message)
            }
        }
    }
}
