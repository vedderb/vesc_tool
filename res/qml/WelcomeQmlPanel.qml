/*
    Copyright 2021 Benjamin Vedder	benjamin@vedder.se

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
import QtQuick.Layouts 1.3
import QtQuick.Window 2.2

import Vedder.vesc.utility 1.0

import "qrc:/mobile"

Item {
    id: container
    width: 100

    // Full screen iPhone X workaround:
    property int notchLeft: 0
    property int notchRight: 0
    property int notchBot: 0
    property int notchTop: 0
    // Set by PageWelcome: the window is compact and the header is lower
    property bool compact: false
    // The main window takes no input outside this panel while a wizard is open
    readonly property bool wizardOpen: focWizard.opened || inputWizard.opened || imuWizard.opened || multiSettings.opened || bleSetupDialog.opened
    onWizardOpenChanged: QmlUi.wizardOpenChanged(wizardOpen)

    // Globals that the mobile components expect from mobile/main.qml
    property bool mainIsHorizontal: container.width > container.height
    property bool mainIsTablet: container.width >= 700 && Math.min(Screen.width, Screen.height) >= 600
    readonly property bool phoneLandscape: mainIsHorizontal && !mainIsTablet
    readonly property var rideSession: null
    property real rtVin: welcomeStart.vin
    property string lastDeviceAddr: ""
    property string lastDeviceName: ""
    property string lastDeviceIcon: "icons/Connected-96.png"
    property real lastDeviceTime: 0
    property int reconnectLeft: 0
    readonly property string reconnectLeftText: Math.floor(reconnectLeft / 60) + ":" + String(reconnectLeft % 60).padStart(2, "0")

    function faultDescription(name) {
        for (var code = 1; VescIf.commands().faultToStr(code) !== "Unknown fault"; code++) {
            if (VescIf.commands().faultToStr(code) === name) return Utility.faultToDescription(code)
        }
        return ""
    }

    function timeAgo(time) {
        var minutes = Math.round((Date.now() - time) / 60000)
        return minutes < 2 ? qsTr("just now") :
               minutes < 60 ? qsTr("%1 min ago").arg(minutes) :
               minutes < 2880 ? qsTr("%1 h ago").arg(Math.round(minutes / 60)) :
                                qsTr("%1 days ago").arg(Math.round(minutes / 1440))
    }

    function displayPath(path) {
        return path
    }

    function showToast(text, detail) {
        VescIf.emitStatusMessage(text + ": " + detail, true)
    }

    function setupMotors() {
        if (!VescIf.isPortConnected()) {
            VescIf.emitMessageDialog("Setup motors FOC",
                                     "Not connected. Please connect in order to run the FOC wizard.",
                                     false, false)
        } else {
            focWizard.openDialog()
        }
    }

    function setupInput() {
        if (!VescIf.isPortConnected()) {
            VescIf.emitMessageDialog("Setup Input",
                                     "Not connected. Please connect in order to run the input wizard.",
                                     false, false)
        } else {
            inputWizard.openDialog()
        }
    }

    function nrfQuickPair() {
        if (!VescIf.isPortConnected()) {
            VescIf.emitMessageDialog("NRF Quick Pair",
                                     "You are not connected to a device. Please connect in order " +
                                     "to quick pair an NRF-based remote.", false, false)
        } else {
            QmlUi.showNrfPair()
        }
    }

    function dirSetup() {
        if (!VescIf.isPortConnected()) {
            VescIf.emitMessageDialog("Directions",
                                     "You are not connected to a device. Please connect in order " +
                                     "to map directions.", false, false)
        } else {
            QmlUi.showDirSetup()
        }
    }

    function openMultiSettings() {
        multiSettings.openDialog()
    }

    function openWizardIMU() {
        imuWizard.openDialog()
    }

    function openBleSetup() {
        if (!VescIf.isPortConnected()) {
            VescIf.emitMessageDialog("BLE Setup",
                                     "You are not connected to a device.", false, false)
        } else {
            if (VescIf.getLastFwRxParams().nrfNameSupported &&
                    VescIf.getLastFwRxParams().nrfPinSupported) {
                bleSetupDialog.openDialog()
            } else {
                VescIf.emitMessageDialog("BLE Setup",
                                         "The BLE module does not support setup. You can try " +
                                         "updating the firmware on it from the SWD programmer page.",
                                         false, false)
            }
        }
    }

    // The wizards and tools open in this column instead of across the whole page
    Item {
        id: dialogArea
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width, 650)
        height: parent.height
    }

    // The motor and IMU wizards are wide and low, so that their lists keep the height
    Item {
        id: wideDialogArea
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width, 1000)
        height: parent.height
    }

    SetupWizardFoc {
        id: focWizard
        desktop: true
        dialogParent: wideDialogArea
    }

    SetupWizardInput {
        id: inputWizard
        desktop: true
        isHorizontal: mainIsHorizontal
        dialogParent: wideDialogArea
    }

    SetupWizardIMU {
        id: imuWizard
        desktop: true
        dialogParent: wideDialogArea
    }

    MultiSettings {
        id: multiSettings
        dialogParent: dialogArea
    }

    BleSetupDialog {
        id: bleSetupDialog
        dialogParent: dialogArea
    }

    Rectangle {
        anchors.fill: parent
        color: Utility.getAppHexColor("darkBackground")
    }

    component HeaderTab: TabButton {
        id: headerTab
        width: implicitWidth
        // Marks a tab whose page comes from the connected hardware or app
        property string badge: ""
        implicitWidth: tabRow.implicitWidth + 24
        implicitHeight: TabBar.tabBar ? TabBar.tabBar.height : 37
        padding: 0
        hoverEnabled: true

        contentItem: Item {
            Row {
                id: tabRow
                anchors.centerIn: parent
                // The text of the font sits a pixel high in its line
                anchors.verticalCenterOffset: 1
                spacing: 6

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: headerTab.text
                    font.pointSize: 12
                    font.weight: headerTab.checked ? Font.Medium : Font.Normal
                    color: Utility.getAppHexColor(headerTab.checked ? "accentText" : headerTab.hovered ? "titleText" : "lightText")
                }

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: headerTab.badge !== ""
                    width: badgeText.implicitWidth + 9
                    height: 16
                    radius: 4
                    color: "transparent"
                    border.color: Qt.alpha(Utility.getAppHexColor("infoText"), 0.4)

                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: headerTab.badge
                        font.pointSize: 9
                        font.weight: Font.Medium
                        font.letterSpacing: 0.7
                        color: Utility.getAppHexColor("infoText")
                    }
                }
            }
        }

        // A pill, as the tabs of the other pages
        background: Item {
            Rectangle {
                anchors.centerIn: parent
                width: parent.width
                height: parent.height - (parent.height < 32 ? 8 : 12)
                radius: height / 2
                color: Utility.getAppHexColor(headerTab.checked ? "accentDim" : "cardBackground")
                border.color: Utility.getAppHexColor(headerTab.checked ? "accent" : "lightestBackground")
            }
        }
    }

    ColumnLayout {
        id: gaugeColumn
        anchors.fill: parent
        spacing: 0

        Item {
            id: header
            Layout.fillWidth: true
            // The tab row of the other pages starts at the top of the page, 4 above this panel. The header ends
            // where that row ends, the title and the tabs are centered on it and the line after the title is 2
            // higher, as on those pages.
            Layout.preferredHeight: compact ? 26 : 34

            Text {
                id: pageTitle
                x: compact ? 9 : 14
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -2
                text: qsTr("Welcome & Wizards")
                font.pointSize: compact ? 12 : 14
                font.weight: Font.Medium
                color: Utility.getAppHexColor("titleText")
            }

            Rectangle {
                id: titleDivider
                anchors.left: pageTitle.right
                anchors.leftMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -4
                width: 1
                height: 18
                color: Utility.getAppHexColor("lineStrong")
            }

            TabBar {
                id: tabBar
                anchors.left: titleDivider.right
                anchors.leftMargin: 16
                anchors.right: parent.right
                y: -4
                height: parent.height + 4
                spacing: 6
                clip: true
                // The open tab is a pill, without the bar of the style under it
                Material.accent: "transparent"

                onCurrentIndexChanged: {
                    if (swipeView.currentIndex !== currentIndex) {
                        swipeView.setCurrentIndex(currentIndex)
                    }
                }

                background: Item {}

                Repeater {
                    id: rep
                    model: ["Start", "RT Data", "Profiles", "LogView"]

                    HeaderTab {
                        text: modelData
                    }
                }
            }
        }

        Rectangle {
            id: headerRule
            Layout.fillWidth: true
            Layout.leftMargin: compact ? 3 : 8
            Layout.rightMargin: compact ? 3 : 8
            height: 1
            color: Utility.getAppHexColor("line")
        }

        HeaderTab {
            id: uiHwButton
            visible: uiHwPage.visible
            text: "HwUi"
            badge: "HW"
        }

        Page {
            id: uiHwPage
            visible: false

            Item {
                id: uiHw
                anchors.fill: parent
                property var tabBarItem: tabBar
                property var swipeViewItem: swipeView
            }
        }

        HeaderTab {
            id: uiAppButton
            visible: uiAppPage.visible
            text: "AppUi"
            badge: "APP"
        }

        Page {
            id: uiAppPage
            visible: false

            Item {
                id: uiApp
                anchors.fill: parent
                property var tabBarItem: tabBar
                property var swipeViewItem: swipeView
            }
        }

        SwipeView {
            id: swipeView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            // While the panel is resized the realtime page only follows when it is open, and otherwise when
            // the size stops changing, as painting its gauges with every step takes long
            property bool resizing: false
            onWidthChanged: { resizing = true; resizeTimer.restart() }
            onHeightChanged: { resizing = true; resizeTimer.restart() }

            // While it is resized the open page stays in place, instead of sliding back to it from where it was
            Component.onCompleted: {
                contentItem.highlightMoveDuration = Qt.binding(function() { return resizing ? 0 : 200 })
                swipeThroughScrollViews(swipeView)
                wheelPager.attach(swipeView)
            }

            onCurrentIndexChanged: {
                if (tabBar.currentIndex !== currentIndex) {
                    tabBar.setCurrentIndex(currentIndex)
                }
            }

            WelcomeStart {
                id: welcomeStart
                panel: container
            }

            Page {
                id: rtPage

                PageIndicator {
                    count: rtSwipeView.count
                    currentIndex: rtSwipeView.currentIndex
                    interactive: true
                    onCurrentIndexChanged: {
                        if (rtSwipeView.currentIndex !== currentIndex) {
                            rtSwipeView.setCurrentIndex(currentIndex)
                        }
                    }
                    anchors.left: parent.left
                    anchors.leftMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    rotation: 90
                    z: 2
                }

                SwipeView {
                    id: rtSwipeView
                    enabled: true
                    clip: true
                    currentIndex: 0
                    anchors.fill: swipeView.resizing && !rtPage.SwipeView.isCurrentItem ? undefined : parent
                    orientation: Qt.Vertical

                    Component.onCompleted: contentItem.highlightMoveDuration = Qt.binding(function() { return swipeView.resizing ? 0 : 200 })

                    Page {
                        Loader {
                            id: rtSetupLoader
                            property int layout: VescIf.rtDataLayout()
                            anchors.fill: parent
                            sourceComponent: layout === 1 ? rtModern : rtClassic

                            Connections {
                                target: VescIf
                                function onRtDataLayoutChanged(layout) {
                                    rtSetupLoader.layout = layout
                                }
                            }

                            Component {
                                id: rtClassic

                                RtDataSetup {
                                    anchors.fill: parent
                                    dialogParent: container
                                }
                            }

                            Component {
                                id: rtModern

                                RtDataModern {
                                    anchors.fill: parent
                                    // Clear of the page dots
                                    anchors.leftMargin: 16
                                }
                            }
                        }
                    }

                    Page {
                        StatPage {
                            anchors.fill: parent
                            anchors.margins: 20
                        }
                    }
                }
            }

            Page {
                Profiles {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    dialogParent: container
                }
            }

            Page {
                id: logViewPage
                // Loaded on the first visit, as the map takes a while. By url, so that the
                // rest of the panel does not wait for the map modules or depend on them.
                Loader {
                    anchors.fill: parent
                    active: logViewPage.SwipeView.isCurrentItem || status != Loader.Null
                    source: "qrc:/mobile/LogAnalysis.qml"
                }
            }
        }

    }

    Connections {
        target: VescIf
        function onPortConnectedChanged() {
            if (VescIf.isPortConnected()) {
                showQmlUiPending = true
                keepQmlUiPage = false
            } else {
                swipeView.setCurrentIndex(0)
            }
        }
    }

    WheelPager {
        id: wheelPager
    }

    Timer {
        id: resizeTimer
        interval: 150
        onTriggered: swipeView.resizing = false
    }

    // A ScrollView takes a mouse drag that starts on one of its controls and then does not move, as it only
    // scrolls with the wheel and scroll bars on the desktop, so the pages would not swipe. Touch is not affected.
    function swipeThroughScrollViews(item) {
        if (item instanceof ScrollView) {
            item.contentItem.acceptedButtons = Qt.NoButton
        }

        for (var i = 0; i < item.children.length; i++) {
            swipeThroughScrollViews(item.children[i])
        }
    }

    property var hwUiObj: 0
    property var appUiObj: 0
    property bool showQmlUiPending: false
    // A CAN device switch removes the UI page until the UI of the new device loads
    property bool keepQmlUiPage: false

    function updateHwAppUi () {
        if (hwUiObj != 0) {
            hwUiObj.destroy()
            hwUiObj = 0
        }

        if (appUiObj != 0) {
            appUiObj.destroy()
            appUiObj = 0
        }

        swipeView.interactive = true
        tabBar.visible = true
        tabBar.enabled = true
        header.visible = true
        headerRule.visible = true

        if (VescIf.isPortConnected() && VescIf.qmlHwLoaded()) {
            if (VescIf.getLastFwRxParams().qmlHwFullscreen) {
                swipeView.interactive = false
                tabBar.visible = false
                tabBar.enabled = false
                header.visible = false
                headerRule.visible = false
            }

            hwUiObj = Qt.createQmlObject(VescIf.qmlHw(), uiHw, "HwUi")
            swipeThroughScrollViews(hwUiObj)
            wheelPager.attach(hwUiObj)

            uiHwButton.text = "HwUi"
            if (hwUiObj.tabTitle) {
                uiHwButton.text = hwUiObj.tabTitle
            }

            uiHwButton.visible = true
            swipeView.insertItem(rep.count, uiHwPage)
            tabBar.insertItem(rep.count, uiHwButton)
            uiHwPage.visible = true
            if (VescIf.getLastFwRxParams().qmlHwFullscreen) {
                swipeView.setCurrentIndex(rep.count)
            }
        } else {
            uiHwPage.visible = false
            uiHwPage.parent = null
            uiHwButton.parent = null
        }

        if (VescIf.isPortConnected() && VescIf.qmlAppLoaded()) {
            if (VescIf.getLastFwRxParams().qmlAppFullscreen) {
                swipeView.interactive = false
                tabBar.visible = false
                tabBar.enabled = false
                header.visible = false
                headerRule.visible = false
            }

            appUiObj = Qt.createQmlObject(VescIf.qmlApp(), uiApp, "AppUi")
            swipeThroughScrollViews(appUiObj)
            wheelPager.attach(appUiObj)

            uiAppButton.text = "AppUi"
            if (appUiObj.tabTitle) {
                uiAppButton.text = appUiObj.tabTitle
            }

            uiAppButton.visible = true
            swipeView.insertItem(rep.count, uiAppPage)
            tabBar.insertItem(rep.count, uiAppButton)
            uiAppPage.visible = true
            if (VescIf.getLastFwRxParams().qmlAppFullscreen) {
                swipeView.setCurrentIndex(rep.count)
            }
        } else {
            uiAppPage.visible = false
            uiAppPage.parent = null
            uiAppButton.parent = null
        }

        if ((showQmlUiPending || keepQmlUiPage) && (uiAppPage.visible || uiHwPage.visible)) {
            // If not interactive, it's a fullscreen UI, switched to above
            if ((keepQmlUiPage || VescIf.showQmlUiOnConnect()) && swipeView.interactive) {
                swipeView.setCurrentIndex(rep.count)
            }
            showQmlUiPending = false
            keepQmlUiPage = false
        }
    }

    Connections {
        target: VescIf

        function onFwRxChanged(rx, limited) {
            if (!rx) {
                // Left set when the connected device has no UI
                showQmlUiPending = false
                keepQmlUiPage = swipeView.currentItem === uiHwPage || swipeView.currentItem === uiAppPage
            }
            updateHwAppUi()
        }

        function onQmlLoadDone() {
            // The QML on the Virtual VESC is from VESC Tool or uploaded by the user
            if (VescIf.askQmlLoad() && !VescIf.isVirtualConnected()) {
                qmlLoadDialog.open()
            } else {
                updateHwAppUi()
            }
        }
    }

    Dialog {
        id: qmlLoadDialog
        standardButtons: Dialog.Yes | Dialog.Cancel
        modal: true
        focus: true
        rightMargin: 10
        leftMargin: 10
        closePolicy: Popup.CloseOnEscape
        title: "Load Custom User Interface"

        Overlay.modal: Rectangle {
            color: "#AA000000"
        }

        parent: dialogArea
        y: parent.y + parent.height / 2 - height / 2
        width: parent.width - 20

        ColumnLayout {
            anchors.fill: parent

            Text {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Utility.getAppHexColor("lightText")
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WordWrap
                text:
                    "The hardware you are connecting to contains code that will alter the " +
                    "user interface of VESC Tool. This code has not been verified by the " +
                    "authors of VESC Tool and could contain bugs and security problems. \n\n" +
                    "Do you want to load this custom user interface?"
            }

            CheckBox {
                Layout.fillWidth: true
                id: qmlDoNotAskAgainBox
                text: "Load without asking"
            }

            CheckBox {
                Layout.fillWidth: true
                id: qmlShowOnConnectBox
                text: "Switch to this UI after connecting"
            }
        }

        onAboutToShow: qmlShowOnConnectBox.checked = VescIf.showQmlUiOnConnect()

        onAccepted: {
            VescIf.setShowQmlUiOnConnect(qmlShowOnConnectBox.checked)
            VescIf.setAskQmlLoad(!qmlDoNotAskAgainBox.checked)
            VescIf.storeSettings()
            updateHwAppUi()
        }

        onRejected: {
            VescIf.disconnectPort()
        }
    }
}
