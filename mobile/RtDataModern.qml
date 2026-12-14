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
import QtQuick.Shapes

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.utility 1.0
import Vedder.vesc.commands 1.0
import Vedder.vesc.configparams 1.0
import "UiText.js" as UiText

// Dashboard layout with speed as the only dial. Battery on top, temperatures beside the dial,
// bars and tiles for the rest. Large screens in landscape also get the recent speed and power
Rectangle {
    id: rtData
    UiMetrics { id: metrics; item: rtData }

    property alias updateData: commandsUpdate.enabled
    property bool isHorizontal: width > height

    property Commands mCommands: VescIf.commands()
    property ConfigParams mMcConf: VescIf.mcConfig()
    property int odometerValue: 0
    property double efficiency_lpf: 0
    property bool useImperial: VescIf.useImperialUnits()
    property real incline: 0
    property real topSpeed: 0
    property real peakPower: 0
    // Speed and power, two samples a second
    property var history: [[0, 0]]

    // A fault stays on the page after it has cleared, until its sheet has been opened and closed
    property string faultName: ""
    property string faultAge: ""
    property double faultTime: 0
    property bool faultActive: false
    property string faultTitle: faultName.replace("FAULT_CODE_", "").replace(/_/g, " ")

    // Phones in landscape get lower rows
    property bool compact: isHorizontal && height < 360
    // Tablets in landscape and desktop windows get the dial in the middle and a history strip
    property bool wide: width >= 720 && height >= 500 && isHorizontal
    // The page is laid out at phone size and scaled as one piece
    property real pageScale: wide ? Math.min(width / 900, height / 500) :
                                    Math.min(isHorizontal ? Math.min(width / 756, height / (compact ? 253 : 342)) :
                                                            Math.min(width / 402, height / 659), 1.3)

    property color trackColor: Utility.getAppHexColor("raisedBackground")
    // Normal, close to a limit, at the limit
    property var levelText: [Utility.getAppHexColor("titleText"), Utility.getAppHexColor("warningText"),
        Utility.getAppHexColor("dangerText")]
    property var levelFill: [Utility.getAppHexColor("normalText"), Utility.getAppHexColor("warning"),
        Utility.getAppHexColor("danger")]

    color: Utility.getAppHexColor("darkBackground")

    Behavior on incline { Ease { duration: 600 } }

    Component.onCompleted: {
        mCommands.emitEmptySetupValues()
    }

    function fraction(value, min, max) {
        return Math.min(Math.max((value - min) / (max - min), 0), 1)
    }

    component Ease: SmoothedAnimation {
        velocity: -1
        duration: 300
    }

    component Caption: Text {
        color: Utility.getAppHexColor("normalText")
        font.pixelSize: 12
        font.weight: Font.Medium
        font.letterSpacing: 0.6
        font.capitalization: Font.AllUppercase
    }

    component Value: Text {
        color: Utility.getAppHexColor("titleText")
        font.weight: Font.Medium

        Behavior on color { ColorAnimation { duration: 300 } }
    }

    component Unit: Text {
        color: Utility.getAppHexColor("normalText")
    }

    // Red line on a casing in the page colour, so that it shows on any fill
    component LimitTick: Rectangle {
        property real length: 0
        width: length + 7
        height: 7
        radius: 3.5
        color: rtData.color

        Rectangle {
            anchors.centerIn: parent
            width: parent.length + 3.2
            height: 3.2
            radius: 1.6
            color: Utility.getAppHexColor("dangerText")
        }
    }

    component WarningSign: Shape {
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            scale: Qt.size(width / 24, height / 24)
            strokeColor: "white"
            strokeWidth: width * 0.09
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap

            PathSvg {
                path: "M12 3.2 22 20.5H2Z M12 9.5v5.2 M12 17.4v0.4"
            }
        }
    }

    component FaultIcon: Rectangle {
        width: 40
        height: width
        radius: Utility.squareCorners ? 0 : width * 0.28
        color: Utility.getAppHexColor("danger")

        WarningSign {
            anchors.centerIn: parent
            width: parent.width * 0.62
            height: width
        }
    }

    component Arc: ShapePath {
        property real size: 0
        property real radius: 0
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap

        PathAngleArc {
            centerX: size / 2
            centerY: size / 2
            radiusX: radius
            radiusY: radius
            startAngle: 135
            sweepAngle: 270
        }
    }

    // Filled part of an Arc. Round at the start like the track and square at the value,
    // which takes the round end of the track only at full scale
    component ArcFill: ShapePath {
        property real size: 0
        property real radius: 0
        property real thickness: 0
        property real sweep: 0
        property real end: (135 + sweep) * Math.PI / 180
        strokeColor: "transparent"

        PathAngleArc {
            centerX: size / 2
            centerY: size / 2
            radiusX: radius + thickness / 2
            radiusY: radiusX
            startAngle: 135
            sweepAngle: sweep
        }

        PathAngleArc {
            moveToStart: false
            centerX: size / 2 + radius * Math.cos(end)
            centerY: size / 2 + radius * Math.sin(end)
            radiusX: sweep < 270 ? 0 : thickness / 2
            radiusY: radiusX
            startAngle: 135 + sweep
            sweepAngle: 180
        }

        PathAngleArc {
            moveToStart: false
            centerX: size / 2
            centerY: size / 2
            radiusX: radius - thickness / 2
            radiusY: radiusX
            startAngle: 135 + sweep
            sweepAngle: -sweep
        }

        PathAngleArc {
            moveToStart: false
            centerX: size / 2 + radius * Math.cos(0.75 * Math.PI)
            centerY: size / 2 + radius * Math.sin(0.75 * Math.PI)
            radiusX: thickness / 2
            radiusY: radiusX
            startAngle: 315
            sweepAngle: 180
        }
    }

    // Grey while fine. The tick is where the current starts to be reduced
    component Thermometer: Item {
        id: thermometer
        required property bool tablet
        property string label: ""
        property real value: 0
        property real start: 85
        property real end: 100
        property real bulb: compact ? 32 : tablet ? 44 : 36
        property real stem: tablet ? 24 : 20
        property int level: value >= start ? 2 : value >= start - 10 ? 1 : 0
        property real bulbY: readout.y - 2 - bulb / 2
        property real zeroY: bulbY - bulb / 2 + 4
        property real fill: fraction(value, 0, end)
        property color liquid: levelFill[level]
        width: tablet ? 56 : 44
        height: hero.height / scale
        scale: page.big
        transformOrigin: Item.TopLeft

        Behavior on fill { Ease { duration: 600 } }
        Behavior on liquid { ColorAnimation { duration: 300 } }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: stem
            height: bulbY
            radius: stem / 2
            color: trackColor
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: bulbY - bulb / 2
            width: bulb
            height: bulb
            radius: bulb / 2
            color: trackColor
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: bulbY - height / 2
            width: bulb - 6
            height: width
            radius: width / 2
            color: liquid
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: zeroY - (zeroY - 3) * fill
            width: stem - 6
            height: bulbY - y
            // Square, and round where it reaches the end of the stem
            topLeftRadius: Math.max(width / 2 - (y - 3), 0)
            topRightRadius: topLeftRadius
            color: liquid
        }

        LimitTick {
            anchors.horizontalCenter: parent.horizontalCenter
            y: zeroY - (zeroY - 3) * fraction(start, 0, end) - height / 2
            length: stem + 12
        }

        Column {
            id: readout
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom

            Row {
                anchors.horizontalCenter: parent.horizontalCenter

                Value {
                    id: tempText
                    text: Math.round(value)
                    font.pixelSize: thermometer.tablet ? 26 : 22
                    color: levelText[level]
                }

                Unit {
                    anchors.baseline: tempText.baseline
                    text: "°C"
                    font.pixelSize: 12
                }
            }

            Caption {
                anchors.horizontalCenter: parent.horizontalCenter
                text: label
            }
        }
    }

    // Bar with zero where the range puts it. Drive goes right, regen goes left in green.
    // The thin tick is the recent peak, or the value of the note after the rail
    component Bar: Item {
        property string label: ""
        property string unit: ""
        property string noteLabel: ""
        property string note: ""
        property real value: 0
        property real shown: value
        property real minimumValue: -60
        property real maximumValue: 60
        property real peak: 0
        property real zeroX: rail.width * fraction(0, minimumValue, maximumValue)
        property real valueX: rail.width * fraction(shown, minimumValue, maximumValue)
        // For what stands next to the bar on the same lines
        property real labelBaseline: barText.y + barText.baselineOffset
        property real railCenter: rail.y + rail.height / 2
        width: wide ? page.blockW : (page.blockW - page.gap) / 2
        height: compact ? 56 : 78

        Behavior on shown { Ease {} }

        // Once for every sample, so that the peak falls back at a steady rate
        function sample(v) {
            value = v
            peak = Math.max(v, peak * 0.99)
        }

        Caption {
            anchors.baseline: barText.baseline
            text: label
        }

        Unit {
            id: barUnit
            anchors.right: parent.right
            anchors.baseline: barText.baseline
            text: unit
            font.pixelSize: 14
        }

        Value {
            id: barText
            anchors.right: barUnit.left
            anchors.rightMargin: 4
            y: compact ? 4 : 10
            text: Math.round(value)
            font.pixelSize: compact ? 22 : 26
            color: Math.round(value) < 0 ? Utility.getAppHexColor("positiveText") : Utility.getAppHexColor("titleText")
        }

        Rectangle {
            id: rail
            anchors.bottom: parent.bottom
            anchors.bottomMargin: compact ? 8 : 14
            width: parent.width - (note !== "" ? noteRow.width + 10 : 0)
            height: 12
            radius: Utility.squareCorners ? 0 : 6
            color: trackColor

            // Square at zero, round where it meets an end of the rail
            Rectangle {
                x: Math.min(zeroX, valueX)
                width: Math.abs(valueX - zeroX)
                height: parent.height
                topLeftRadius: Math.max(parent.radius - x, 0)
                bottomLeftRadius: topLeftRadius
                topRightRadius: Math.max(parent.radius - (parent.width - x - width), 0)
                bottomRightRadius: topRightRadius
                color: shown < 0 ? Utility.getAppHexColor("positive") : Utility.getAppHexColor("lightAccent")
            }

            // Cased in the rail colour, so that it shows on the fill
            Rectangle {
                visible: note !== "" || peak > Math.max(value, 0)
                x: parent.width * fraction(peak, minimumValue, maximumValue) - 2
                width: 4
                height: parent.height
                color: trackColor

                Rectangle {
                    x: 1
                    width: 2
                    height: parent.height
                    color: Utility.getAppHexColor("normalText")
                }
            }

            Rectangle {
                x: zeroX - 1.25
                y: -4
                width: 2.5
                height: 20
                radius: Utility.squareCorners ? 0 : 1
                color: Utility.getAppHexColor("titleText")
            }
        }

        Row {
            id: noteRow
            visible: note !== ""
            anchors.right: parent.right
            anchors.verticalCenter: rail.verticalCenter
            spacing: 4

            Caption {
                anchors.baseline: noteText.baseline
                text: noteLabel
            }

            Value {
                id: noteText
                text: note
                font.pixelSize: 16
            }
        }
    }

    component Tile: ValueTile {
        width: (page.blockW - 2 * page.gap) / 3
        inset: 0
        color: "transparent"
        border.width: 0
        height: wide ? powerBar.height : compact ? 44 : 64
        titleFont.pointSize: compact ? 11.5 : 12
        titleFont.weight: Font.Medium
        valueFont.pointSize: compact ? 20 : 22
        unitFont.pointSize: compact ? 12 : 13
    }

    Item {
        id: page
        width: rtData.width / pageScale
        height: rtData.height / pageScale
        scale: pageScale
        transformOrigin: Item.TopLeft

        // Battery and thermometers are larger on tablets
        property real big: metrics.tablet ? 1.115 : 1
        property real thermW: escTemp.width * big
        property real batteryH: battery.height * big
        // Right of the dial
        property real sideX: motorTemp.x + thermW + 18
        // Battery, bars and tiles: below the dial, or right of it in landscape. With the dial in the middle
        // the bars are left of it and tiles are right of it
        property real blockX: wide ? 16 : isHorizontal ? sideX : 10
        property real blockW: wide ? escTemp.x - 18 - blockX : width - blockX - (isHorizontal ? 12 : 10)
        // Between the columns of the bars and tiles. Their rows are parted by hairlines
        property real gap: 22
        property real rowGap: wide ? 10 : 0
        property real rowH: powerBar.height + 2 * rowGap + 1
        property real lowerH: 2 * rowH + (wide ? powerBar.height : tripTile.height)
        property real lowerY: wide ? hero.y + (hero.height - lowerH) / 2 :
                                     isHorizontal ? (height - lowerH + batteryH + 10) / 2 : height - 10 - lowerH
        property real stripH: Math.max(104, height * 0.23)

        Item {
            id: battery
            property real value: 0
            property real shown: value
            property real voltage: 0
            property string range: "0"
            property int level: value > 50 ? 0 : value > 20 ? 1 : 2
            x: page.blockX
            y: isHorizontal && !wide ? page.lowerY - 10 - page.batteryH : 8
            width: (wide ? page.width - 32 : page.blockW) / scale
            height: compact ? 62 : 84
            scale: page.big
            transformOrigin: Item.TopLeft

            Behavior on shown { Ease { duration: 600 } }

            Row {
                anchors.bottom: batteryBar.top
                anchors.bottomMargin: compact ? 6 : 8

                Value {
                    id: batteryText
                    text: Math.round(battery.value)
                    font.pixelSize: compact ? 32 : 40
                    color: levelText[battery.level]
                }

                Unit {
                    anchors.baseline: batteryText.baseline
                    leftPadding: 3
                    text: "%"
                    font.pixelSize: batteryText.font.pixelSize * 0.5
                }

                Unit {
                    anchors.baseline: batteryText.baseline
                    leftPadding: 12
                    text: battery.voltage.toFixed(1) + " V"
                    font.pixelSize: Math.max(15, batteryText.font.pixelSize * 0.44)
                }
            }

            Row {
                anchors.right: parent.right
                anchors.bottom: batteryBar.top
                anchors.bottomMargin: compact ? 6 : 8

                Caption {
                    anchors.baseline: rangeText.baseline
                    rightPadding: 8
                    text: qsTr("Range")
                }

                Value {
                    id: rangeText
                    text: battery.range
                    font.pixelSize: batteryText.font.pixelSize
                    color: levelText[battery.level]
                }

                Unit {
                    anchors.baseline: rangeText.baseline
                    leftPadding: 4
                    text: useImperial ? "mi" : "km"
                    font.pixelSize: batteryText.font.pixelSize * 0.5
                }
            }

            Rectangle {
                id: batteryBar
                anchors.bottom: parent.bottom
                width: parent.width
                height: compact ? 16 : 22
                radius: Utility.squareCorners ? 0 : height / 2
                color: trackColor

                Rectangle {
                    width: parent.width * fraction(battery.shown, 0, 100)
                    height: parent.height
                    // Square, and round where it reaches the end of the bar
                    topLeftRadius: parent.radius
                    bottomLeftRadius: parent.radius
                    topRightRadius: Math.max(parent.radius - (parent.width - width), 0)
                    bottomRightRadius: topRightRadius
                    color: battery.level === 0 ? Utility.getAppHexColor("positive") : levelFill[battery.level]

                    Behavior on color { ColorAnimation { duration: 300 } }
                }

                Repeater {
                    model: 3

                    Rectangle {
                        x: parent.width * (index + 1) / 4 - 1
                        width: 2
                        height: parent.height
                        color: rtData.color
                    }
                }
            }
        }

        Thermometer {
            id: escTemp
            tablet: metrics.tablet
            // At the edges on tablets in portrait, next to the dial otherwise
            x: isHorizontal && !wide ? 12 : metrics.tablet && !wide ? 31 : hero.x - page.thermW - 6
            y: hero.y
            label: qsTr("ESC")
        }

        Thermometer {
            id: motorTemp
            tablet: metrics.tablet
            x: metrics.tablet && !isHorizontal ? page.width - 31 - page.thermW : hero.x + hero.width + 6
            y: hero.y
            label: qsTr("Motor")
        }

        // Speed ring with the duty ring inside it
        Item {
            id: hero
            property real value: 0
            property real maximumValue: 60
            property string speedText: "0"
            property real duty: 0
            property real dutyLimit: 95
            property int dutyLevel: duty >= dutyLimit ? 2 : duty >= dutyLimit - 10 ? 1 : 0
            property real speedSweep: 270 * fraction(value, 0, maximumValue)
            property real dutySweep: 270 * fraction(duty, 0, 100)
            property real limitAngle: (2.7 * dutyLimit - 135) * Math.PI / 180
            property real ringW: width * 0.085
            property real ringR: width / 2 - ringW / 2 - 1
            property real dutyW: width * 0.034
            property real dutyR: ringR - ringW / 2 - width * 0.03 - dutyW / 2
            x: isHorizontal && !wide ? 18 + page.thermW : (page.width - width) / 2
            y: wide ? (page.batteryH + page.height - page.stripH + 4 - height) / 2 :
                      isHorizontal ? (page.height - height) / 2 : (8 + page.batteryH + page.lowerY - height) / 2
            width: wide ? Math.min(page.height - page.batteryH - page.stripH - 48, page.width - 2 * page.thermW - 460) :
                          isHorizontal ? Math.min(page.height - 16, page.width - 2 * page.thermW - (compact ? 427 : 436)) :
                                         Math.min(page.width - 2 * (page.thermW + 14), page.lowerY - page.batteryH - 36)
            height: width

            Behavior on speedSweep { Ease {} }
            Behavior on dutySweep { Ease {} }

            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer

                Arc {
                    size: hero.width
                    radius: hero.ringR
                    strokeWidth: hero.ringW
                    strokeColor: trackColor
                }

                ArcFill {
                    size: hero.width
                    radius: hero.ringR
                    thickness: hero.ringW
                    sweep: hero.speedSweep
                    fillColor: sweep > 0 ? Utility.getAppHexColor("lightAccent") : "transparent"
                }

                Arc {
                    size: hero.width
                    radius: hero.dutyR
                    strokeWidth: hero.dutyW
                    strokeColor: trackColor
                }

                ArcFill {
                    size: hero.width
                    radius: hero.dutyR
                    thickness: hero.dutyW
                    sweep: hero.dutySweep
                    fillColor: sweep <= 0 ? "transparent" : hero.dutyLevel === 0 ? levelText[0] : levelFill[hero.dutyLevel]
                }
            }

            LimitTick {
                x: hero.width / 2 + hero.dutyR * Math.sin(hero.limitAngle) - width / 2
                y: hero.height / 2 - hero.dutyR * Math.cos(hero.limitAngle) - height / 2
                length: hero.dutyW + 8
                rotation: 2.7 * hero.dutyLimit - 225
            }

            Value {
                anchors.horizontalCenter: parent.horizontalCenter
                y: hero.width * 0.222
                text: hero.speedText
                font.pixelSize: hero.width * 0.34
                font.letterSpacing: -1
            }

            Unit {
                visible: !faultActive
                anchors.horizontalCenter: parent.horizontalCenter
                y: hero.width * 0.598
                text: useImperial ? "mph" : "km/h"
                font.pixelSize: hero.width * 0.07
            }

            Rectangle {
                visible: faultActive
                anchors.horizontalCenter: parent.horizontalCenter
                y: hero.width * 0.587
                width: faultPill.width + height * 0.9
                height: hero.width * 0.088
                radius: Utility.squareCorners ? 0 : height / 2
                color: Utility.getAppHexColor("danger")

                Row {
                    id: faultPill
                    anchors.centerIn: parent
                    spacing: parent.height * 0.25

                    WarningSign {
                        anchors.verticalCenter: parent.verticalCenter
                        width: faultPill.parent.height * 0.66
                        height: width
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("FAULT")
                        color: "white"
                        font.pixelSize: faultPill.parent.height * 0.54
                        font.weight: Font.Medium
                        font.letterSpacing: 0.8
                    }
                }
            }

            Caption {
                anchors.horizontalCenter: parent.horizontalCenter
                y: hero.width * 0.775
                text: qsTr("Duty")
                font.pixelSize: Math.max(12, hero.width * 0.042)
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                y: hero.width * 0.826

                Value {
                    id: dutyText
                    text: hero.duty.toFixed(0)
                    font.pixelSize: hero.width * 0.105
                    color: levelText[hero.dutyLevel]
                }

                Unit {
                    anchors.baseline: dutyText.baseline
                    leftPadding: 2
                    text: "%"
                    font.pixelSize: hero.width * 0.058
                }
            }
        }

        Rectangle {
            x: hero.x + 4
            y: hero.y + hero.height - height
            width: compact ? 30 : metrics.tablet ? 40 : 34
            height: width
            radius: width / 2
            color: Utility.getAppHexColor("cardBackground")
            border.color: trackColor

            Image {
                anchors.centerIn: parent
                width: parent.width * 0.56
                height: width
                opacity: 0.75
                source: "qrc" + Utility.getThemePath() + "icons/Settings-96.png"
            }

            MouseArea {
                anchors.fill: parent
                anchors.margins: -6
                onClicked: settingsDialog.open()
            }
        }

        // Hairlines between the rows, on both sides of the dial where it is in the middle
        Repeater {
            model: wide ? 4 : 2

            Rectangle {
                visible: wide || index === 0 || faultName === ""
                x: index < 2 ? page.blockX : page.sideX
                y: page.lowerY + (index % 2 + 1) * page.rowH - page.rowGap - 1
                width: page.blockW
                height: 1
                color: trackColor
            }
        }

        Bar {
            id: powerBar
            x: page.blockX
            y: page.lowerY
            label: qsTr("Power")
            unit: "W"
        }

        Bar {
            id: currentBar
            x: wide ? page.blockX : page.blockX + width + page.gap
            y: wide ? page.lowerY + page.rowH : page.lowerY
            label: qsTr("Current")
            unit: "A"
        }

        Bar {
            id: consumptionBar
            x: page.blockX
            y: page.lowerY + (wide ? 2 : 1) * page.rowH
            width: wide ? page.blockW : page.blockW - inclineTile.width - 36
            label: qsTr("Consumption")
            unit: useImperial ? "Wh/mi" : "Wh/km"
            noteLabel: qsTr("Avg")
            note: "0.0"
            value: efficiency_lpf
            minimumValue: -30
            maximumValue: 60
        }

        // On the lines of the consumption bar
        Item {
            id: inclineTile
            x: wide ? page.sideX : page.blockX + consumptionBar.width + 36
            y: wide ? page.lowerY : consumptionBar.y
            width: wide ? page.blockW : (page.blockW - 2 * page.gap) / 3
            height: consumptionBar.height

            Caption {
                y: consumptionBar.labelBaseline - baselineOffset
                text: qsTr("Incline")
            }

            // After the slope line, so that neither moves when the number changes length
            Value {
                anchors.left: slope.right
                anchors.leftMargin: 12
                y: consumptionBar.railCenter - height / 2
                text: (Math.round(incline * 10) / 10).toFixed(1) + "°"
                font.pixelSize: compact ? 20 : 22
            }

            // Slope line hinged on a level line. Three times the real angle, so that normal grades show
            Rectangle {
                id: slope
                y: consumptionBar.railCenter
                width: 34
                height: 1.5
                radius: Utility.squareCorners ? 0 : 0.75
                color: Utility.getAppHexColor("disabledText")

                Rectangle {
                    y: -1
                    width: parent.width
                    height: 3.5
                    radius: Utility.squareCorners ? 0 : 1.75
                    color: Utility.getAppHexColor("titleText")
                    transform: Rotation {
                        origin.y: 1.75
                        angle: -Math.max(-28, Math.min(28, incline * 3))
                    }
                }
            }
        }

        Tile {
            id: tripTile
            visible: wide || faultName === ""
            x: wide ? page.sideX : page.blockX
            y: page.lowerY + (wide ? 1 : 2) * page.rowH
            width: wide ? page.blockW : page.blockW * 0.28
            title: qsTr("Trip")
            value: "0.0"
            unit: useImperial ? "mi" : "km"
        }

        Tile {
            id: odometerTile
            visible: wide || faultName === ""
            x: wide ? page.sideX : tripTile.x + tripTile.width + page.gap
            y: page.lowerY + 2 * page.rowH
            width: wide ? page.blockW : (page.blockW - tripTile.width - 2 * page.gap) / 2
            title: qsTr("Odometer")
            value: "0.0"
            unit: useImperial ? "mi" : "km"
        }

        // Speed and power over the last two minutes, each on its own scale with the top of the scale
        // next to the plot. Regen goes below the zero line
        Item {
            id: strip
            visible: wide
            x: page.blockX
            y: page.height - height - 12
            width: page.width - 32
            height: page.stripH

            Rectangle {
                width: parent.width
                height: 1
                color: trackColor
            }

            Row {
                y: 12
                spacing: 14

                Caption {
                    text: qsTr("Speed")
                    color: Utility.getAppHexColor("lightAccent")
                }

                Caption {
                    text: qsTr("Power")
                }

                Caption {
                    text: qsTr("Last 2 min")
                    color: Utility.getAppHexColor("disabledText")
                }
            }

            Caption {
                anchors.right: traces.left
                anchors.rightMargin: 6
                anchors.verticalCenter: traces.top
                text: traces.speedTop
                color: Utility.getAppHexColor("lightAccent")
                font.pixelSize: 10
            }

            Caption {
                anchors.left: traces.right
                anchors.leftMargin: 6
                anchors.verticalCenter: traces.top
                text: traces.powerTop
                font.pixelSize: 10
            }

            Shape {
                id: traces
                property real zero: height * 0.8
                property real speedTop: ceiling(0)
                property real powerTop: ceiling(1)
                property var speed: line(0, speedTop)
                x: 24
                y: 36
                width: parent.width - stats.width - 86
                height: parent.height - 38
                preferredRendererType: Shape.CurveRenderer

                // The largest sample, rounded up to half a step of its decade
                function ceiling(column) {
                    var max = 1

                    for (var i = 0; i < history.length; i++) {
                        max = Math.max(max, history[i][column])
                    }

                    var step = Math.pow(10, Math.floor(Math.log10(max))) / 2
                    return Math.ceil(max / step) * step
                }

                // The newest sample is at the right end
                function line(column, max) {
                    var points = []

                    for (var i = 0; i < history.length; i++) {
                        points.push(Qt.point(width - (history.length - 1 - i) * width / 239,
                                             Math.min(Math.max(zero - zero * history[i][column] / max, 0), height)))
                    }

                    return points
                }

                ShapePath {
                    strokeColor: "transparent"
                    fillColor: Qt.alpha(Utility.getAppHexColor("lightAccent"), 0.2)

                    PathPolyline {
                        path: [Qt.point(traces.speed[0].x, traces.zero)].concat(traces.speed, [Qt.point(traces.width, traces.zero)])
                    }
                }

                ShapePath {
                    strokeColor: trackColor
                    strokeWidth: 1
                    startY: traces.zero

                    PathLine {
                        x: traces.width
                        y: traces.zero
                    }
                }

                ShapePath {
                    strokeColor: Utility.getAppHexColor("lightAccent")
                    strokeWidth: 2
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin

                    PathPolyline {
                        path: traces.speed
                    }
                }

                ShapePath {
                    strokeColor: Utility.getAppHexColor("normalText")
                    strokeWidth: 1.5
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin

                    PathPolyline {
                        path: traces.line(1, traces.powerTop)
                    }
                }
            }
        }

        // After the other tiles, or after the history strip
        Row {
            id: stats
            visible: faultName === ""
            x: wide ? page.width - 16 - width : odometerTile.x + odometerTile.width + page.gap
            y: wide ? strip.y + (strip.height - height) / 2 + 4 : page.lowerY + 2 * page.rowH
            width: wide ? 356 : odometerTile.width
            spacing: page.gap

            Tile {
                id: upTimeTile
                width: wide ? topSpeedTile.width : odometerTile.width
                title: qsTr("Uptime")
                value: "00:00:00"
            }

            Tile {
                id: topSpeedTile
                visible: wide
                width: (stats.width - 2 * page.gap) / 3
                title: qsTr("Top speed")
                value: "0"
                unit: useImperial ? "mph" : "km/h"
            }

            Tile {
                id: peakPowerTile
                visible: wide
                width: topSpeedTile.width
                title: qsTr("Peak power")
                value: Math.round(peakPower)
                unit: "W"
            }
        }

        Rectangle {
            id: faultCard
            visible: faultName !== ""
            x: wide ? stats.x : page.blockX
            y: stats.y
            width: wide ? stats.width : page.blockW
            height: tripTile.height
            radius: Utility.squareCorners ? 0 : 12
            color: Qt.alpha(Utility.getAppHexColor("danger"), 0.16)
            border.color: Qt.alpha(Utility.getAppHexColor("danger"), 0.6)

            FaultIcon {
                id: faultIcon
                x: compact ? 9 : 14
                anchors.verticalCenter: parent.verticalCenter
                width: compact ? 28 : 40
            }

            Grid {
                anchors.left: faultIcon.right
                anchors.leftMargin: compact ? 9 : 12
                anchors.verticalCenter: parent.verticalCenter
                columns: compact ? 2 : 1
                columnSpacing: 10
                rowSpacing: 3
                verticalItemAlignment: Grid.AlignVCenter

                Caption {
                    id: faultLabel
                    text: qsTr("Fault") + " · " + faultAge
                    color: Utility.getAppHexColor("dangerText")
                }

                Value {
                    width: Math.min(implicitWidth, faultCard.width - faultIcon.width - 60 - (compact ? faultLabel.width + 10 : 0))
                    elide: Text.ElideRight
                    text: faultTitle
                    font.pixelSize: compact ? 17 : 20
                }
            }

            Unit {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: "›"
                font.pixelSize: 26
            }

            MouseArea {
                anchors.fill: parent
                onClicked: faultSheet.open()
            }
        }
    }

    RtDataSettings {
        id: settingsDialog
        odometerValue: rtData.odometerValue
    }

    SheetDialog {
        id: faultSheet
        onClosed: faultName = ""

        Column {
            anchors.fill: parent
            topPadding: 12
            spacing: 10

            Row {
                width: parent.width
                spacing: 12

                FaultIcon {}

                Value {
                    width: parent.width - 52
                    anchors.verticalCenter: parent.verticalCenter
                    text: faultTitle
                    wrapMode: Text.Wrap
                    font.pixelSize: 20
                }
            }

            Text {
                width: parent.width
                text: UiText.faultDescription(VescIf.commands(), Utility, faultName)
                wrapMode: Text.Wrap
                color: Utility.getAppHexColor("normalText")
            }
        }
    }

    Timer {
        interval: 500
        repeat: true
        running: updateData
        onTriggered: history = history.concat([[hero.value, powerBar.value]]).slice(-240)
    }

    Connections {
        id: commandsUpdate
        target: mCommands

        function onValuesImuReceived(values, mask) {
            incline = values.pitch * 180 / Math.PI
        }

        function onValuesSetupReceived(values, mask) {
            var currentMax = Math.ceil(mMcConf.getParamDouble("l_current_max") / 5) * 5 * values.num_vescs
            var currentMin = Math.floor(mMcConf.getParamDouble("l_current_min") / 5) * 5 * values.num_vescs

            if (currentMax > currentMin) {
                currentBar.maximumValue = currentMax
                currentBar.minimumValue = currentMin
            }

            currentBar.sample(values.current_motor)
            hero.duty = Math.abs(values.duty_now) * 100.0
            hero.dutyLimit = mMcConf.getParamDouble("l_max_duty") * 100.0
            battery.value = values.battery_level * 100.0
            battery.voltage = values.v_in

            useImperial = VescIf.useImperialUnits()
            var impFact = useImperial ? 0.621371192 : 1.0

            var fl = mMcConf.getParamDouble("foc_motor_flux_linkage")
            var rpmMax = (values.v_in * 60.0) / (Math.sqrt(3.0) * 2.0 * Math.PI * fl)
            var speedFact = Math.max(((mMcConf.getParamInt("si_motor_poles") / 2.0) * 60.0 *
                                      mMcConf.getParamDouble("si_gear_ratio")) /
                                     (mMcConf.getParamDouble("si_wheel_diameter") * Math.PI), 1e-3)
            var speedMax = Math.ceil((3.6 * rpmMax / speedFact * impFact) / 10.0) * 10.0

            if (speedMax > 0 && (speedMax > hero.maximumValue || speedMax < (hero.maximumValue * 0.6))) {
                hero.maximumValue = speedMax
            }

            var speedNow = values.speed * 3.6 * impFact
            hero.value = Math.abs(speedNow)
            hero.speedText = Math.round(VescIf.speedGaugeUseNegativeValues() ? speedNow : Math.abs(speedNow))
            topSpeed = Math.max(topSpeed, Math.abs(values.speed))
            topSpeedTile.value = Math.round(topSpeed * 3.6 * impFact)

            var powerMax = Math.ceil(Math.min(values.v_in * Math.min(mMcConf.getParamDouble("l_in_current_max"),
                                                                      mMcConf.getParamDouble("l_current_max")),
                                              mMcConf.getParamDouble("l_watt_max")) * values.num_vescs / 1000.0) * 1000.0
            var powerMin = Math.floor(Math.max(values.v_in * Math.max(mMcConf.getParamDouble("l_in_current_min"),
                                                                       mMcConf.getParamDouble("l_current_min")),
                                               mMcConf.getParamDouble("l_watt_min")) * values.num_vescs / 1000.0) * 1000.0

            if (powerMax > powerMin &&
                    (powerMax > powerBar.maximumValue || powerMax < (powerBar.maximumValue * 0.6))) {
                powerBar.maximumValue = powerMax
                powerBar.minimumValue = powerMin
            }

            powerBar.sample(values.current_in * values.v_in)
            peakPower = Math.max(peakPower, powerBar.value)

            var alpha = 0.05
            var efficiencyNow = Math.max(Math.min(values.current_in * values.v_in / Math.max(Math.abs(speedNow), 1e-6), 60), -60)
            efficiency_lpf = (1.0 - alpha) * efficiency_lpf + alpha * efficiencyNow

            var wh_km_total = (values.watt_hours - values.watt_hours_charged) /
                    Math.max(values.tachometer_abs / 1000.0, 1e-10) / impFact
            var range = values.battery_wh / wh_km_total
            consumptionBar.peak = wh_km_total
            consumptionBar.note = wh_km_total < 999.0 ? wh_km_total.toFixed(1) : "∞"
            battery.range = range < 999.0 ? range.toFixed(range < 10 ? 1 : 0) : "∞"

            odometerValue = values.odometer
            upTimeTile.value = new Date(values.uptime_ms).toISOString().substr(11, 8)
            odometerTile.value = ((values.odometer * impFact) / 1000.0).toFixed(1)
            tripTile.value = ((values.tachometer_abs * impFact) / 1000.0).toFixed(1)

            escTemp.value = values.temp_mos
            escTemp.start = mMcConf.getParamDouble("l_temp_fet_start")
            escTemp.end = mMcConf.getParamDouble("l_temp_fet_end")
            motorTemp.value = values.temp_motor
            motorTemp.start = mMcConf.getParamDouble("l_temp_motor_start")
            motorTemp.end = mMcConf.getParamDouble("l_temp_motor_end")

            var fault = values.fault_code !== 0

            if (fault) {
                if (!faultActive || faultName !== values.fault_str) {
                    VescIf.emitStatusMessage(values.fault_str, false)
                }

                faultName = values.fault_str
                faultTime = Date.now()
            }

            faultActive = fault

            if (faultName !== "") {
                var age = Math.floor((Date.now() - faultTime) / 1000)
                faultAge = fault ? qsTr("now") : qsTr("%1:%2 ago").arg(Math.floor(age / 60)).arg(("0" + age % 60).slice(-2))
            }
        }
    }
}
