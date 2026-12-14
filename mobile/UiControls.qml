/*
    Copyright 2026 VESC Tool contributors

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
import QtQuick.Controls as Controls
import QtQuick.Controls.Material
import Vedder.vesc.utility 1.0

// Use the Material controls and restore their own bindings when square corners are turned off.
QtObject {
    component Button: Controls.Button {
        Material.roundedScale: Utility.squareCorners ? Material.NotRounded : Material.FullScale
    }

    component RoundButton: Controls.RoundButton {
        Binding on radius {
            when: Utility.squareCorners
            value: 0
        }
    }

    component SquareIndicator: Binding {
        property: "radius"
        when: Utility.squareCorners
        value: 0
    }

    component Switch: Controls.Switch {
        id: control
        SquareIndicator { target: control.indicator }
    }

    component SwitchDelegate: Controls.SwitchDelegate {
        id: control
        SquareIndicator { target: control.indicator }
    }

    component CheckBox: Controls.CheckBox {
        id: control
        SquareIndicator { target: control.indicator }
    }

    component ComboBox: Controls.ComboBox {
        id: control
        SquareIndicator { target: control.popup.background }
    }
}
