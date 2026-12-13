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
// Window in 2.0 is the QQuickWindow base type, also used by desktop QQuickWidgets.
import QtQuick 2.0 as Quick

// Use the window that contains this item, including when a page is embedded in a device UI.
QtObject {
    property Item item: null
    property Quick.Window window: item ? item.Window.window : null

    readonly property bool horizontal: window !== null && window.width > window.height
    readonly property bool tablet: window !== null && window.width >= 700 &&
                                   Math.min(window.Screen.width, window.Screen.height) >= 600
    readonly property bool phoneLandscape: horizontal && !tablet

    // On iOS the status bar and home indicator need less than the full safe area.
    // In landscape, keep the full inset on the camera side only.
    readonly property bool ios: Qt.platform.os === "ios"
    readonly property bool cameraLeft: window !== null && window.Screen.orientation === Qt.InvertedLandscapeOrientation
    readonly property int top: window ? window.SafeArea.margins.top * (ios ? 0.85 : 1) : 0
    readonly property int left: window ? window.SafeArea.margins.left * (ios && !cameraLeft ? 0.3 : 1) : 0
    readonly property int right: window ? window.SafeArea.margins.right * (ios && cameraLeft ? 0.3 : 1) : 0
    readonly property int bottom: window ? window.SafeArea.margins.bottom * (ios ? 0.6 : 1) : 0
}
