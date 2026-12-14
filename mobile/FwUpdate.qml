/*
    Copyright 2017 - 2023 Benjamin Vedder	benjamin@vedder.se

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

import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Controls.Material
import QtQuick.Layouts 1.3
import QtQuick.Dialogs

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.configparams 1.0
import Vedder.vesc.utility 1.0
import "firmware"

Item {
    id: updater
    UiMetrics { id: metrics; item: updater }
    property int localId: -1
    property Commands mCommands: VescIf.commands()
    property ConfigParams mInfoConf: VescIf.infoConfig()
    property bool showUploadAllButton: true
    property int uploadStep: -1
    property real uploadStart: 0
    property real uploadStartProgress: 0
    property real etaUpdated: 0
    readonly property bool wide: metrics.tablet && width >= 900
    // In short desktop panels let the form scroll and open the changelog from the chip.
    readonly property bool showChangelog: wide || (metrics.tablet && height >= 660)
    anchors.fill: parent

    component FieldLabel: Text {
        Layout.topMargin: 4
        color: Utility.getAppHexColor("normalText")
        font.pointSize: 9
        font.letterSpacing: 0.5
        font.capitalization: Font.AllUppercase
    }

    component Note: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Utility.getAppHexColor("normalText")
    }

    component Card: Rectangle {
        default property alias content: cardColumn.data

        Layout.fillWidth: true
        implicitHeight: cardColumn.implicitHeight + 28
        radius: 12
        color: Utility.getAppHexColor("cardBackground")
        border.color: Utility.getAppHexColor("raisedBackground")

        ColumnLayout {
            id: cardColumn
            anchors.fill: parent
            anchors.margins: 14
            spacing: 6
        }
    }

    GridLayout {
        anchors.fill: parent
        rowSpacing: 0
        columnSpacing: 0
        columns: wide || metrics.phoneLandscape ? 2 : 1

        ScrollView {
            id: scroll
            Layout.fillWidth: !wide && !metrics.phoneLandscape
            Layout.fillHeight: wide || !showChangelog
            Layout.preferredWidth: metrics.phoneLandscape ? parent.width / 2 : 520
            Layout.rowSpan: metrics.phoneLandscape ? 2 : 1
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                x: 14
                width: scroll.availableWidth - 28
                spacing: 10

                // Installed and available firmware
                Card {
                    Layout.topMargin: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Rectangle {
                            width: 44
                            height: 44
                            radius: 12
                            color: Utility.getAppHexColor("raisedBackground")

                            Image {
                                anchors.centerIn: parent
                                width: 26
                                height: 26
                                source: "qrc" + Utility.getThemePath() + "icons/Electronics-96.png"
                            }
                        }

                        Repeater {
                            model: [[qsTr("Installed"), FirmwareSession.installed || "-"], [qsTr("Available"), FirmwareSession.latest]]

                            ColumnLayout {
                                visible: index === 0 || FirmwareSession.updateAvailable
                                spacing: 0

                                FieldLabel {
                                    Layout.topMargin: 0
                                    text: modelData[0]
                                }

                                Text {
                                    text: modelData[1]
                                    font.pointSize: 18
                                    font.weight: Font.Medium
                                    color: Utility.getAppHexColor(index === 0 ? "titleText" : "accentText")
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                        }

                        Chip {
                            visible: !updater.showChangelog
                            text: tinted ? qsTr("What's new") : qsTr("Changelog")
                            tinted: FirmwareSession.updateAvailable && FirmwareSession.isVesc
                            onClicked: VescIf.emitMessageDialog("Firmware Changelog", Utility.fwChangeLog(), true)
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        id: versionText
                        visible: text !== ""
                        color: Utility.getAppHexColor("normalText")
                        font.pointSize: 9
                        elide: Text.ElideRight
                    }
                }

                SegmentedBar {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    model: [qsTr("Included"), qsTr("Custom"), qsTr("Bootloader"), qsTr("Archive")]
                    currentIndex: swipeView.currentIndex
                    onActivated: function(index) { swipeView.currentIndex = index }
                }

                // The selected tab goes here, or beside the form in phone landscape
                ColumnLayout {
                    id: tabSlot
                    visible: !metrics.phoneLandscape
                    Layout.fillWidth: true
                }

                StackLayout {
                    id: swipeView
                    parent: metrics.phoneLandscape ? tabColumn : tabSlot
                    Layout.fillWidth: true
                    Layout.preferredHeight: children[currentIndex].implicitHeight

                    Card {
                        Text {
                            id: fwIncludedText
                            visible: false
                            Layout.fillWidth: true
                            textFormat: Text.RichText
                            color: Utility.getAppHexColor("lightText")
                            wrapMode: Text.WordWrap
                        }

                        ColumnLayout {
                            id: fwIncludedColumn
                            Layout.fillWidth: true
                            spacing: 6

                            FieldLabel {
                                text: "Hardware"
                            }

                            ComboBox {
                                id: hwBox
                                background: InputBackground {}
                                Layout.fillWidth: true

                                textRole: "key"
                                model: ListModel {
                                    id: hwItems
                                }

                                Component.onCompleted: {
                                    updateFwText()
                                }

                                onCurrentIndexChanged: {
                                    updateFws()
                                }

                                function updateFws() {
                                    if (hwItems.rowCount() === 0) {
                                        return
                                    }

                                    var fws = FirmwareSession.helper.getFirmwares(hwItems.get(hwBox.currentIndex).value, nonDefaultSwitch.checked)

                                    fwItems.clear()

                                    for (var name in fws) {
                                        if (name.toLowerCase().indexOf("vesc_default.bin") !== -1) {
                                            fwItems.insert(0, { key: name, value: fws[name] })
                                        } else {
                                            fwItems.append({ key: name, value: fws[name] })
                                        }
                                    }

                                    fwBox.currentIndex = 0
                                }
                            }

                            FieldLabel {
                                text: "Firmware"
                            }

                            ComboBox {
                                id: fwBox
                                background: InputBackground {}
                                Layout.fillWidth: true

                                textRole: "key"
                                model: ListModel {
                                    id: fwItems
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: qsTr("Show non-default firmwares")
                                        color: Utility.getAppHexColor("titleText")
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("Firmwares with non-default compilation options, such as no hardware limits")
                                        wrapMode: Text.WordWrap
                                        font.pointSize: 9
                                        color: Utility.getAppHexColor("normalText")
                                    }
                                }

                                Switch {
                                    id: nonDefaultSwitch
                                    onToggled: hwBox.updateFws()
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 4

                            Button {
                                id: latestUpdateButton
                                text: "Download Latest"
                                icon.source: "qrc" + Utility.getThemePath() + "icons/Download-96.png"

                                onClicked: {
                                    latestUpdateButton.enabled = false
                                    workaroundTimerDlLatest.start()
                                }

                                Timer {
                                    id: workaroundTimerDlLatest
                                    interval: 0
                                    repeat: false
                                    running: false
                                    onTriggered: {
                                        VescIf.downloadFwLatest()
                                        VescIf.downloadConfigs()
                                        FirmwareSession.reloadLatest()
                                        updateFwText()
                                        changelogText.text = Utility.fwChangeLog()
                                        latestUpdateButton.enabled = true
                                    }
                                }
                            }

                            ProgressBar {
                                id: dlProgLatest
                                Layout.fillWidth: true
                                visible: value > 0 && value < 1
                            }
                        }
                    }

                    Card {
                        FieldLabel {
                            Layout.topMargin: 0
                            text: "Custom File"
                        }

                        InputField {
                            id: customFwText
                            Layout.fillWidth: true
                            placeholderText: "Custom Firmware Path"
                        }

                        Button {
                            text: "Choose File..."
                            icon.source: "qrc" + Utility.getThemePath() + "icons/Open Folder-96.png"

                            onClicked: {
                                if (Utility.requestFilePermission()) {
                                    fileDialog.close()
                                    fileDialog.open()
                                } else {
                                    VescIf.emitMessageDialog(
                                                "File Permissions",
                                                "Unable to request file system permission.",
                                                false, false)
                                }
                            }
                        }

                        FileDialog {
                            id: fileDialog
                            title: "Choose a firmware file"
                            fileMode: FileDialog.OpenFile
                            nameFilters: ["*"]
                            onAccepted: {
                                customFwText.text = selectedFile
                                close()
                                parent.forceActiveFocus()
                            }
                            onRejected: {
                                close()
                                parent.forceActiveFocus()
                            }
                        }
                    }

                    Card {
                        Note {
                            visible: blItems.count === 0
                            text: qsTr("There is no bootloader for this hardware.")
                        }

                        FieldLabel {
                            Layout.topMargin: 0
                            visible: blItems.count > 0
                            text: "Hardware"
                        }

                        ComboBox {
                            id: blBox
                            background: InputBackground {}
                            Layout.fillWidth: true
                            visible: blItems.count > 0

                            textRole: "key"
                            model: ListModel {
                                id: blItems
                            }

                            Component.onCompleted: {
                                updateBl(VescIf.getLastFwRxParams())
                            }
                        }
                    }

                    Card {
                        Note {
                            visible: archVerItems.count === 0
                            text: qsTr("The firmware archive is not downloaded. It contains older firmware versions for most hardware.")
                        }

                        FieldLabel {
                            Layout.topMargin: 0
                            visible: archVerItems.count > 0
                            text: "Firmware Version"
                        }

                        ComboBox {
                            id: archVerBox
                            background: InputBackground {}
                            Layout.fillWidth: true
                            visible: archVerItems.count > 0
                            popup.bottomMargin: 100

                            textRole: "key"
                            model: ListModel {
                                id: archVerItems
                            }

                            Component.onCompleted: {
                                updateArch()
                            }

                            onCurrentIndexChanged: {
                                if (archVerItems.rowCount() === 0) {
                                    return
                                }

                                archFwItems.clear()
                                var fws = FirmwareSession.helper.getArchiveFirmwares(
                                            archVerItems.get(archVerBox.currentIndex).value,
                                            VescIf.getLastFwRxParams())

                                for (var name in fws) {
                                    archFwItems.append({ key: name, value: fws[name] })
                                }

                                archFwBox.currentIndex = 0
                            }
                        }

                        FieldLabel {
                            visible: archVerItems.count > 0
                            text: "File"
                        }

                        ComboBox {
                            id: archFwBox
                            background: InputBackground {}
                            Layout.fillWidth: true
                            visible: archVerItems.count > 0
                            popup.bottomMargin: 100

                            textRole: "key"
                            model: ListModel {
                                id: archFwItems
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 4

                            Button {
                                id: archUpdateButton
                                text: "Update Archive"
                                icon.source: "qrc" + Utility.getThemePath() + "icons/Download-96.png"

                                onClicked: {
                                    dlArchiveDialog.open()
                                }
                            }

                            ProgressBar {
                                id: dlProg
                                Layout.fillWidth: true
                                visible: value > 0 && value < 1
                            }
                        }

                        Text {
                            id: dlText
                            Layout.fillWidth: true
                            visible: text !== ""
                            wrapMode: Text.WordWrap
                            font.pointSize: 9
                            color: Utility.getAppHexColor("normalText")
                        }
                    }
                }

                Card {
                    visible: showUploadAllButton

                    RowLayout {
                        Layout.fillWidth: true

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                text: qsTr("Upload All: include CAN devices")
                                color: Utility.getAppHexColor("titleText")
                            }

                            Text {
                                Layout.fillWidth: true
                                text: qsTr("All devices must have the same hardware version")
                                wrapMode: Text.WordWrap
                                font.pointSize: 9
                                color: Utility.getAppHexColor("normalText")
                            }
                        }

                        Switch {
                            id: uploadAllButton
                        }
                    }
                }

                Card {
                    visible: uploadText.text !== qsTr("Not Uploading")

                    RowLayout {
                        spacing: 6

                        Repeater {
                            model: [qsTr("Erase"), qsTr("Upload"), qsTr("Reboot")]

                            Chip {
                                enabled: false
                                topInset: 0
                                checked: index === uploadStep
                                text: (index < uploadStep ? "\u2713 " : "") + modelData
                            }
                        }
                    }

                    ProgressBar {
                        id: uploadProgress
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                    }

                    RowLayout {
                        Layout.fillWidth: true

                        Text {
                            Layout.fillWidth: true
                            color: Utility.getAppHexColor("lightText")
                            id: uploadText
                            elide: Text.ElideRight
                            text: qsTr("Not Uploading")
                        }

                        Text {
                            id: etaText
                            color: Utility.getAppHexColor("normalText")
                        }
                    }
                }

                WarningBanner {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 12
                    visible: cancelButton.enabled
                    text: qsTr("Keep the app open and the VESC device powered on.")
                }
            }
        }

        // Changelog beside the form, or below it in portrait
        Card {
            visible: updater.showChangelog
            Layout.rowSpan: wide ? 2 : 1
            Layout.fillHeight: true
            // Not the height of the whole changelog, the form goes first
            Layout.preferredHeight: 200
            Layout.margins: 14
            Layout.topMargin: 12
            Layout.leftMargin: wide ? 0 : 14

            FieldLabel {
                text: qsTr("Changelog")
            }

            ScrollView {
                id: changelogScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true

                Text {
                    id: changelogText
                    width: changelogScroll.availableWidth
                    wrapMode: Text.Wrap
                    textFormat: Text.MarkdownText
                    color: Utility.getAppHexColor("lightText")
                    linkColor: Utility.getAppHexColor("lightAccent")
                    text: visible ? Utility.fwChangeLog() : ""
                    onLinkActivated: Qt.openUrlExternally(link)
                }
            }
        }

        // Phone landscape: the selected tab beside the form, above the buttons
        ScrollView {
            id: tabScroll
            visible: metrics.phoneLandscape
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            contentHeight: tabColumn.implicitHeight + 12
            clip: true

            ColumnLayout {
                id: tabColumn
                y: 12
                width: tabScroll.availableWidth - 14
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: wide ? scroll.Layout.preferredWidth - 28 : -1
            Layout.margins: 14
            Layout.leftMargin: metrics.phoneLandscape ? 0 : 14
            Layout.topMargin: 8

            Button {
                id: cancelButton
                text: qsTr("Cancel upload")
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                visible: enabled
                flat: true
                enabled: false

                onClicked: {
                    VescIf.fwUploadCancel()
                }
            }

            // The step to take next is highlighted: back up first, then upload
            Button {
                id: backupButton
                text: FirmwareSession.backedUp ? "✓ " + qsTr("Backed up") : qsTr("Back up configs")
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                visible: !cancelButton.visible
                enabled: FirmwareSession.canManageConfigs
                flat: FirmwareSession.backedUp
                highlighted: !FirmwareSession.backedUp
                onClicked: FirmwareSession.backup(updater.Overlay.overlay, updater.localId)
            }

            Button {
                id: uploadButton
                enabled: !FirmwareSession.uploading && !cancelButton.enabled
                text: uploadAllButton.checked && uploadAllButton.enabled && VescIf.getCanDevsLast().length > 0 ?
                          qsTr("Upload to %1 devices").arg(VescIf.getCanDevsLast().length + 1) : qsTr("Upload")
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                highlighted: FirmwareSession.backedUp || !backupButton.enabled

                onClicked: {
                    uploadFw(uploadAllButton.checked && uploadAllButton.enabled)
                }
            }
        }
    }

    SheetDialog {
        id: uploadDialog
        acceptText: qsTr("Upload")
        property bool fwdCan: false

        Text {
            color: Utility.getAppHexColor("lightText")
            id: uploadDialogLabel
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
        }

        onAccepted: {
            var path
            var bootloader = ""
            if (swipeView.currentIndex === 0) {
                path = fwItems.get(fwBox.currentIndex).value
                if (mCommands.getLimitedSupportsEraseBootloader() && blItems.count > 0) {
                    bootloader = blItems.get(blBox.currentIndex).value
                }
            } else if (swipeView.currentIndex === 1) {
                path = customFwText.text
            } else if (swipeView.currentIndex === 2) {
                path = blItems.get(blBox.currentIndex).value
            } else {
                path = archFwItems.get(archFwBox.currentIndex).value
            }

            FirmwareSession.upload(updater.Overlay.overlay, path, swipeView.currentIndex === 2,
                                   swipeView.currentIndex === 1 && Qt.platform.os !== "android", fwdCan, bootloader)
        }
    }

    SheetDialog {
        id: dlArchiveDialog
        acceptText: qsTr("Download")
        property bool fwdCan: false

        Text {
            color: Utility.getAppHexColor("lightText")
            text: "This is going do download a few 100 MB of old firmwares. Continue?"
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
        }

        onAccepted: {
            archUpdateButton.enabled = false
            workaroundTimerDl.start()
        }
    }

    Timer {
        id: workaroundTimerDl
        interval: 0
        repeat: false
        running: false
        onTriggered: {
            // dlArchive...
            VescIf.downloadFwArchive()
            updateArch(VescIf.getLastFwRxParams())
            archUpdateButton.enabled = true
        }
    }

    function updateHw(params) {
        var hws = FirmwareSession.helper.getHardwares(params, params.hw)

        hwItems.clear()
        fwItems.clear()

        for (var name in hws) {
            hwItems.append({ key: name, value: hws[name] })
        }

        hwBox.currentIndex = 0
        hwBox.updateFws()
    }

    function updateBl(params) {
        var bls = FirmwareSession.helper.getBootloaders(params, params.hw)

        blItems.clear()

        for (var name in bls) {
            if (name.indexOf("412") !== -1) {
                blItems.insert(0, { key: name, value: bls[name] })
            } else {
                blItems.append({ key: name, value: bls[name] })
            }
        }

        blBox.currentIndex = 0
    }

    function updateArch() {
        var fws = FirmwareSession.helper.getArchiveDirs()

        archVerItems.clear()
        archFwItems.clear()

        for (var name in fws) {
            archVerItems.append({ key: name, value: fws[name] })
        }

        archVerBox.currentIndex = 0
    }

    function uploadFw(fwdCan) {
        if (!VescIf.isPortConnected()) {
            VescIf.emitMessageDialog(
                        "Connection Error",
                        "Not connected to device. Please connect first.",
                        false)
            return
        }

        var msg = "CAREFUL: If you continue you will lose your package and all settings, are you sure " +
                  "you know what you're doing?\n\n" +
                  "This will upload new firmware to the connected device"
        var msgBl = "You are about to upload a bootloader to the connected device"

        var msgEnd = "."
        if (fwdCan) {
            msgEnd = ", as well as all devices found on the CAN-bus. \n\n" +
                    "WARNING: The upload all function should ONLY be used if all " +
                    "devices on the CAN-bus have the same hardware version. If that " +
                    "is not the case, you must upload firmware to the devices individually."
        } else if (VescIf.getCanDevsLast().length > 0) {
            msgEnd = ". The other devices on the CAN-bus are not included."
        }

        msg += msgEnd
        msgBl += msgEnd

        uploadDialog.fwdCan = fwdCan

        if (swipeView.currentIndex == 0) {
            if (fwItems.rowCount() === 0) {
                VescIf.emitMessageDialog(
                            "Upload Error",
                            "This version of VESC Tool does not include any firmware " +
                            "for your hardware version. You can either " +
                            "upload a custom file or look for a later version of VESC " +
                            "Tool that might support your hardware.",
                            false)
                return;
            }

            if (hwItems.rowCount() === 1) {
                uploadDialog.title = "Warning"

                if (VescIf.getFwSupportsConfiguration()) {
                    msg += "\n\n" +
                            "Uploading new firmware will clear all settings in the VESC firmware. " +
                            (FirmwareSession.backedUp ? "They are backed up, and you can restore them when you reconnect after the update." :
                                        "Cancel and use Back up configs first to keep them. You can then restore " +
                                        "them when you reconnect after the update.")
                } else {
                    msg += "\n\n" +
                            "Uploading new firmware will clear all settings on your device " +
                            "and you have to do the configuration again. Do you want to " +
                            "continue?"
                }

                uploadDialogLabel.text = msg
                uploadDialog.open()
            } else {
                uploadDialog.title = "Warning"
                uploadDialogLabel.text =
                        msg + "\n\n" +
                        "Uploading firmware for the wrong hardware version " +
                        "WILL damage the hardware. Are you sure that you have " +
                        "chosen the correct hardware version?"
                uploadDialog.open()
            }
        } else if (swipeView.currentIndex == 1) {
            if (customFwText.text.length > 0) {
                uploadDialog.title = "Warning"
                uploadDialogLabel.text =
                        msg + "\n\n" +
                        "Uploading firmware for the wrong hardware version " +
                        "WILL damage the hardware. Are you sure that you have " +
                        "chosen the correct hardware version?"
                uploadDialog.open()
            } else {
                VescIf.emitMessageDialog(
                            "Error",
                            "Please select a file",
                            false, false)
            }
        } else if (swipeView.currentIndex == 2) {
            if (blItems.rowCount() === 0) {
                VescIf.emitMessageDialog(
                            "Upload Error",
                            "This version of VESC Tool does not include any bootloader " +
                            "for your hardware version.",
                            false)
                return;
            }

            uploadDialog.title = "Warning"

            var msgBl2 = ""
            if (!mCommands.getLimitedSupportsEraseBootloader()) {
                msgBl2 = "If the device already has a bootloader this will destroy " +
                        "the bootloader and firmware updates cannot be done anymore. "
            }

            uploadDialogLabel.text =
                    msgBl + "\n\n" + msgBl2 +
                    "Do you want to continue?"
            uploadDialog.open()
        } else if (swipeView.currentIndex === 3) {
            if (archFwItems.rowCount() === 0) {
                VescIf.emitMessageDialog(
                            "Upload Error",
                            "This version of VESC Tool does not include the selected firmware " +
                            "for your hardware version. You can try to update the archive and see " +
                            "if it has been added since your last update.",
                            false)
                return;
            }

            uploadDialog.title = "Warning"

            msg += "\n\n" +
                    "Uploading new firmware will clear all settings on your device " +
                    "and you have to do the configuration again. Do you want to " +
                    "continue?"

            uploadDialogLabel.text = msg
            uploadDialog.open()
        }
    }

    Timer {
        interval: 100
        running: true
        repeat: true

        onTriggered: {
            uploadAllButton.enabled = mCommands.getLimitedSupportsFwdAllCan() &&
                    !mCommands.getSendCan() && VescIf.getFwUploadProgress() < 0

            if (!VescIf.isPortConnected()) {
                versionText.text = ""
            }
        }
    }

    Connections {
        target: VescIf

        function onFwUploadStatus(status, progress, isOngoing) {
            if (isOngoing) {
                uploadText.text = status + " (" + parseFloat(progress * 100.0).toFixed(2) + " %)"
            } else {
                uploadText.text = status
            }

            if (status.startsWith("Uploading")) {
                if (uploadStep !== 1) {
                    uploadStart = Date.now()
                    uploadStartProgress = progress
                }
                uploadStep = 1
            } else if (status === "Upload done") {
                uploadStep = 2
            } else if (isOngoing) {
                uploadStep = 0
            } else if (status !== "Erase done") {
                uploadStep = -1
            }

            // Coarse and at most once per second, so the estimate reads calmly
            if (uploadStep !== 1) {
                etaText.text = ""
            } else if (progress > uploadStartProgress + 0.02 && Date.now() - etaUpdated > 1000) {
                var left = (Date.now() - uploadStart) * (1 - progress) / (progress - uploadStartProgress) / 1000
                etaText.text = left > 60 ? qsTr("\u2248 %1 min left").arg(Math.ceil(left / 60)) :
                                           qsTr("\u2248 %1 s left").arg(Math.ceil(left / 5) * 5)
                etaUpdated = Date.now()
            }

            uploadProgress.value = progress
            cancelButton.enabled = isOngoing
        }
    }

    Connections {
        target: VescIf

        function onFwRxChanged(rx, limited) {
            if (rx) {
                updateFwText()
            } else {
                uploadDialog.close()
            }
        }

        function onCachedFileRemoved(name) {
            if (name.startsWith("res_fw")) {
                updateFwText()
            }
        }

        function onFwArchiveDlProgress(msg, prog) {
            dlProg.value = prog
            dlText.text = msg
            dlProgLatest.value = prog
        }
    }

    function updateFwText() {
        var params = VescIf.getLastFwRxParams()

        updateHw(params)

        var dlText = FirmwareSession.helper.fwDlText(VescIf)
        fwIncludedText.text = dlText

        if (dlText.length > 0) {
            fwIncludedColumn.visible = false
            fwIncludedText.visible = true
        } else {
            fwIncludedText.visible = false
            fwIncludedColumn.visible = true
        }

        updateBl(params)
        updateArch()

        var testFwStr = "";
        var fwNameStr = "";

        if (params.isTestFw > 0) {
            testFwStr = " BETA " +  params.isTestFw
        }

        if (params.fwName !== "") {
            fwNameStr = " (" + params.fwName + ")"
        }

        versionText.text =
                "FW v" + params.major + "." + (1e5 + params.minor + '').slice(-2) + fwNameStr + testFwStr +
                " · HW " + params.hw + " · UUID " + Utility.uuid2Str(params.uuid, false) +
                " · LBM bytecode " + (params.lbmBcVersion > 0 ? "v" + params.lbmBcVersion : "no")
    }
}
