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
import Qt.labs.platform 1.1

// For hardware UIs in older firmware, such as Luna, that show it to pick the log folder. It
// opens the same folder dialog as the log settings instead.
Item {
    property bool showDotAndDotDot: false
    property string folder: ""
    signal dirSelected(string fileName)

    onVisibleChanged: {
        if (visible) {
            visible = false
            folderDialog.open()
        }
    }

    FolderDialog {
        id: folderDialog
        title: "Please choose a folder"
        onAccepted: dirSelected(folderDialog.folder.toString())
    }
}
