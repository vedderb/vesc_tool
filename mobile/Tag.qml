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
import QtQuick.Controls.Material
import Vedder.vesc.utility 1.0

// A read-only label
Rectangle {
    id: tag
    property alias text: label.text
    property bool tinted: false

    implicitWidth: label.implicitWidth + 16
    implicitHeight: 24
    radius: 5
    color: tinted ? Qt.alpha(Material.accent, 0.16) : Utility.getAppHexColor("raisedBackground")

    Text {
        id: label
        anchors.centerIn: parent
        color: Utility.getAppHexColor(tag.tinted ? "accentText" : "lightText")
    }
}
