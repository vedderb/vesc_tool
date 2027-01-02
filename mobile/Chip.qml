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
import QtQuick.Controls.Material
import Vedder.vesc.utility 1.0

AbstractButton {
    id: chip
    property string iconSource: ""
    property bool dot: false
    property color tint: Material.accent
    property color tintText: Utility.getAppHexColor("accentText")
    property bool tinted: false
    readonly property bool colored: checked || tinted
    // The size of the tab pills of the desktop
    property bool small: false

    // 44 pt touch target around the 32 pt pill, chips in tight rows set topInset to 0
    topInset: 6
    bottomInset: topInset
    implicitHeight: (small ? 24 : 32) + topInset + bottomInset
    implicitWidth: row.implicitWidth + 24
    focusPolicy: Qt.NoFocus

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            // The text of the font sits a pixel high in its line
            anchors.verticalCenterOffset: chip.small ? 1 : 0
            spacing: 6

            Image {
                anchors.verticalCenter: parent.verticalCenter
                width: chip.small ? 14 : 16
                height: width
                visible: chip.iconSource !== ""
                source: chip.iconSource
                smooth: true
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                // As wide as the checked label, so checking does not move the chips after it
                width: Math.max(implicitWidth, Math.ceil(checkedMetrics.advanceWidth))
                horizontalAlignment: Text.AlignHCenter
                text: chip.text
                color: chip.colored ? chip.tintText : Utility.getAppHexColor("lightText")
                font.family: chip.font.family
                font.weight: chip.checked ? Font.Medium : Font.Normal

                Binding on font.pointSize {
                    when: chip.small
                    value: 12
                }

                TextMetrics {
                    id: checkedMetrics
                    font.family: chip.font.family
                    font.weight: Font.Medium
                    text: chip.text
                }
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 6
                radius: 3
                visible: chip.dot
                color: Material.accent
            }
        }
    }

    background: Rectangle {
        radius: height / 2
        color: chip.colored ? Qt.alpha(chip.tint, 0.12) : Utility.getAppHexColor("cardBackground")
        border.width: chip.checked && !chip.small ? 1.5 : 1
        border.color: chip.checked ? chip.tint : chip.tinted ? Qt.alpha(chip.tint, 0.4) :
                                                              Utility.getAppHexColor("lightestBackground")

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Utility.getAppHexColor("titleText")
            opacity: chip.pressed ? 0.12 : chip.hovered ? 0.06 : 0
        }
    }
}
