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
import QtQuick.Dialogs
import QtQuick.Layouts

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.utility 1.0
import Vedder.vesc.devicefiles 1.0

// The files on the connected device. Also used in a window of its own on the desktop, see MainWindow.
Item {
    id: root

    property string dir: "/"
    property var files: []
    // Paths as keys, as the files are replaced on each refresh
    property var selected: ({})
    readonly property var selectedFiles: files.filter(f => selected[f.path])
    property bool connected: false
    // Older firmware does not send it
    property string space: ""
    readonly property bool touch: Qt.platform.os === "android" || Qt.platform.os === "ios"

    function refresh() {
        selected = {}
        connected = VescIf.isPortConnected()
        // Motor controllers do not answer, and waiting for that takes seconds
        files = connected && VescIf.getLastFwRxParams().hwTypeStr() !== "VESC" ? device.list(dir) : []
    }

    function openDir(path) {
        dir = path
        // Later, as listing blocks and the page has to show the new folder first
        Qt.callLater(refresh)
    }

    function toggle(path) {
        selected[path] = !selected[path]
        selectedChanged()
    }

    function sizeText(file) {
        return file.isDir ? qsTr("%1 items").arg(file.size) : Qt.locale().formattedDataSize(file.size)
    }

    function timeText(sec) {
        return sec < 60 ? qsTr("%1 s left").arg(sec) :
               sec < 3600 ? qsTr("%1 min %2 s left").arg(Math.floor(sec / 60)).arg(sec % 60) :
                            qsTr("%1 h %2 min left").arg(Math.floor(sec / 3600)).arg(Math.floor(sec / 60) % 60)
    }

    function showResult(title, error) {
        if (error !== "") {
            VescIf.emitMessageDialog(title, error, false, false)
        }
    }

    function startDownload() {
        var single = selectedFiles.length === 1 && !selectedFiles[0].isDir
        saveDialog.zip = !single
        saveDialog.name = single ? selectedFiles[0].name :
                                   "vesc_files_" + Qt.formatDateTime(new Date(), "yyyy-MM-dd_hh-mm-ss") + ".zip"
        saveDialog.currentFile = saveDialog.currentFolder + "/" + saveDialog.name
        saveDialog.open()
    }

    function askUpload(urls) {
        var names = device.fileNames(urls).filter(n => files.some(f => f.name.toLowerCase() === n.toLowerCase()))
        if (names.length > 0) {
            confirmDialog.ask(qsTr("Replace"), qsTr("These are already on the device and will be replaced:") + "\n\n" +
                              names.join("\n"), () => upload(urls))
        } else {
            upload(urls)
        }
    }

    function upload(urls) {
        showResult(qsTr("Upload"), device.upload(urls, dir))
        refresh()
    }

    function remove(paths) {
        showResult(qsTr("Delete"), device.remove(paths))
        refresh()
    }

    onVisibleChanged: {
        if (visible) {
            openDir(dir)
        } else {
            device.cancel()
        }
    }

    Connections {
        target: VescIf
        function onPortConnectedChanged() {
            device.deviceChanged()
            root.connected = VescIf.isPortConnected()
            root.dir = "/"
            root.files = []
            root.selected = {}
            root.space = ""
        }
        // Also after another CAN device was selected
        function onFwRxChanged(rx, limited) {
            root.space = ""
            if (rx && root.visible) {
                device.deviceChanged()
                reopen.start()
            }
        }
    }

    Timer {
        id: reopen
        interval: 500
        onTriggered: device.busy ? start() : root.openDir("/")
    }

    DeviceFiles {
        id: device
        commands: VescIf.commands()
        onBusyChanged: busy ? busyDialog.open() : busyDialog.close()
    }

    Connections {
        target: VescIf.commands()
        function onFileSpaceRx(freeKb, totalKb) {
            root.space = qsTr("%1 free of %2").arg(Qt.locale().formattedDataSize(freeKb * 1024)).
                    arg(Qt.locale().formattedDataSize(totalKb * 1024))
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Layout.fillWidth: true

            ToolButton {
                icon.source: "qrc" + Utility.getThemePath() + "icons/Up-96.png"
                enabled: root.dir !== "/"
                onClicked: root.openDir(root.dir.replace(/\/[^\/]*$/, "") || "/")
            }

            Label {
                Layout.fillWidth: true
                text: root.dir
                elide: Text.ElideLeft
                color: Utility.getAppHexColor("titleText")
            }

            ToolButton {
                text: root.selectedFiles.length > 0 ? qsTr("Select None") : qsTr("Select All")
                enabled: root.files.length > 0
                onClicked: {
                    var all = {}
                    if (root.selectedFiles.length === 0) {
                        root.files.forEach(f => all[f.path] = true)
                    }
                    root.selected = all
                }
            }

            ToolButton {
                icon.source: "qrc" + Utility.getThemePath() + "icons/Refresh-96.png"
                onClicked: root.refresh()
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: root.files
            ScrollBar.vertical: ScrollBar {}

            Label {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: list.count === 0 && !device.busy
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Utility.getAppHexColor("disabledText")
                text: !root.connected ? qsTr("Not connected") :
                      root.dir !== "/" ? qsTr("This folder is empty") :
                                         qsTr("No files. The selected device has no memory card, or it is empty.")
            }

            delegate: ItemDelegate {
                id: row
                required property var modelData
                width: ListView.view.width
                onClicked: modelData.isDir ? root.openDir(modelData.path) : root.toggle(modelData.path)

                contentItem: RowLayout {
                    spacing: 12

                    Image {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        source: "qrc" + Utility.getThemePath() + (row.modelData.isDir ? "icons/Open Folder-96.png" :
                                row.modelData.name.toLowerCase().endsWith(".csv") ? "icons/Line Chart-96.png" : "icons/Save-96.png")
                    }

                    Label {
                        Layout.fillWidth: true
                        text: row.modelData.name
                        elide: Text.ElideMiddle
                        color: Utility.getAppHexColor("titleText")
                    }

                    Label {
                        text: root.sizeText(row.modelData)
                        color: Utility.getAppHexColor("normalText")
                    }

                    CheckBox {
                        checked: Boolean(root.selected[row.modelData.path])
                        onClicked: root.toggle(row.modelData.path)
                    }
                }
            }

            DropArea {
                id: drop
                anchors.fill: parent
                enabled: !root.touch && root.connected && !device.busy
                onEntered: (drag) => drag.accepted = drag.hasUrls
                onDropped: (drop) => {
                    // Later, as the program that the files come from waits until this returns
                    var urls = drop.urls
                    Qt.callLater(root.askUpload, urls)
                }
            }

            Rectangle {
                anchors.fill: parent
                visible: drop.containsDrag
                color: Utility.getAppHexColor("overlay")
                border.color: Utility.getAppHexColor("lightAccent")
                border.width: 2
                radius: 8

                Label {
                    anchors.centerIn: parent
                    text: qsTr("Upload to %1").arg(root.dir)
                    color: Utility.getAppHexColor("titleText")
                }
            }
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            visible: root.space !== ""
            text: root.space
            color: Utility.getAppHexColor("normalText")
        }

        GridLayout {
            Layout.fillWidth: true
            columns: root.width > 600 ? 5 : 2
            enabled: root.connected

            Button {
                Layout.fillWidth: true
                text: root.selectedFiles.length > 1 ? qsTr("Download as ZIP") : qsTr("Download")
                enabled: root.selectedFiles.length > 0
                onClicked: root.startDownload()
            }

            Button {
                Layout.fillWidth: true
                text: qsTr("Delete")
                enabled: root.selectedFiles.length > 0
                onClicked: {
                    var items = root.selectedFiles
                    confirmDialog.ask(qsTr("Delete"), qsTr("Delete these from the device? Folders are deleted with everything in them.") +
                                      "\n\n" + items.map(f => f.name).join("\n"), () => root.remove(items.map(f => f.path)))
                }
            }

            Button {
                Layout.fillWidth: true
                text: qsTr("Upload")
                onClicked: openDialog.open()
            }

            Button {
                Layout.fillWidth: true
                text: qsTr("New Folder")
                onClicked: {
                    folderName.text = ""
                    folderDialog.open()
                }
            }

            Button {
                Layout.fillWidth: true
                Layout.columnSpan: root.width > 600 ? 1 : 2
                text: qsTr("Clean Up Logs")
                onClicked: {
                    var logs = device.standingLogs(root.dir)
                    if (!device.cancelled()) {
                        cleanDialog.show(logs)
                    }
                }
            }
        }
    }

    FileDialog {
        id: saveDialog
        property bool zip: false
        property string name: ""
        fileMode: FileDialog.SaveFile
        onAccepted: root.showResult(qsTr("Download"), zip ? device.downloadZip(root.dir, root.selectedFiles, selectedFile) :
                                                          device.download(root.selectedFiles, selectedFile))
    }

    FileDialog {
        id: openDialog
        fileMode: FileDialog.OpenFiles
        onAccepted: root.askUpload(selectedFiles)
    }

    SheetDialog {
        id: folderDialog
        title: qsTr("New Folder")
        acceptText: qsTr("Create")
        acceptEnabled: folderName.text !== "" && !/[\\\/:*?"<>|]/.test(folderName.text)

        TextField {
            id: folderName
            anchors.left: parent.left
            anchors.right: parent.right
            placeholderText: qsTr("Name")
        }

        onOpened: folderName.forceActiveFocus()
        onAccepted: {
            root.showResult(title, device.mkdir((root.dir === "/" ? "" : root.dir) + "/" + folderName.text))
            root.refresh()
        }
    }

    SheetDialog {
        id: confirmDialog
        property var action: null

        function ask(action, text, callback) {
            title = action
            acceptText = action
            confirmText.text = text
            confirmDialog.action = callback
            open()
        }

        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth

            Label {
                id: confirmText
                width: parent.width
                wrapMode: Text.Wrap
                color: Utility.getAppHexColor("lightText")
            }
        }

        onAccepted: Qt.callLater(action)
    }

    SheetDialog {
        id: cleanDialog
        property var logs: []
        property var chosen: ({})
        readonly property var chosenLogs: logs.filter(l => chosen[l.path])

        function show(found) {
            var now = {}
            found.forEach(l => now[l.path] = l.suggested)
            logs = found
            chosen = now
            open()
        }

        function toggle(path) {
            chosen[path] = !chosen[path]
            chosenChanged()
        }

        title: qsTr("Logs Without Movement")
        fullHeight: true
        acceptText: chosenLogs.length > 0 ? qsTr("Delete %1").arg(chosenLogs.length) : qsTr("Delete")
        acceptEnabled: chosenLogs.length > 0
        onAccepted: Qt.callLater(root.remove, chosenLogs.map(l => l.path))

        ColumnLayout {
            anchors.fill: parent

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Utility.getAppHexColor("normalText")
                text: cleanDialog.logs.length === 0 ? qsTr("There are none in %1.").arg(root.dir) :
                          qsTr("Those shorter than a minute are selected. The longer ones can be there for the voltage or the cell balancing.")
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: cleanDialog.logs
                ScrollBar.vertical: ScrollBar {}

                delegate: CheckDelegate {
                    id: log
                    required property var modelData
                    width: ListView.view.width
                    text: modelData.path // The check box is in the middle without it
                    enabled: !modelData.newest // It can be the one that is recorded now
                    checked: Boolean(cleanDialog.chosen[modelData.path])
                    onClicked: cleanDialog.toggle(modelData.path)

                    contentItem: ColumnLayout {
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            Layout.rightMargin: 40
                            text: log.text
                            elide: Text.ElideMiddle
                            color: Utility.getAppHexColor("titleText")
                        }

                        Label {
                            Layout.fillWidth: true
                            Layout.rightMargin: 40
                            text: log.modelData.text + " · " + Qt.locale().formattedDataSize(log.modelData.size)
                            wrapMode: Text.Wrap
                            color: Utility.getAppHexColor("normalText")
                        }
                    }
                }
            }
        }
    }

    BusyDialog {
        id: busyDialog
        title: device.status === "" ? qsTr("Reading files") : device.status
        cancelText: qsTr("Cancel")
        spinner: device.progress < 0
        onRejected: device.cancel()

        ProgressBar {
            Layout.fillWidth: true
            visible: device.progress >= 0
            value: device.progress
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            visible: device.progress >= 0
            text: (device.bytesPerSec > 0 ? Qt.locale().formattedDataSize(device.bytesPerSec) + "/s · " : "") +
                  (device.secondsLeft >= 0 ? root.timeText(device.secondsLeft) : "")
            color: Utility.getAppHexColor("normalText")
        }
    }
}
