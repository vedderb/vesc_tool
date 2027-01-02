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
    readonly property alias helper: fwHelper
    readonly property string installed: device.installed
    readonly property string latest: device.latest
    readonly property bool updateAvailable: Number(latest) > Number(installed)
    readonly property bool isVesc: device.isVesc
    readonly property bool isExpress: device.isExpress
    readonly property bool backedUp: device.backedUp
    readonly property bool uploading: device.upload !== null
    readonly property bool canManageConfigs: device.configsReady && !uploading

    property bool downloading: false
    property real downloadProgress: 0
    property string downloadText: ""

    // All versions, and what is needed to read their configurations
    function download() {
        downloading = true
        downloadTimer.start()
    }

    Timer {
        id: downloadTimer
        interval: 0
        onTriggered: {
            VescIf.downloadFirmware()
            session.downloading = false
        }
    }

    Connections {
        target: fwHelper
        function onUnpackFailed(name) {
            VescIf.emitMessageDialog(qsTr("Firmware"), qsTr("Could not unpack firmware %1").arg(name), false, false)
        }
    }

    Connections {
        id: device
        target: VescIf
        property string installed: ""
        property string latest: ""
        property bool isVesc: false
        property bool isExpress: false
        property bool configsReady: false
        property bool backedUp: false
        property var upload: null

        function refresh() {
            installed = VescIf.fwRx() ? UiText.fwString(VescIf.getLastFwRxParams()) : ""
            latest = installed ? VescIf.getSupportedFirmwares().reduce(
                                     (a, b) => Number(b) > Number(a) ? b : a, installed) : ""
            isVesc = VescIf.fwRx() && VescIf.getLastFwRxParams().hwTypeStr() === "VESC"
            isExpress = VescIf.fwRx() && VescIf.getLastFwRxParams().hwTypeStr() === "Custom Module"
            configsReady = VescIf.fwRx() && VescIf.customConfigRxDone() && VescIf.getFwSupportsConfiguration()
        }

        Component.onCompleted: refresh()

        function onFwRxChanged(rx, limited) {
            backedUp = false
            refresh()
            if (!rx) {
                backupConfigDialog.close()
                restoreDialog.close()
            }
        }

        function onFwArchiveDlProgress(msg, prog) {
            session.downloadText = msg
            session.downloadProgress = prog
        }

        function onConfigurationBackupsChanged() {
            backedUp = VescIf.confListBackups().includes(VescIf.getConnectedUuid())
        }

        function onCustomConfigLoadDone() {
            refresh()
            const pending = restoreDialog.pending
            if (!pending || !configsReady || pending.uuid !== VescIf.getConnectedUuid()) return
            restoreDialog.pending = null
            if (!VescIf.confListBackups().includes(pending.uuid)) return

            const overlay = pending.overlay as Item
            if (overlay && overlay.Window.visibility !== Window.Hidden) {
                session.restore(overlay, true, pending.can)
            } else {
                VescIf.emitMessageDialog(qsTr("Restore configuration"),
                                         qsTr("Your backup from before the update is available. Restore Configs also restores matching backups on the CAN bus."),
                                         true, false)
            }
        }
    }

    function backup(parentOverlay, localId) {
        if (!canManageConfigs) return
        backupConfigDialog.parent = parentOverlay
        backupConfigDialog.localId = localId
        backupConfigDialog.open()
    }

    function restore(parentOverlay, afterUpdate, can) {
        if (!canManageConfigs) return
        restoreDialog.parent = parentOverlay
        restoreDialog.afterUpdate = afterUpdate
        restoreDialog.can = can
        restoreDialog.open()
    }

    function upload(parentOverlay, path, bootloader, checkName, can, bootloaderPath) {
        if (uploading || VescIf.getFwUploadProgress() >= 0) {
            VescIf.emitStatusMessage(qsTr("A firmware upload is already in progress."), false)
            return
        }

        // Capture the target before disconnect clears the current device and its backup flag.
        const uuid = backedUp && !bootloader ? VescIf.getConnectedUuid() : ""
        device.upload = { uuid: uuid, can: can, overlay: parentOverlay }
        fwHelper.uploadFirmwareSingleShotTimer(path, VescIf, bootloader, checkName, can, bootloaderPath)
    }

    FwHelper {
        id: fwHelper

        onFwUploadRes: function(res, isBootloader) {
            const target = device.upload
            device.upload = null
            if (!res || !target) return
            if (isBootloader) {
                VescIf.emitMessageDialog("Bootloader Finished", "Bootloader upload is done.", true, false)
            } else {
                restoreDialog.pending = target.uuid ? target : null
                VescIf.emitMessageDialog("Warning",
                                         "The firmware upload is done. The device should reboot automatically within 10 seconds. Do " +
                                         "NOT remove power before the reboot is done as that can brick the CPU and requires a programmer " +
                                         "to fix." + (target.uuid ? "\n\nReconnect when it is back to restore the configuration backup." : ""),
                                         true, false)
            }
        }
    }

    Mobile.BusyDialog {
        id: progDialog
        title: "Processing..."

        // Let the dialog open before the blocking configuration operation.
        function run(overlay, action) {
            const uuid = VescIf.getConnectedUuid()
            parent = overlay
            open()
            Qt.callLater(function() {
                if (uuid && uuid === VescIf.getConnectedUuid() && session.canManageConfigs) action()
                progDialog.close()
            })
        }
    }

    Mobile.SheetDialog {
        id: backupConfigDialog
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

        onAccepted: progDialog.run(parent, () => VescIf.confStoreBackup(true, ""))
    }

    Mobile.SheetDialog {
        id: restoreDialog
        property var pending: null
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

        onAccepted: progDialog.run(parent, () => VescIf.confRestoreBackup(restoreDialog.can))
    }
}
