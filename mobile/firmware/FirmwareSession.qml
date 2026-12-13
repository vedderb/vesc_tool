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

pragma Singleton
import QtQuick
import QtQuick.Layouts
import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.fwhelper 1.0
import Vedder.vesc.utility 1.0
import ".." as Mobile
import "../UiText.js" as UiText

// Shared by the app and any device UIs in this engine. The device page (and its
// FwUpdate) is destroyed on disconnect, even before the upload result arrives.
Item {
    id: session
    property string installed: ""
    property string latest: ""
    readonly property bool updateAvailable: Number(latest) > Number(installed)
    property bool configsReady: false
    property bool backedUp: false
    property bool uploading: false
    readonly property bool canManageConfigs: configsReady && !uploading
    property Item overlay: null
    property string pendingUuid: ""
    property bool pendingCan: false

    function readFirmware() {
        installed = VescIf.fwRx() ? UiText.fwString(VescIf.getLastFwRxParams()) : ""
        latest = installed ? VescIf.getSupportedFirmwares().reduce(
                                (a, b) => Number(b) > Number(a) ? b : a, installed) : ""
        configsReady = VescIf.fwRx() && VescIf.customConfigRxDone() && VescIf.getFwSupportsConfiguration()
    }

    Component.onCompleted: readFirmware()

    Connections {
        target: VescIf

        function onFwRxChanged(rx, limited) {
            session.backedUp = false
            session.readFirmware()
            if (!rx) {
                backupConfigDialog.close()
                restoreDialog.close()
            }
        }

        function onConfigurationBackupsChanged() {
            session.backedUp = VescIf.confListBackups().includes(VescIf.getConnectedUuid())
        }

        function onCustomConfigLoadDone() {
            session.readFirmware()
            if (session.pendingUuid && session.pendingUuid === VescIf.getConnectedUuid() && session.configsReady) {
                session.pendingUuid = ""
                if (session.overlay && VescIf.confListBackups().includes(VescIf.getConnectedUuid())) {
                    session.restore(session.overlay, true, session.pendingCan)
                }
            }
        }
    }

    function backup(parentOverlay, localId) {
        if (!canManageConfigs) return
        overlay = parentOverlay
        backupConfigDialog.localId = localId
        backupConfigDialog.open()
    }

    function restore(parentOverlay, afterUpdate, can) {
        if (!canManageConfigs) return
        overlay = parentOverlay
        restoreDialog.afterUpdate = afterUpdate
        restoreDialog.can = can
        restoreDialog.open()
    }

    function upload(parentOverlay, path, bootloader, checkName, can, bootloaderPath) {
        // Another instance can be opened mid-upload. Keep the original restore target.
        if (uploading || VescIf.getFwUploadProgress() >= 0) return
        uploading = true
        overlay = parentOverlay
        uploader.backupUuid = backedUp && !bootloader ? VescIf.getConnectedUuid() : ""
        uploader.can = can
        uploader.uploadFirmwareSingleShotTimer(path, VescIf, bootloader, checkName, can, bootloaderPath)
    }

    FwHelper {
        id: uploader
        property string backupUuid: ""
        property bool can: false

        onFwUploadRes: function(res, isBootloader) {
            session.uploading = false
            if (!res) return
            if (isBootloader) {
                VescIf.emitMessageDialog("Bootloader Finished", "Bootloader upload is done.", true, false)
            } else {
                session.pendingUuid = backupUuid
                session.pendingCan = can
                VescIf.emitMessageDialog("Warning",
                                         "The firmware upload is done. The device should reboot automatically within 10 seconds. Do " +
                                         "NOT remove power before the reboot is done as that can brick the CPU and requires a programmer " +
                                         "to fix." + (backupUuid ? "\n\nReconnect when it is back to restore the configuration backup." : ""),
                                         true, false)
            }
        }
    }

    // Let the progress dialog appear before the blocking configuration operation.
    function runConfigTask(restore) {
        configTask.restore = restore
        configTask.uuid = VescIf.getConnectedUuid()
        progDialog.open()
        configTask.start()
    }

    Timer {
        id: configTask
        property bool restore: false
        property string uuid: ""
        interval: 0
        onTriggered: {
            if (uuid && uuid === VescIf.getConnectedUuid() && VescIf.customConfigRxDone()) {
                if (restore) {
                    VescIf.confRestoreBackup(restoreDialog.can)
                } else {
                    VescIf.confStoreBackup(true, "")
                }
            }
            progDialog.close()
        }
    }

    Mobile.BusyDialog {
        id: progDialog
        parent: session.overlay
        title: "Processing..."
    }

    Mobile.SheetDialog {
        id: backupConfigDialog
        parent: session.overlay
        property int localId: -1
        property var canDevs: []

        title: "Back up configurations"
        iconSource: "qrc" + Utility.getThemePath() + "icons/Save-96.png"
        acceptText: canDevs.length > 0 ? qsTr("Back up %1 devices").arg(canDevs.length + 1) : qsTr("Back up")
        onAboutToShow: canDevs = VescIf.getCanDevsLast()

        ColumnLayout {
            anchors.fill: parent
            spacing: 6

            Repeater {
                model: [backupConfigDialog.localId >= 0 ? qsTr("This device · ID %1").arg(backupConfigDialog.localId) : qsTr("This device")].concat(
                           backupConfigDialog.canDevs.map(function(id) { return qsTr("CAN bus · ID %1").arg(id) }))

                Text {
                    text: "✓  " + modelData
                    color: Utility.getAppHexColor("lightText")
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.topMargin: 6
                text: "Stored per device UUID. Replaces the previous backup."
                wrapMode: Text.WordWrap
                font.pointSize: 10
                color: Utility.getAppHexColor("normalText")
            }
        }

        onAccepted: session.runConfigTask(false)
    }

    Mobile.SheetDialog {
        id: restoreDialog
        parent: session.overlay
        property bool can: false
        property bool afterUpdate: false
        title: afterUpdate ? qsTr("Restore configuration") : qsTr("Restore configurations")
        iconSource: "qrc" + Utility.getThemePath() + "icons/Open Folder-96.png"
        acceptText: qsTr("Restore")
        rejectText: afterUpdate ? qsTr("Not now") : qsTr("Cancel")

        Text {
            color: Utility.getAppHexColor("lightText")
            text: restoreDialog.afterUpdate ?
                      qsTr("The firmware update cleared the settings of this device. Restore the backup you made before the update?") +
                      (restoreDialog.can ? " " + qsTr("The devices on the CAN bus are restored as well.") : "") :
                      qsTr("Restore configurations for this device and devices on the CAN bus? Only devices with a matching UUID in your backups will be changed.")
            verticalAlignment: Text.AlignVCenter
            anchors.fill: parent
            wrapMode: Text.WordWrap
        }

        onAccepted: session.runConfigTask(true)
    }
}
