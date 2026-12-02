/*
  Q Light Controller Plus
  PopupMusicReactive.qml

  Copyright (c) Q Light Controller Plus

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

      http://www.apache.org/licenses/LICENSE-2.0.txt

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
*/

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

import org.qlcplus.classes 1.0
import "."

CustomPopupDialog
{
    id: popupRoot
    width: mainView.width * 0.75
    height: mainView.height * 0.85
    title: qsTr("Music Reactive")
    standardButtons: Dialog.Close

    property var functionModel: []
    property var triggerModel: [
        { mLabel: qsTr("Bass"), mValue: 0 },
        { mLabel: qsTr("Mid"), mValue: 1 },
        { mLabel: qsTr("Treble"), mValue: 2 },
        { mLabel: qsTr("Beat"), mValue: 3 },
        { mLabel: qsTr("Volume"), mValue: 4 }
    ]
    property var actionModel: [
        { mLabel: qsTr("Flash"), mValue: 0 },
        { mLabel: qsTr("Toggle"), mValue: 1 },
        { mLabel: qsTr("Intensity"), mValue: 2 }
    ]

    onOpened:
    {
        functionModel = liveTools.functionList()
        if (liveTools.devices.length === 0)
            liveTools.refreshDevices()
    }

    contentItem:
        ColumnLayout
        {
            spacing: 8

            /* source */
            RowLayout
            {
                Layout.fillWidth: true

                RobotoText { label: qsTr("Audio source") }

                CustomComboBox
                {
                    Layout.fillWidth: true
                    height: UISettings.listItemHeight
                    enabled: !liveTools.running && liveTools.devices.length > 0
                    model: liveTools.devices.length ? liveTools.devices : [ { mLabel: qsTr("No audio device found"), mValue: -1 } ]
                    currValue: liveTools.deviceIndex
                    onValueChanged: (value) => { if (value >= 0) liveTools.selectDevice(value) }
                }

                IconButton
                {
                    faSource: FontAwesome.fa_rotate
                    faColor: UISettings.fgMain
                    enabled: !liveTools.running
                    tooltip: qsTr("Search the audio devices again")
                    onClicked: liveTools.refreshDevices()
                }

                GenericButton
                {
                    width: UISettings.bigItemHeight * 1.5
                    height: UISettings.listItemHeight
                    label: liveTools.running ? qsTr("Stop") : qsTr("Start")
                    bgColor: liveTools.running ? "#b03030" : "#2e7d32"
                    enabled: liveTools.musicAvailable
                    onClicked: liveTools.toggleListening()
                }
            }

            RowLayout
            {
                Layout.fillWidth: true
                visible: liveTools.running || liveTools.musicStatus !== ""

                Rectangle
                {
                    visible: liveTools.running
                    width: UISettings.iconSizeDefault * 0.4
                    height: width
                    radius: width / 2
                    color: liveTools.receivingAudio ? "#40d040" : "#d04040"
                }
                RobotoText
                {
                    visible: liveTools.running
                    label: liveTools.receivingAudio ? qsTr("Audio is arriving") :
                                                      qsTr("No audio arriving: play something or choose another source")
                }
                RobotoText
                {
                    Layout.fillWidth: true
                    wrapText: true
                    labelColor: liveTools.musicStatus.indexOf(qsTr("Cannot start")) === 0 ? "#ff6060" : UISettings.fgMedium
                    label: liveTools.musicStatus
                }
            }

            RobotoText
            {
                Layout.fillWidth: true
                visible: liveTools.running
                wrapText: true
                fontSize: UISettings.textSizeDefault * 0.75
                labelColor: UISettings.fgMedium
                label: qsTr("Diagnostic: ") + liveTools.diagnostics
            }

            /* meters and analysis settings */
            RowLayout
            {
                Layout.fillWidth: true
                Layout.preferredHeight: UISettings.bigItemHeight * 1.6
                spacing: 10

                Repeater
                {
                    model: [
                        { name: qsTr("Bass"), color: "#e04040" },
                        { name: qsTr("Mid"), color: "#e0c040" },
                        { name: qsTr("Treble"), color: "#40a0e0" },
                        { name: qsTr("Volume"), color: "#60d060" }
                    ]

                    delegate:
                        ColumnLayout
                        {
                            Layout.fillHeight: true
                            Layout.preferredWidth: UISettings.bigItemHeight * 0.6

                            Rectangle
                            {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: UISettings.bgControl
                                border.width: liveTools.hits[index] ? 2 : 0
                                border.color: "white"

                                Rectangle
                                {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: parent.height * Math.min(1, Math.max(0, liveTools.levels[index]))
                                    color: modelData.color
                                }
                            }
                            RobotoText
                            {
                                Layout.alignment: Qt.AlignHCenter
                                fontSize: UISettings.textSizeDefault * 0.8
                                label: modelData.name
                            }
                        }
                }

                ColumnLayout
                {
                    Layout.preferredWidth: UISettings.bigItemHeight
                    Layout.alignment: Qt.AlignTop

                    Rectangle
                    {
                        id: beatLed
                        Layout.alignment: Qt.AlignHCenter
                        width: UISettings.iconSizeMedium
                        height: width
                        radius: width / 2
                        color: lit ? "#f04040" : "#333"
                        property bool lit: false

                        Timer { id: beatOff; interval: 100; onTriggered: beatLed.lit = false }
                        Connections
                        {
                            target: liveTools
                            function onSnapshotChanged()
                            {
                                if (liveTools.beat)
                                {
                                    beatLed.lit = true
                                    beatOff.restart()
                                }
                            }
                        }
                    }
                    RobotoText
                    {
                        Layout.alignment: Qt.AlignHCenter
                        label: qsTr("BPM") + " " + (liveTools.bpm > 0 ? liveTools.bpm : "--")
                    }
                }

                GridLayout
                {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    columns: 2

                    RobotoText { label: qsTr("Sensitivity") }
                    RowLayout
                    {
                        Slider
                        {
                            id: sensSlider
                            Layout.fillWidth: true
                            from: -100
                            to: 100
                            // logarithmic: x0.1 .. x10
                            value: Math.round(Math.log(liveTools.sensitivity) / Math.LN10 * 100)
                            onMoved: liveTools.sensitivity = Math.pow(10, value / 100)
                        }
                        RobotoText { label: "x" + liveTools.sensitivity.toFixed(2) }
                    }

                    RobotoText { label: qsTr("Automatic gain") }
                    CustomCheckBox
                    {
                        checked: liveTools.autoGain
                        onToggled: liveTools.autoGain = checked
                    }

                    RobotoText { label: qsTr("Hit threshold") }
                    CustomDoubleSpinBox
                    {
                        width: UISettings.bigItemHeight * 1.5
                        height: UISettings.listItemHeight
                        realFrom: 1.0
                        realTo: 5.0
                        realStep: 0.1
                        decimals: 1
                        suffix: ""
                        realValue: liveTools.threshold
                        onRealValueChanged: if (Math.abs(realValue - liveTools.threshold) > 0.001) liveTools.threshold = realValue
                    }

                    RobotoText { label: qsTr("Sync QLC+ tempo to the music") }
                    CustomCheckBox
                    {
                        checked: liveTools.syncTempo
                        onToggled: liveTools.syncTempo = checked
                    }
                }
            }

            /* rules */
            RowLayout
            {
                Layout.fillWidth: true
                RobotoText
                {
                    Layout.fillWidth: true
                    label: qsTr("Rules: what each part of the music does")
                }
                GenericButton
                {
                    width: UISettings.bigItemHeight * 1.5
                    height: UISettings.listItemHeight
                    label: qsTr("Add rule")
                    onClicked: liveTools.addRule()
                }
            }

            RowLayout
            {
                Layout.fillWidth: true
                visible: liveTools.rules.length > 0
                RobotoText { Layout.preferredWidth: UISettings.iconSizeDefault; label: qsTr("On"); fontSize: UISettings.textSizeDefault * 0.8 }
                RobotoText { Layout.preferredWidth: UISettings.bigItemHeight * 1.3; label: qsTr("Listens to"); fontSize: UISettings.textSizeDefault * 0.8 }
                RobotoText { Layout.preferredWidth: UISettings.bigItemHeight * 1.3; label: qsTr("Does"); fontSize: UISettings.textSizeDefault * 0.8 }
                RobotoText { Layout.fillWidth: true; label: qsTr("Function"); fontSize: UISettings.textSizeDefault * 0.8 }
                RobotoText { Layout.preferredWidth: UISettings.bigItemHeight * 1.4; label: qsTr("Hold (ms)"); fontSize: UISettings.textSizeDefault * 0.8 }
                RobotoText { Layout.preferredWidth: UISettings.bigItemHeight * 1.2; label: qsTr("Min %"); fontSize: UISettings.textSizeDefault * 0.8 }
                RobotoText { Layout.preferredWidth: UISettings.bigItemHeight * 1.2; label: qsTr("Max %"); fontSize: UISettings.textSizeDefault * 0.8 }
                Item { Layout.preferredWidth: UISettings.iconSizeDefault * 2 }
            }

            ListView
            {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: liveTools.rules
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: CustomScrollBar { }

                delegate:
                    RowLayout
                    {
                        width: ListView.view.width
                        height: UISettings.listItemHeight
                        property int ruleIndex: index

                        CustomCheckBox
                        {
                            Layout.preferredWidth: UISettings.iconSizeDefault
                            checked: modelData.enabled
                            onToggled: liveTools.setRuleValue(ruleIndex, "enabled", checked)
                        }
                        CustomComboBox
                        {
                            Layout.preferredWidth: UISettings.bigItemHeight * 1.3
                            height: UISettings.listItemHeight
                            model: popupRoot.triggerModel
                            currValue: modelData.trigger
                            onValueChanged: (value) => liveTools.setRuleValue(ruleIndex, "trigger", value)
                        }
                        CustomComboBox
                        {
                            Layout.preferredWidth: UISettings.bigItemHeight * 1.3
                            height: UISettings.listItemHeight
                            model: popupRoot.actionModel
                            currValue: modelData.action
                            onValueChanged: (value) => liveTools.setRuleValue(ruleIndex, "action", value)
                        }
                        CustomComboBox
                        {
                            Layout.fillWidth: true
                            height: UISettings.listItemHeight
                            model: popupRoot.functionModel
                            currValue: modelData.functionId
                            onValueChanged: (value) => liveTools.setRuleValue(ruleIndex, "functionId", value)
                        }
                        CustomSpinBox
                        {
                            Layout.preferredWidth: UISettings.bigItemHeight * 1.4
                            height: UISettings.listItemHeight
                            from: 10
                            to: 60000
                            stepSize: 10
                            enabled: modelData.action === 0
                            value: modelData.holdMs
                            onValueModified: liveTools.setRuleValue(ruleIndex, "holdMs", value)
                        }
                        CustomSpinBox
                        {
                            Layout.preferredWidth: UISettings.bigItemHeight * 1.2
                            height: UISettings.listItemHeight
                            from: 0
                            to: 100
                            enabled: modelData.action === 2
                            value: modelData.minIntensity
                            onValueModified: liveTools.setRuleValue(ruleIndex, "minIntensity", value)
                        }
                        CustomSpinBox
                        {
                            Layout.preferredWidth: UISettings.bigItemHeight * 1.2
                            height: UISettings.listItemHeight
                            from: 0
                            to: 100
                            enabled: modelData.action === 2
                            value: modelData.maxIntensity
                            onValueModified: liveTools.setRuleValue(ruleIndex, "maxIntensity", value)
                        }
                        IconButton
                        {
                            Layout.preferredWidth: UISettings.iconSizeDefault
                            height: UISettings.iconSizeDefault
                            faSource: FontAwesome.fa_bolt
                            faColor: "#ffd040"
                            tooltip: qsTr("Test: fire the function now, without music")
                            onClicked: liveTools.testRule(ruleIndex)
                        }
                        IconButton
                        {
                            Layout.preferredWidth: UISettings.iconSizeDefault
                            height: UISettings.iconSizeDefault
                            faSource: FontAwesome.fa_xmark
                            faColor: "#ff6060"
                            tooltip: qsTr("Remove this rule")
                            onClicked: liveTools.removeRule(ruleIndex)
                        }
                    }
            }

            RobotoText
            {
                Layout.fillWidth: true
                wrapText: true
                fontSize: UISettings.textSizeDefault * 0.8
                labelColor: UISettings.fgMedium
                label: qsTr("Flash: starts the function on every hit and stops it after the hold time. " +
                            "Toggle: starts/stops it on every hit. Intensity: keeps it running and the " +
                            "intensity follows the level. Settings and rules are saved in the project.")
            }
        }
}
