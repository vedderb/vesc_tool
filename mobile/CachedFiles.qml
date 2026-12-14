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

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.utility 1.0

SheetDialog {
    id: sheet
    title: qsTr("Cached Files")
    iconSource: "qrc" + Utility.getThemePath() + "icons/Download-96.png"
    fullHeight: true

    property real totalSize: 0
    property real selectedSize: 0
    property int selectedCount: 0

    onAboutToShow: reload()

    function reload() {
        fileModel.clear()
        var files = VescIf.cachedFiles()
        for (var i = 0; i < files.length; i++) {
            var f = files[i]
            f.checked = false
            fileModel.append(f)
        }
        updateTotal()
    }

    function updateTotal() {
        totalSize = 0
        selectedSize = 0
        selectedCount = 0
        for (var i = 0; i < fileModel.count; i++) {
            var f = fileModel.get(i)
            totalSize += f.size
            if (f.checked) {
                selectedSize += f.size
                selectedCount++
            }
        }
    }

    function askRemove(all) {
        var items = []
        for (var i = 0; i < fileModel.count; i++) {
            if (all || fileModel.get(i).checked) {
                items.push(fileModel.get(i))
            }
        }
        confirmDialog.paths = items.map(function(f) { return f.path })
        confirmText.text = qsTr("Delete the following? They will be downloaded again when needed.") + "\n\n" +
                items.map(function(f) { return f.description }).join("\n")
        confirmDialog.open()
    }

    ListModel {
        id: fileModel
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: fileModel

            delegate: ItemDelegate {
                width: ListView.view.width
                onClicked: {
                    model.checked = !model.checked
                    sheet.updateTotal()
                }

                contentItem: RowLayout {
                    spacing: 8

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: model.description
                            color: Utility.getAppHexColor("titleText")
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: model.sizeText + " · " + model.updated
                            font.pointSize: 9
                            color: Utility.getAppHexColor("normalText")
                        }

                        Text {
                            Layout.fillWidth: true
                            text: model.location
                            font.pointSize: 8
                            color: Utility.getAppHexColor("disabledText")
                            wrapMode: Text.WrapAnywhere
                        }
                    }

                    UiControls.CheckBox {
                        checked: model.checked
                        onToggled: {
                            model.checked = checked
                            sheet.updateTotal()
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            color: Utility.getAppHexColor("normalText")
            text: qsTr("Total: %1").arg(Qt.locale().formattedDataSize(totalSize)) +
                  (selectedCount > 0 ? qsTr(", selected: %1").arg(Qt.locale().formattedDataSize(selectedSize)) : "")
        }

        RowLayout {
            Layout.fillWidth: true

            UiControls.Button {
                Layout.fillWidth: true
                text: qsTr("Delete Selected")
                enabled: selectedCount > 0
                onClicked: askRemove(false)
            }

            UiControls.Button {
                Layout.fillWidth: true
                text: qsTr("Clear All")
                enabled: fileModel.count > 0
                onClicked: askRemove(true)
            }
        }
    }

    SheetDialog {
        id: confirmDialog
        property var paths: []
        title: qsTr("Delete Cached Files")
        acceptText: qsTr("Delete")

        Text {
            id: confirmText
            anchors.fill: parent
            color: Utility.getAppHexColor("lightText")
            wrapMode: Text.WordWrap
        }

        onAccepted: {
            var failed = []
            for (var i = 0; i < paths.length; i++) {
                if (!VescIf.removeCachedFile(paths[i])) {
                    failed.push(paths[i])
                }
            }
            sheet.reload()

            if (failed.length > 0) {
                VescIf.emitMessageDialog(qsTr("Delete Cached Files"),
                                         qsTr("Could not delete:") + "\n\n" + failed.join("\n"), false, false)
            }
        }
    }
}
