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
import Vedder.vesc.utility 1.0

// Chips in one sliding row that fades out at an edge with more chips beyond it
Item {
    id: chipRow
    property alias model: list.model
    property alias delegate: list.delegate
    property alias currentIndex: list.currentIndex
    // At its ends a ListView leaves the swipe to the SwipeView around it, which then turns the page. The one with
    // the SwipeView has to keep it still while this is true.
    readonly property bool held: finger.active

    implicitHeight: 44

    ListView {
        id: list
        anchors.fill: parent
        orientation: ListView.Horizontal
        spacing: 6
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 200
    }

    component EdgeFade: Rectangle {
        property color leftColor: "transparent"
        property color rightColor: "transparent"

        // Only over the pills, as the row reaches over what is above and below it
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        height: 32
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: leftColor }
            GradientStop { position: 1.0; color: rightColor }
        }
    }

    EdgeFade {
        visible: list.contentX - list.originX > 1
        leftColor: Utility.getAppHexColor("darkBackground")
        rightColor: Qt.alpha(leftColor, 0)
    }

    EdgeFade {
        anchors.right: parent.right
        visible: list.contentX - list.originX + list.width < list.contentWidth - 1
        leftColor: Qt.alpha(rightColor, 0)
        rightColor: Utility.getAppHexColor("darkBackground")
    }

    // Above the chips, as they would keep the press to themselves
    Item {
        anchors.fill: parent

        PointHandler {
            id: finger
        }
    }
}
