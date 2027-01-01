/*
    Copyright 2022 Benjamin Vedder	benjamin@vedder.se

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

import QtQuick 2.7
import QtQuick.Controls 2.10
import QtQuick.Layouts 1.3
import QtQuick.Dialogs

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.configparams 1.0
import Vedder.vesc.utility 1.0

Item {
    id: appPageItem
    property Commands mCommands: VescIf.commands()
    property bool isHorizontal: width > height
    property int confInd: 0
    property ConfigParams conf: null
    property alias writeReady: writeButton.writeReady
    property alias showToast: writeButton.showToast
    property alias fwCanId: writeButton.fwCanId
    readonly property alias chipsHeld: tabBox.held

    UiMetrics { id: metrics; item: appPageItem }

    ParamEditors {
        id: editors
    }

    onIsHorizontalChanged: {
        updateEditors()
    }

    function reloadConfig() {
        conf = VescIf.customConfig(confInd)
        if (conf === null) {
            return
        }

        tabBox.model = VescIf.customConfig(confInd).getParamSubgroups("General")
        updateEditors()
    }

    function addSeparator(text) {
        var e = editors.createSeparator(scrollCol, text)
        e.Layout.columnSpan = isHorizontal ? 2 : 1
    }

    function destroyEditors() {
        for(var i = scrollCol.children.length;i > 0;i--) {
            scrollCol.children[i - 1].destroy(1) // Only works with delay on android, seems to be a bug
        }
    }

    function createEditorCustom(param) {
        var e = editors.createEditorCustom(scrollCol, param, confInd)
        e.Layout.preferredWidth = 500
        e.Layout.fillsWidth = true
    }

    function review() {
        writeButton.review()
    }

    function jumpTo(group, subgroup, name) {
        tabBox.currentIndex = tabBox.model.indexOf(subgroup)
        editors.showParam(scroll, scrollCol, name)
    }

    function updateEditors() {
        if (tabBox.currentText === "") {
            return
        }

        destroyEditors()

        if (VescIf.customConfig(confInd) === null) {
            return
        }

        var params = VescIf.customConfig(confInd).getParamsFromSubgroup("General", tabBox.currentText)

        for (var i = 0;i < params.length;i++) {
            if (params[i].startsWith("::sep::")) {
                addSeparator(params[i].substr(7))
            } else {
                createEditorCustom(params[i])
            }
        }
    }

    GridLayout {
        id: column
        anchors.fill: parent
        // Phone landscape: buttons stacked right of the parameters
        columns: metrics.phoneLandscape ? 2 : 1

        SubgroupBar {
            id: tabBox
            params: conf
            group: "General"
            Layout.columnSpan: column.columns
            Layout.fillWidth: true
            Layout.topMargin: -1

            onCurrentTextChanged: {
                updateEditors()
            }
        }

        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: scroll.width
            contentHeight: scrollCol.preferredHeight
            clip: true

            GridLayout {
                id: scrollCol
                width: scroll.width
                columns: isHorizontal ? 2 : 1
            }
        }

        GridLayout {
            columns: metrics.phoneLandscape ? 1 : 3
            Layout.fillWidth: !metrics.phoneLandscape
            Layout.alignment: Qt.AlignTop
            WriteButton {
                id: writeButton
                Layout.preferredWidth: 100
                Layout.fillWidth: true
                params: conf
                ackText: conf ? qsTr("%1 write OK").arg(conf.getLongName("hw_name")) : ""

                onWriteRequested: {
                    if (conf !== null) {
                        mCommands.customConfigSet(confInd, conf)
                    }
                }
            }

            Button {
                Layout.preferredWidth: 100
                Layout.fillWidth: true
                text: "Read"

                onClicked: {
                    mCommands.customConfigGet(confInd, false)
                }
            }

            Button {
                Layout.preferredWidth: 56
                Layout.fillWidth: metrics.phoneLandscape
                text: "..."
                onClicked: menu.open()

                BottomMenu {
                    id: menu

                    MenuEntry {
                        text: "Read Default Settings"
                        iconFile: "Restart-96.png"
                        onTriggered: {
                            mCommands.customConfigGet(confInd, true)
                        }
                    }
                    MenuSeparator {}
                    MenuEntry {
                        text: "Save XML"
                        iconFile: "Save as-96.png"
                        // HERE save
                        onTriggered: {
                            if (Utility.requestFilePermission()) {
                                fileDialogSave.close()
                                var name = conf ? conf.getLongName("hw_name").toLowerCase()
                                                  .replace(/ (cfg|config|settings)$/, "").replace(/[ \/\\:*?"<>|#%]/g, "_") : ""
                                // A bare file name would switch the desktop dialog to the working directory
                                fileDialogSave.selectedFile = fileDialogSave.currentFolder + "/" + (name || "package")
                                fileDialogSave.open()
                            } else {
                                VescIf.emitMessageDialog(
                                            "File Permissions",
                                            "Unable to request file system permission.",
                                            false, false)
                            }
                        }

                        FileDialog {
                            id: fileDialogSave
                            fileMode: FileDialog.SaveFile
                            title: "Please choose a file"
                            nameFilters: ["*.xml"]

                            onAccepted: {
                                var path = selectedFile.toString()
                                // A content:// URI (Android) names a document the picker already created
                                if (path.startsWith("file:") && !path.toLowerCase().endsWith(".xml")) {
                                    path += ".xml"
                                }

                                if (VescIf.customConfig(confInd).saveXml(path, "CustomConfiguration")) {
                                    VescIf.emitStatusMessage("Custom Config Saved", true)
                                } else {
                                    VescIf.emitStatusMessage("Save Failed", false)
                                }

                                close()
                                parent.forceActiveFocus()
                            }
                            onRejected: {
                                close()
                                parent.forceActiveFocus()
                            }
                        }
                    }
                    MenuEntry {
                        text: "Load XML"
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
                            nameFilters: ["*"]
                            fileMode: FileDialog.OpenFile

                            onAccepted: {
                                var path = selectedFile.toString()
                                if (VescIf.customConfig(confInd).loadXml(path, "CustomConfiguration")) {
                                    VescIf.emitStatusMessage("Custom Config Loaded", true)
                                } else {
                                    VescIf.emitStatusMessage("Load Failed", false)
                                }

                                close()
                                parent.forceActiveFocus()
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

    Connections {
        target: VescIf

        function onCustomConfigLoadDone() {
            updateEditors()
        }
    }
}
