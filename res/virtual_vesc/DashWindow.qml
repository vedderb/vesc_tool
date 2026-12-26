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

// The Virtual VESC serves this page as the QML UI of its hardware. It uses the
// sim terminal command, so everything here can also be done from the terminal.

import QtQuick

// The window with the display, see VirtualDisplay::setWindowOpen
Item {
    DashView {
        anchors.fill: parent
        anchors.margins: 10
        inWindow: true
        focus: true
    }
}
