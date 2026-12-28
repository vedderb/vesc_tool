/*
    Copyright 2022 - 2025 Benjamin Vedder	benjamin@vedder.se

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
import Vedder.vesc.codeloader 1.0

Item {
    id: appPageItem
    UiMetrics { id: metrics; item: appPageItem }

    property var dialogParent: Overlay.overlay
    property ConfigParams mAppConf: VescIf.appConfig()
    property Commands mCommands: VescIf.commands()
    property var mPkgs: []
    // Wide enough to show the selected package beside the list
    readonly property bool split: metrics.tablet && width >= 700
    property int selectedInd: -1
    property bool installing: false
    property bool installCancelled: false

    onSplitChanged: installFromPathDialog.close()

    function updateArchive() {
        disableDialog()
        workaroundTimerDl.start()
    }

    Timer {
        id: workaroundTimerDl
        interval: 0
        repeat: false
        running: false
        onTriggered: {
            reloadArchive()
        }
    }

    CodeLoader {
        id: mLoader
        Component.onCompleted: {
            mLoader.setVesc(VescIf)
        }
    }

    Component.onCompleted: {
        reloadArchive()
    }

    function reloadArchive() {
        pkgModel.clear()
        mPkgs = mLoader.reloadPackageArchive()

        var filter = filterInput.displayText

        for (var i = 0;i < mPkgs.length;i++) {
            if (filter.length === 0  || mPkgs[i].name.toLowerCase().indexOf(filter.toLowerCase()) !== -1) {
                if (!mPkgs[i].isLibrary && mLoader.shouldShowPackage(mPkgs[i])) {
                    pkgModel.append({"pkgName": mPkgs[i].name,
                                        "pkgDescription": descriptionLine(mPkgs[i]),
                                        "ind": i})
                }
            }
        }

        // Refresh the detail pane for the new archive or device
        if (split && selectedInd >= 0) {
            selectedInd = mPkgs.findIndex(p => p.name === workaroundTimerInstall.pkg.name)
            if (selectedInd >= 0) {
                openPkgDialog(mPkgs[selectedInd], selectedInd)
            } else {
                workaroundTimerInstall.pkg = []
            }
        }

        enableDialog()
    }

    // First text line of the description, shown under the package name
    function descriptionLine(pkg) {
        var desc = pkg.description_md !== "" ? pkg.description_md : pkg.description
        if (desc.toUpperCase().includes("<!DOCTYPE HTML")) {
            return ""
        }

        // Skips headings, HTML, images, links and code on their own line
        var line = desc.split("\n").map(l => l.trim()).find(l => /^[^#<!\[`]/.test(l))
        return line ? line.replace(/\[([^\]]*)\]\([^)]*\)/g, "$1").replace(/[*`]/g, "") : ""
    }

    // Phone landscape: the buttons beside the search field, to leave the height to the list
    GridLayout {
        id: column
        anchors.fill: parent
        anchors.rightMargin: split ? parent.width - 320 : 0
        rowSpacing: 8
        columnSpacing: 8

        ListModel {
            id: pkgModel
        }

        InputField {
            id: filterInput
            Layout.row: 0
            Layout.column: 0
            Layout.fillWidth: true
            placeholderText: qsTr("Search packages")
            inputMethodHints: Qt.ImhNoPredictiveText
            onDisplayTextChanged: reloadArchive()
        }

        ListView {
            id: pkgList
            Layout.row: 1
            Layout.column: 0
            Layout.columnSpan: metrics.phoneLandscape ? 2 : 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            focus: true
            clip: true

            Text {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: pkgModel.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("No packages loaded. Update the archive to download the package list.")
                color: Utility.getAppHexColor("disabledText")
            }

            Component {
                id: pkgDelegate

                ItemDelegate {
                    width: pkgList.width
                    highlighted: split && ind === selectedInd
                    onClicked: {
                        openPkgDialog(mPkgs[ind], ind)
                    }

                    background: Rectangle {
                        radius: 10
                        color: highlighted ? Qt.alpha(Material.accent, 0.12) :
                               down ? Qt.alpha(Material.foreground, 0.08) : "transparent"
                    }

                    contentItem: RowLayout {
                        spacing: 11

                        Rectangle {
                            Layout.preferredWidth: 40
                            Layout.preferredHeight: 40
                            radius: 12
                            color: Utility.getAppHexColor("raisedBackground")

                            Image {
                                anchors.centerIn: parent
                                width: 24
                                height: 24
                                source: typeof mPkgs[ind] !== "undefined" ? mPkgs[ind].iconSrc() :
                                                                            "qrc" + Utility.getThemePath() + "icons/Package-96.png"
                                smooth: true
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                Layout.fillWidth: true
                                text: pkgName
                                elide: Text.ElideRight
                                color: Utility.getAppHexColor(highlighted ? "accentText" : "lightText")
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: text !== ""
                                text: pkgDescription
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.pointSize: 9
                                color: Utility.getAppHexColor("normalText")
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: Utility.getAppHexColor("lightestBackground")
                    }
                }
            }

            model: pkgModel
            delegate: pkgDelegate
        }

        RowLayout {
            Layout.row: metrics.phoneLandscape ? 0 : 2
            Layout.column: metrics.phoneLandscape ? 1 : 0
            Layout.fillWidth: true

            Button {
                text: "Update Archive"
                Layout.fillWidth: true
                highlighted: true
                onClicked: {
                    disableDialog()
                    workaroundTimerArchive.start()
                }

                Timer {
                    id: workaroundTimerArchive
                    interval: 0
                    repeat: false
                    running: false
                    onTriggered: {
                        mLoader.downloadPackageArchive()
                        reloadArchive()
                        enableDialog()
                    }
                }
            }

            Button {
                text: "Uninstall Current"
                Layout.fillWidth: true
                flat: true
                onClicked: {
                    disableDialog()
                    workaroundTimerUninstall.start()
                }

                Timer {
                    id: workaroundTimerUninstall
                    interval: 0
                    repeat: false
                    running: false
                    onTriggered: {
                        var resLisp = mLoader.lispErase(16)
                        var resQml = mLoader.qmlErase(16)
                        Utility.sleepWithEventLoop(500)

                        if (resLisp || resQml) {
                            VescIf.reloadFirmware()
                        }

                        enableDialog()

                        if (resLisp && resQml) {
                            VescIf.emitMessageDialog("Uninstall Package",
                                                     "Uninstallation Done!",
                                                     true, false)
                        }
                    }
                }
            }

            Button {
                Layout.preferredWidth: 56
                text: "..."
                onClicked: menu.open()

                BottomMenu {
                    id: menu

                    MenuEntry {
                        text: "Install from file..."
                        iconFile: "Open Folder-96.png"
                        onTriggered: {
                            if (Utility.requestFilePermission()) {
                                fileDialogLoad.close()
                                fileDialogLoad.open()
                            } else {
                                VescIf.emitMessageDialog(
                                            "File Permissions",
                                            "Unable to request file system permission.",
                                            false, false)
                            }
                        }

                        FileDialog {
                            id: fileDialogLoad
                            title: "Please choose a file"
                            fileMode: FileDialog.OpenFile
                            nameFilters: ["*"]

                            onAccepted: {
                                var pkg = mLoader.unpackVescPackageFromPath(selectedFile.toString())

                                if (!pkg.loadOk) {
                                    return
                                }

                                openPkgDialog(pkg)
                            }

                            onRejected: {
                                close()
                                parent.forceActiveFocus()
                            }
                        }
                    }
                }
            }
        }
    }

    Item {
        id: detailPane
        anchors.left: column.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.leftMargin: 16
        visible: split

        Text {
            anchors.centerIn: parent
            visible: !installContent.visible
            text: qsTr("Select a package")
            color: Utility.getAppHexColor("disabledText")
        }
    }

    // HERE install
    function openPkgDialog(pkg, ind) {
        installFromPathDialog.iconSource = pkg.iconSrc()
        installPkgCompatibleText.visible = !mLoader.shouldShowPackage(pkg)
        workaroundTimerInstall.pkg = pkg
        installFromPathText.showDescription()

        if (split && ind !== selectedInd) {
            vescDialogScroll.contentItem.contentY = 0
        }

        selectedInd = ind ?? -1

        if (!split) {
            installFromPathDialog.open()
        }
    }

    function disableDialog() {
        dlDialog.open()
        column.enabled = false
    }

    function enableDialog() {
        if (installing) return
        dlDialog.close()
        column.enabled = true
    }

    BusyDialog {
        id: dlDialog
        title: "Processing..."
        spinner: !installing
        cancelText: "Cancel"

        onRejected: {
            installCancelled = true
            mLoader.abortDownloadUpload()
        }

        ProgressBar {
            id: installProgress
            visible: installing
            Layout.fillWidth: true
            indeterminate: to === 0
        }
    }

    SheetDialog {
        title: "Install Package"

        id: installFromPathDialog
        iconSource: "qrc" + Utility.getThemePath() + "icons/Package-96.png"
        rejectText: ""

        ColumnLayout {
            id: installContent
            parent: split ? detailPane : installFromPathDialog.contentItem
            anchors.fill: parent
            visible: !split || workaroundTimerInstall.pkg.compressedData !== undefined

            ScrollView {
                id: vescDialogScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth

                // Not a Text, as Qt 6.12 can crash when it draws a long one again
                TextEdit {
                    id: installFromPathText
                    color: {color = Utility.getAppHexColor("lightText")}
                    readOnly: true
                    selectByMouse: false
                    activeFocusOnPress: false
                    width: vescDialogScroll.availableWidth
                    wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                    textFormat: TextEdit.RichText

                    property bool hasImages: false

                    function showDescription() {
                        // The package is an empty list when none is open
                        if (workaroundTimerInstall.pkg.compressedData !== undefined) {
                            // Not sharper than twice the size, as all images of the page are in memory at once
                            hasImages = Utility.showDescription(installFromPathText, workaroundTimerInstall.pkg,
                                                                Math.min(Screen.devicePixelRatio, 2))
                        }
                    }

                    // The images are made for the width of the text
                    onWidthChanged: if (hasImages) Qt.callLater(showDescription)
                    onLinkActivated: {
                        Qt.openUrlExternally(link)
                    }
                }
            }

            WarningBanner {
                id: installPkgCompatibleText
                visible: false
                Layout.fillWidth: true
                text: qsTr("This package is NOT compatible with the connected device. " +
                           "Install it only if you know what you are doing!")
            }

            RowLayout {
                Layout.fillWidth: true

                Button {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 500
                    highlighted: true
                    text: "Install Package"

                    onClicked: {
                        installing = true
                        installCancelled = false
                        installProgress.to = 0
                        installProgress.value = 0
                        disableDialog()
                        installFromPathDialog.close()
                        workaroundTimerInstall.start()
                    }
                }

                Button {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 500
                    visible: !split
                    flat: true
                    text: "Cancel"

                    onClicked: {
                        installFromPathDialog.close()
                    }
                }
            }

            Timer {
                property var pkg: []
                id: workaroundTimerInstall
                interval: 0
                repeat: false
                running: false
                onTriggered: {
                    var ok = mLoader.installVescPackage(pkg.compressedData)
                    installing = false
                    enableDialog()
                    if (ok) {
                        VescIf.emitMessageDialog("Install Package",
                                                 "Installation Done!",
                                                 true, false)
                    } else {
                        if (!installCancelled) {
                            VescIf.emitMessageDialog("Install Package",
                                                     "Installation failed",
                                                     false, false)
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: mLoader

        function onPkgInstallProgress(bytes, bytesTotal) {
            installProgress.to = bytesTotal
            installProgress.value = bytes
        }
    }

    Connections {
        target: VescIf

        function onCachedFileRemoved(name) {
            if (name === "vesc_pkg_all.rcc") {
                reloadArchive()
            }
        }

        function onPortConnectedChanged() {
            if (!VescIf.isPortConnected()) {
                reloadArchive()
            }
        }

        function onCustomConfigLoadDone() {
            reloadArchive()
        }
    }
}
