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
import QtQuick.Layouts
import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.configparams 1.0

// Chips for the subgroups of a parameter group, in one sliding row or wrapped
// onto several rows. A dot marks subgroups with unwritten changes.
Item {
    id: bar
    property ConfigParams params: null
    property string group: ""
    property var model: []
    property int currentIndex: 0
    property bool wrap: VescIf.wrapSubgroupTabs()
    readonly property int count: model.length
    readonly property var changedParams: params ? params.changedParams : []
    readonly property string currentText: currentIndex >= 0 && currentIndex < count ? model[currentIndex] : ""

    implicitHeight: wrap ? flow.height : 44
    // Keeps the pills in place, the chips reach above and below them
    Layout.topMargin: wrap ? -2 : -6
    Layout.bottomMargin: wrap ? -2 : -6

    function hasChanges(subgroup) {
        var names = params.getParamsFromSubgroup(group, subgroup)
        return changedParams.some(function(p) { return names.indexOf(p) >= 0 })
    }

    onModelChanged: currentIndex = 0

    Connections {
        target: VescIf

        function onWrapSubgroupTabsChanged(wrap) {
            bar.wrap = wrap
        }
    }

    Component {
        id: chip

        Chip {
            // Wrapped rows stand closer than the touch targets of one row would
            topInset: bar.wrap ? 2 : 6
            text: modelData
            checked: index === bar.currentIndex
            dot: bar.changedParams.length > 0 && bar.hasChanges(modelData)
            onClicked: bar.currentIndex = index
        }
    }

    ListView {
        anchors.fill: parent
        visible: !bar.wrap
        model: bar.model
        currentIndex: bar.currentIndex
        orientation: ListView.Horizontal
        spacing: 6
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 200
        delegate: chip
    }

    Flow {
        id: flow
        width: parent.width
        visible: bar.wrap
        spacing: 6

        Repeater {
            model: bar.model
            delegate: chip
        }
    }
}
