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

.pragma library

// Description of a fault from its name, like FAULT_CODE_DRV
function faultDescription(commands, utility, name) {
    for (var code = 1; commands.faultToStr(code) !== "Unknown fault"; code++) {
        if (commands.faultToStr(code) === name) return utility.faultToDescription(code)
    }
    return ""
}

function fwString(params) {
    return params.major + "." + ("0" + params.minor).slice(-2)
}

// The app folder is shown as Vesc Tool in the Files app on iOS
function displayPath(path) {
    var ind = path.indexOf("/Documents/")
    if (Qt.platform.os !== "ios" || ind < 0) {
        return path
    }
    return "Files › Vesc Tool › " + path.slice(ind + 11).split("/").join(" › ")
}

function timeAgo(time) {
    var minutes = Math.round((Date.now() - time) / 60000)
    return minutes < 2 ? qsTr("just now") :
           minutes < 60 ? qsTr("%1 min ago").arg(minutes) :
           minutes < 2880 ? qsTr("%1 h ago").arg(Math.round(minutes / 60)) :
                            qsTr("%1 days ago").arg(Math.round(minutes / 1440))
}

function countdown(seconds) {
    return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
}
