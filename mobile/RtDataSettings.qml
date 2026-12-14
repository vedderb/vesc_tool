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

import QtQuick 2.5
import QtQuick.Controls 2.10
import QtQuick.Layouts 1.3
import QtQuick.Controls.Material as M
import Vedder.vesc.utility 1.0

import Vedder.vesc.vescinterface 1.0

// Settings sheet of the dashboard, shared by its layouts
SheetDialog {
    property int odometerValue: 0
    property real impFact: 1.0

    acceptText: qsTr("Apply")

    onAboutToShow: {
        impFact = VescIf.useImperialUnits() ? 0.621371192 : 1.0
        odometerBox.realValue = odometerValue*impFact/1000.0
        negSpeedBox.checked = VescIf.speedGaugeUseNegativeValues()
        layoutBar.currentIndex = VescIf.rtDataLayout()
    }

    onAccepted: {
        VescIf.setSpeedGaugeUseNegativeValues(negSpeedBox.checked)
        VescIf.commands().emitEmptySetupValues()
    }

    // Changing the layout replaces the page that owns this sheet, so that waits until it has closed
    onClosed: {
        if (result === Dialog.Accepted) {
            VescIf.setRtDataLayout(layoutBar.currentIndex)
            VescIf.storeSettings()
        }
    }

    ColumnLayout {
        anchors.fill: parent

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: parent.width

            ColumnLayout {
                anchors.fill: parent
                spacing: 10

                GroupBox {
                    M.Material.roundedScale: Utility.squareCorners ? M.Material.NotRounded : M.Material.ExtraSmallScale
                    title: qsTr("Update Odometer")
                    Layout.fillWidth: true

                    RowLayout {
                        anchors.fill: parent

                        DoubleSpinBox {
                            id: odometerBox
                            decimals: 2
                            realFrom: 0.0
                            realTo: 20000000
                            Layout.fillWidth: true
                        }

                        UiControls.Button {
                            text: "Set"

                            onClicked: {
                                VescIf.commands().setOdometer(Math.round(odometerBox.realValue*1000/impFact))
                            }
                        }
                    }
                }

                GroupBox {
                    M.Material.roundedScale: Utility.squareCorners ? M.Material.NotRounded : M.Material.ExtraSmallScale
                    title: qsTr("Settings")
                    Layout.fillWidth: true

                    UiControls.CheckBox {
                        id: negSpeedBox
                        anchors.fill: parent
                        text: "Use Negative Speed"
                    }
                }

                GroupBox {
                    M.Material.roundedScale: Utility.squareCorners ? M.Material.NotRounded : M.Material.ExtraSmallScale
                    title: qsTr("Layout")
                    Layout.fillWidth: true

                    SegmentedBar {
                        id: layoutBar
                        anchors.fill: parent
                        model: [qsTr("Classic"), qsTr("Modern")]
                        onActivated: function(index) { currentIndex = index }
                    }
                }
            }
        }
    }
}
