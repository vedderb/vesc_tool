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
import Vedder.vesc.utility 1.0

// Title, step chips and progress for the setup wizards
GridLayout {
    id: wizardHeader
    UiMetrics { id: metrics; item: wizardHeader }

    property string title: ""
    property var steps: []
    property int currentIndex: 0
    property bool clickable: false
    // Optional text per step, finished steps then show it
    property var summaries: []
    // Title, chips and step count share one row on landscape phones
    property bool compact: metrics.phoneLandscape
    // Desktop look: no progress bar, neutral finished steps, summaries shortened to fit the row
    property bool desktop: false

    signal stepClicked(int index)

    columns: compact ? 3 : 2
    rowSpacing: 10
    columnSpacing: compact ? 16 : 5

    Label {
        Layout.row: 0
        Layout.column: 0
        Layout.fillWidth: !wizardHeader.compact
        Layout.topMargin: 14
        Layout.leftMargin: 14
        text: wizardHeader.title
        font.pointSize: wizardHeader.desktop ? 14 : 15
        font.weight: Font.Medium
        color: Utility.getAppHexColor("titleText")
    }

    Text {
        Layout.row: 0
        Layout.column: wizardHeader.compact ? 2 : 1
        Layout.topMargin: 14
        Layout.rightMargin: 14
        text: qsTr("Step %1 of %2").arg(wizardHeader.currentIndex + 1).arg(wizardHeader.steps.length)
        font.pointSize: wizardHeader.desktop ? 9 : 10
        color: Utility.getAppHexColor("normalText")
    }

    ListView {
        id: stepList
        Layout.row: wizardHeader.compact ? 0 : 1
        Layout.column: wizardHeader.compact ? 1 : 0
        Layout.columnSpan: wizardHeader.compact ? 1 : 2
        Layout.fillWidth: true
        Layout.topMargin: wizardHeader.compact ? 14 : 0
        Layout.leftMargin: wizardHeader.compact ? 0 : 14
        Layout.rightMargin: wizardHeader.compact ? 0 : 14
        Layout.preferredHeight: wizardHeader.clickable ? 32 : 24
        orientation: ListView.Horizontal
        spacing: 6
        clip: true
        model: wizardHeader.steps
        currentIndex: wizardHeader.summaries.length > 0 ? wizardHeader.currentIndex : -1

        function label(i) {
            return (i < wizardHeader.currentIndex ? "✓ " : "") + wizardHeader.steps[i] +
                    (i < wizardHeader.currentIndex && wizardHeader.summaries[i] ? ": " + wizardHeader.summaries[i] : "")
        }

        // Share of its full width each finished step gets on the desktop, the steps to come keep theirs
        readonly property real doneScale: wizardHeader.desktop && wizardHeader.currentIndex > 0 ?
            Math.min(1, (width - spacing * (count - 1) - count * 24 -
                         labelMetrics.advanceWidth(wizardHeader.steps.slice(wizardHeader.currentIndex).join(""))) /
                     labelMetrics.advanceWidth(wizardHeader.steps.slice(0, wizardHeader.currentIndex).map((s, i) => label(i)).join(""))) : 1

        FontMetrics {
            id: labelMetrics
            font.weight: Font.Medium
        }

        delegate: wizardHeader.clickable ? stepChip : stepTag

        Component {
            id: stepTag

            Tag {
                tinted: index === wizardHeader.currentIndex
                opacity: index > wizardHeader.currentIndex ? 0.45 : 1.0
                Behavior on opacity { NumberAnimation { duration: 250 } }
                text: stepList.label(index)
            }
        }

        Component {
            id: stepChip

            Chip {
                property bool done: index < wizardHeader.currentIndex

                enabled: done
                tinted: done && !wizardHeader.desktop
                topInset: 0
                checked: index === wizardHeader.currentIndex
                // Steps still to come cannot be opened yet
                opacity: index > wizardHeader.currentIndex ? 0.45 : 1.0
                Behavior on opacity { NumberAnimation { duration: 250 } }
                text: done && stepList.doneScale < 1 ?
                          labelMetrics.elidedText(stepList.label(index), Text.ElideRight,
                                                  Math.floor(labelMetrics.advanceWidth(stepList.label(index)) * stepList.doneScale)) :
                          stepList.label(index)

                onClicked: wizardHeader.stepClicked(index)
            }
        }
    }

    ProgressBar {
        visible: !wizardHeader.desktop
        Layout.row: wizardHeader.compact ? 1 : 2
        Layout.column: 0
        Layout.columnSpan: wizardHeader.columns
        Layout.fillWidth: true
        Layout.leftMargin: 14
        Layout.rightMargin: 14
        value: (wizardHeader.currentIndex + 1) / wizardHeader.steps.length
    }
}
