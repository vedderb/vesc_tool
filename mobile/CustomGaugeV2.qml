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
import Vedder.vesc.utility 1.0

Item {
    id: root
    property alias minimumValue: gauge.minimumValue
    property alias maximumValue: gauge.maximumValue
    property double value: 0
    property alias unitText: gauge.unitText
    property alias typeText: gauge.typeText
    property alias tickmarkSuffix: gauge.tickmarkSuffix
    property alias labelStep: gauge.labelStep
    property alias tickmarkScale: gauge.tickmarkScale
    property color traceColor: Utility.getAppHexColor("lightestBackground")
    property alias maxAngle: gauge.maxAngle
    property alias minAngle: gauge.minAngle

    CustomGauge {
        id: gauge
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height)
        value: Math.max(minimumValue, Math.min(maximumValue, root.value))
        maxAngle: 144
        minAngle: -144
    }
}
