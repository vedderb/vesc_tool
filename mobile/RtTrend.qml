/*
    Copyright 2026 DovPear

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
import QtCore as Core
import Vedder.vesc.utility 1.0
import Vedder.vesc.vescinterface 1.0

Item {
    id: view
    required property bool active
    property bool paused: false
    property bool stale: false
    readonly property bool compact: height < 330
    readonly property bool landscape: compact && width >= 420
    readonly property var signalInfo: channel.model[channel.currentIndex]
    readonly property string unit: signalInfo ? signalInfo.unit : ""
    readonly property color ink: Utility.getAppHexColor("titleText")
    readonly property color muted: Utility.getAppHexColor("mutedText")
    readonly property color trace: Utility.getAppHexColor("infoText")
    property var samples: []
    property int count: 0
    property real low: 0
    property real high: 0
    property real mean: 0
    property real latest: 0
    readonly property var periods: [5, 15, 30, 60]
    readonly property int seconds: periods.includes(settings.seconds) ? settings.seconds : 15
    onSecondsChanged: if (count) updateWindow()

    Core.Settings {
        id: settings
        category: "rtTrend"
        property int seconds: 15
    }

    function clear() {
        samples = []
        count = 0
        stale = paused = false
        age.stop()
        chart.requestPaint()
    }

    function display(v) {
        return count ? v.toLocaleString(Qt.locale(), "f", unit === "ERPM" ? 0 : 2) : "—"
    }

    // Keep the longest window so zooming out also works while paused.
    function append(value, now) {
        if (!isFinite(value)) return
        const data = samples
        if (data.length && now < data[data.length - 1].t) data.length = 0
        data.push({t: now, y: value})
        const cutoff = now - periods[periods.length - 1] * 1000
        while (data.length > 1500 || data[0].t < cutoff) data.shift()
        latest = value
        stale = false
        age.restart()
        updateWindow()
    }

    function updateWindow() {
        const data = samples
        const cutoff = data[data.length - 1].t - seconds * 1000
        let min = latest, max = latest, sum = 0
        let i = data.length
        while (i > 0 && data[i - 1].t >= cutoff) {
            const value = data[--i].y
            min = Math.min(min, value)
            max = Math.max(max, value)
            sum += value
        }
        count = data.length - i
        low = min
        high = max
        mean = sum / count
        chart.requestPaint()
    }

    Timer {
        id: age
        interval: 2000
        onTriggered: view.stale = true
    }

    Connections {
        target: VescIf
        function onFwRxChanged(rx, limited) { if (!rx) view.clear() }
    }

    Connections {
        target: VescIf.commands()
        enabled: view.active && !view.paused
        function onValuesReceived(values, mask) {
            const metric = view.signalInfo
            if (metric && (mask & metric.mask) === metric.mask)
                view.append(metric.read(values), Date.now())
        }
    }

    GridLayout {
        anchors.fill: parent
        anchors.margins: view.compact ? 6 : 12
        rowSpacing: view.compact ? 4 : 12
        columnSpacing: 12

        RowLayout {
            Layout.row: 0
            Layout.column: 0
            Layout.fillWidth: true
            Layout.minimumWidth: view.landscape ? 215 : 0
            Layout.preferredWidth: view.landscape ? Math.max(230, view.width * 0.32) : 1
            ComboBox {
                id: channel
                objectName: "trendChannel"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                textRole: "label"
                // The mask lists the fields needed from a selective MC_VALUES reply.
                model: [
                    {label: qsTr("Battery current"), unit: "A", mask: 0x08, read: v => v.current_in},
                    {label: qsTr("Motor current"), unit: "A", mask: 0x04, read: v => v.current_motor},
                    {label: qsTr("Input voltage"), unit: "V", mask: 0x100, read: v => v.v_in},
                    {label: qsTr("Input power"), unit: "W", mask: 0x108, read: v => v.current_in * v.v_in},
                    {label: qsTr("Duty cycle"), unit: "%", mask: 0x40, read: v => v.duty_now * 100},
                    {label: qsTr("Speed"), unit: "ERPM", mask: 0x80, read: v => v.rpm},
                    {label: qsTr("MOSFET temp."), unit: "°C", mask: 0x01, read: v => v.temp_mos},
                    {label: qsTr("Motor temp."), unit: "°C", mask: 0x02, read: v => v.temp_motor}
                ]
                onCurrentIndexChanged: if (view.count) view.clear()
            }
            Button {
                objectName: "trendPause"
                text: view.paused ? qsTr("Resume") : qsTr("Pause")
                enabled: view.count > 0
                onClicked: view.paused = !view.paused
            }
        }

        SegmentedBar {
            id: timeRange
            Layout.row: 1
            Layout.column: 0
            Layout.fillWidth: true
            model: view.periods.map(s => qsTr("%1 s").arg(s))
            currentIndex: view.periods.indexOf(view.seconds)
            onActivated: function(index) { settings.seconds = view.periods[index] }
        }

        RowLayout {
            Layout.row: 2
            Layout.column: 0
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 12
                text: view.display(view.latest) + " " + view.unit
                color: view.ink
                font.pixelSize: view.compact ? 18 : 28
                font.weight: Font.DemiBold
            }
            Text {
                font.pixelSize: 13
                color: view.paused || view.stale ? Utility.getAppHexColor("warningText") : view.muted
                text: view.paused ? qsTr("Paused") : view.stale ? qsTr("Last reading") :
                      view.count ? qsTr("%1 samples").arg(view.count) : qsTr("Waiting for data")
            }
        }

        Rectangle {
            Layout.row: view.landscape ? 0 : 3
            Layout.column: view.landscape ? 1 : 0
            Layout.rowSpan: view.landscape ? 4 : 1
            Layout.preferredWidth: view.landscape ? view.width * 0.68 : 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 5
            color: Utility.getAppHexColor("wellBackground")
            border.color: Utility.getAppHexColor("line")
            Canvas {
                id: chart
                anchors.fill: parent
                anchors.margins: 8
                onPaint: {
                    var ctx = getContext("2d")
                    ctx.reset()
                    var w = width - 74, h = height - 33
                    if (w < 10 || h < 10 || !view.count) return
                    var pad = Math.max(view.unit === "ERPM" ? 2 : 0.02, (view.high - view.low) * 0.1)
                    var top = view.high + pad, bottom = view.low - pad
                    ctx.font = "12px sans-serif"
                    ctx.fillStyle = view.muted
                    ctx.strokeStyle = Utility.getAppHexColor("lineStrong")
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    for (var i = 0; i <= 4; i++) {
                        var y = 8 + h * i / 4
                        ctx.moveTo(0, y)
                        ctx.lineTo(w, y)
                        if (i % 4 === 0 || (i === 2 && h > 32) || h > 90)
                            ctx.fillText(view.display(top - (top - bottom) * i / 4), w + 6, y + 4)
                        var x = w * i / 4
                        ctx.moveTo(x, 8)
                        ctx.lineTo(x, h + 8)
                        if (i % 2 === 0) {
                            const t = (i - 4) * view.seconds / 4
                            const label = t.toLocaleString(Qt.locale(), "f", Number.isInteger(t) ? 0 : 1)
                            ctx.fillText(label + " s", x, h + 26)
                        }
                    }
                    ctx.stroke()
                    var data = view.samples
                    const first = data.length - view.count
                    const last = data[data.length - 1].t
                    ctx.strokeStyle = view.trace
                    ctx.lineWidth = 2
                    ctx.beginPath()
                    for (var j = first; j < data.length; j++) {
                        x = w * (1 - (last - data[j].t) / (view.seconds * 1000))
                        y = 8 + h * (top - data[j].y) / (top - bottom)
                        if (j === first || data[j].t - data[j - 1].t > 500) ctx.moveTo(x, y)
                        else ctx.lineTo(x, y)
                    }
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(x, y, 3, 0, Math.PI * 2)
                    ctx.fillStyle = view.trace
                    ctx.fill()
                }
            }
        }

        RowLayout {
            Layout.row: view.landscape ? 3 : 4
            Layout.column: 0
            Layout.fillWidth: true
            Repeater {
                model: [qsTr("MIN"), qsTr("AVG"), qsTr("MAX")]
                Column {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    spacing: 2
                    Text {
                        text: modelData + " · " + view.unit
                        color: view.muted
                        font.pixelSize: 12
                    }
                    Text {
                        width: parent.width
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 10
                        text: view.display([view.low, view.mean, view.high][index])
                        color: view.ink
                        font.pixelSize: view.compact ? 15 : 19
                        font.weight: Font.Medium
                    }
                }
            }
        }
    }
}
