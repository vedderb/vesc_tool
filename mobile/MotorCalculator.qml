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
// Versioned so that DoubleSpinBox is the one in this directory and not the one in Qt Quick Controls 6.12
import QtQuick.Controls 2.10
import QtQuick.Layouts

import Vedder.vesc.vescinterface 1.0
import Vedder.vesc.utility 1.0

SheetDialog {
    id: sheet
    title: qsTr("Motor Calculator")
    iconSource: "qrc" + Utility.getThemePath() + "icons/Calculator-96.png"
    fullHeight: true

    property var sections: []

    function calc() {
        sections = Utility.motorCalc(VescIf.mcConfig(), voltageBox.realValue)
    }

    onAboutToShow: {
        voltageBox.realValue = VescIf.mcConfig().getParamDouble("l_max_vin")
        calc()
    }

    Connections {
        target: VescIf.mcConfig()
        enabled: sheet.visible

        function onUpdated() { sheet.calc() }
        function onParamChanged() { sheet.calc() }
    }

    Flickable {
        anchors.fill: parent
        clip: true
        contentHeight: column.implicitHeight
        flickableDirection: Flickable.VerticalFlick

        ColumnLayout {
            id: column
            width: parent.width
            spacing: 6

            RowLayout {
                Layout.fillWidth: true

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Input voltage")
                    color: Utility.getAppHexColor("lightText")
                }

                DoubleSpinBox {
                    id: voltageBox
                    decimals: 1
                    realFrom: 1.0
                    realTo: 1000.0
                    realStepSize: 1.0
                    suffix: " V"
                    onRealValueChanged: sheet.calc()
                }
            }

            Text {
                Layout.fillWidth: true
                visible: sheet.sections.length === 0
                wrapMode: Text.WordWrap
                text: qsTr("Set the motor resistance, inductance, flux linkage and poles first, e.g. with the FOC detection.")
                color: Utility.getAppHexColor("lightText")
            }

            Repeater {
                model: sheet.sections

                ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 4

                    SectionHeader {
                        text: modelData.title
                    }

                    Repeater {
                        model: modelData.rows

                        // Name above the value, as the values are too long to fit beside them on a phone
                        ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 0

                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: modelData[0]
                                color: Utility.getAppHexColor("disabledText")
                                font.pointSize: 11
                            }

                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: modelData[1]
                                color: Utility.getAppHexColor("lightText")
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        Layout.topMargin: 2
                        wrapMode: Text.WordWrap
                        text: modelData.note
                        color: Utility.getAppHexColor("disabledText")
                        font.pointSize: 11
                    }
                }
            }
        }
    }
}
