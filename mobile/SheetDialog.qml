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
import QtQuick.Layouts
import Vedder.vesc.utility 1.0

// Bottom sheet with optional icon, title and accept/reject buttons
Dialog {
    id: sheet
    UiMetrics { id: metrics; item: sheet.parent }

    property string iconSource: ""
    property string acceptText: ""
    property string rejectText: acceptText === "" ? qsTr("Close") : qsTr("Cancel")
    property bool acceptEnabled: true
    property bool fullHeight: false
    // Above 0 the sheet is a full height panel right of the parent. The parent has to leave room for it
    property real dockWidth: 0
    // A centred card with the desktop buttons instead of a bottom sheet
    property bool card: false
    // Moves the sheet down. Animated and dragged instead of y so that the y binding stays in effect
    property real slide: 0
    // Shared dialogs acquire a parent when they are shown.
    readonly property real parentWidth: parent ? parent.width : 0
    readonly property real parentHeight: parent ? parent.height : 0
    readonly property real maxSheetHeight: Math.max(0, parentHeight - metrics.top - 40)
    // Safe area under the sheet, none when docked or when a centred sheet is clear of it
    // (from sheetWidth, as reading width gives a binding loop through the padding)
    property real sheetWidth: Math.max(0, Math.min(parentWidth - (card ? 10 : 0), 640))
    property real insetLeft: dockWidth > 0 ? 0 : Math.max(0, metrics.left - (parentWidth - sheetWidth) / 2)
    property real insetRight: dockWidth > 0 ? 0 : Math.max(0, metrics.right - (parentWidth - sheetWidth) / 2)

    parent: Overlay.overlay
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: dockWidth > 0 ? dockWidth : sheetWidth
    height: dockWidth > 0 ? parentHeight : fullHeight ? maxSheetHeight : Math.min(implicitHeight, maxSheetHeight)
    x: dockWidth > 0 ? parentWidth : (parentWidth - width) / 2
    y: (card ? (parentHeight - height) / 2 : parentHeight - height) + slide
    leftPadding: 16 + sheet.insetLeft
    rightPadding: 16 + sheet.insetRight
    topPadding: 4
    bottomPadding: footer.visible ? 0 : 16 + metrics.bottom

    Overlay.modal: Rectangle {
        color: Utility.getAppHexColor("overlay")
    }

    // iOS keeps the keyboard and the view offset otherwise
    onAboutToHide: Qt.inputMethod.hide()

    enter: Transition {
        NumberAnimation { property: "slide"; from: sheet.card ? 20 : sheet.height; to: 0; duration: 200; easing.type: Easing.OutCubic }
    }

    exit: Transition {
        NumberAnimation { property: "slide"; to: sheet.card ? 20 : sheet.height; duration: 150; easing.type: Easing.InCubic }
    }

    NumberAnimation {
        id: slideBack
        target: sheet
        property: "slide"
        to: 0
        duration: 150
    }

    background: Rectangle {
        color: Utility.getAppHexColor("cardBackground")
        border.color: Utility.getAppHexColor(sheet.card ? "line" : "raisedBackground")
        radius: Utility.squareCorners ? 0 : sheet.card ? 10 : 0
        topLeftRadius: Utility.squareCorners || sheet.dockWidth > 0 ? 0 : sheet.card ? 10 : 20
        topRightRadius: Utility.squareCorners || sheet.dockWidth > 0 ? 0 : sheet.card ? 10 : 20
    }

    Binding {
        target: sheet
        property: "font.pointSize"
        when: sheet.card
        value: 12
    }

    header: ColumnLayout {
        spacing: 0

        // Dragging the header down closes the sheet like Escape does
        DragHandler {
            id: closeDrag
            target: null
            margin: 15
            enabled: sheet.dockWidth === 0 && !sheet.card && (sheet.closePolicy & Popup.CloseOnEscape)
            onActiveTranslationChanged: sheet.slide = Math.max(activeTranslation.y, 0)
            onActiveChanged: {
                if (!active && sheet.opened) {
                    if (sheet.slide > sheet.height / 4) {
                        sheet.reject()
                    } else {
                        slideBack.start()
                    }
                }
            }
        }

        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 10
            visible: closeDrag.enabled
            width: 36
            height: 4
            radius: Utility.squareCorners ? 0 : 2
            color: Utility.getAppHexColor("disabledText")
        }

        RowLayout {
            Layout.margins: 16
            Layout.leftMargin: 16 + sheet.insetLeft
            Layout.bottomMargin: 8
            spacing: 12
            visible: sheet.title !== ""

            Rectangle {
                visible: sheet.iconSource !== ""
                width: 40
                height: 40
                radius: Utility.squareCorners ? 0 : 12
                color: Utility.getAppHexColor("raisedBackground")

                Image {
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    source: sheet.iconSource
                    smooth: true
                }
            }

            Label {
                Layout.fillWidth: true
                text: sheet.title
                wrapMode: Text.Wrap
                font.pointSize: sheet.card ? 14 : 15
                font.weight: Font.Medium
                color: Utility.getAppHexColor("titleText")
            }
        }
    }

    footer: RowLayout {
        visible: sheet.acceptText !== "" || sheet.rejectText !== ""
        spacing: 10

        Item {
            visible: sheet.card
            Layout.fillWidth: true
        }

        UiControls.Button {
            id: rejectButton
            Layout.fillWidth: !sheet.card
            Layout.preferredWidth: sheet.card ? Math.max(110, implicitContentWidth + 32) : -1
            Layout.preferredHeight: sheet.card ? 32 : -1
            Layout.leftMargin: 16 + sheet.insetLeft
            Layout.rightMargin: sheet.acceptText === "" ? 16 + sheet.insetRight : 0
            Layout.topMargin: 12
            Layout.bottomMargin: 12 + metrics.bottom
            topInset: sheet.card ? 0 : 6
            bottomInset: topInset
            visible: text !== ""
            text: sheet.rejectText
            flat: true
            onClicked: sheet.reject()

            Binding {
                target: rejectButton
                property: "background"
                when: sheet.card
                value: Rectangle {
                    radius: Utility.squareCorners ? 0 : 8
                    color: Utility.getAppHexColor(rejectButton.hovered ? "raisedBackground" : "wellBackground")
                    border.color: Utility.getAppHexColor("lineStrong")
                }
            }
        }

        UiControls.Button {
            id: acceptButton
            Layout.fillWidth: !sheet.card
            Layout.preferredWidth: sheet.card ? Math.max(110, implicitContentWidth + 32) : -1
            Layout.preferredHeight: sheet.card ? 32 : -1
            Layout.rightMargin: 16 + sheet.insetRight
            Layout.leftMargin: sheet.rejectText === "" ? 16 + sheet.insetLeft : 0
            Layout.topMargin: 12
            Layout.bottomMargin: 12 + metrics.bottom
            topInset: sheet.card ? 0 : 6
            bottomInset: topInset
            visible: text !== ""
            enabled: sheet.acceptEnabled
            text: sheet.acceptText
            highlighted: true
            onClicked: sheet.accept()

            Binding {
                target: acceptButton
                property: "background"
                when: sheet.card
                value: Rectangle {
                    radius: Utility.squareCorners ? 0 : 8
                    color: Utility.getAppHexColor(acceptButton.hovered ? "accent" : "accentFill")
                    opacity: acceptButton.enabled ? 1 : 0.4
                }
            }
        }
    }
}
