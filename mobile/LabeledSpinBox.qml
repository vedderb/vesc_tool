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
import QtQuick.Layouts
import Vedder.vesc.utility 1.0

// Number input with a caption above it
ColumnLayout {
    property alias label: caption.text
    property alias decimals: box.decimals
    property alias realValue: box.realValue
    property alias realFrom: box.realFrom
    property alias realTo: box.realTo
    property alias realStepSize: box.realStepSize
    property alias suffix: box.suffix
    property alias labelFont: caption.font

    spacing: 4

    Text {
        id: caption
        Layout.fillWidth: true
        elide: Text.ElideRight
        color: Utility.getAppHexColor("normalText")
        font.pointSize: 11
    }

    DoubleSpinBox {
        id: box
        Layout.fillWidth: true
    }
}
