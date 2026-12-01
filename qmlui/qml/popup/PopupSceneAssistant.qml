/*
  Q Light Controller Plus
  PopupSceneAssistant.qml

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
    width: mainView.width * 0.6
    height: mainView.height * 0.8
    title: qsTr("Scene Assistant")
    standardButtons: Dialog.Close

    function kindIcon(kind)
    {
        switch (kind)
        {
            case "chaser": return "qrc:/chaser.svg"
            case "efx": return "qrc:/efx.svg"
            case "collection": return "qrc:/collection.svg"
        }
        return "qrc:/scene.svg"
    }

    contentItem:
        ColumnLayout
        {
            spacing: 8

            RobotoText
            {
                Layout.fillWidth: true
                wrapText: true
                labelColor: UISettings.fgMedium
                label: qsTr("Describe the look in Portuguese or English, e.g. \"moving heads vermelhos a rodar devagar, pars azuis a 50%\". " +
                            "The functions are created in the Function Manager, nothing is started.")
            }

            Rectangle
            {
                Layout.fillWidth: true
                Layout.preferredHeight: UISettings.bigItemHeight * 1.2
                color: UISettings.bgControl
                radius: 3

                ScrollView
                {
                    anchors.fill: parent
                    anchors.margins: 4

                    TextArea
                    {
                        id: requestText
                        color: UISettings.fgMain
                        font.family: UISettings.robotoFontName
                        font.pixelSize: UISettings.textSizeDefault
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        placeholderText: qsTr("What should the lights do?")
                        placeholderTextColor: UISettings.fgMedium
                        background: null
                    }
                }
            }

            RowLayout
            {
                Layout.fillWidth: true

                RobotoText { label: qsTr("Engine") }

                CustomComboBox
                {
                    width: UISettings.bigItemHeight * 2.5
                    height: UISettings.listItemHeight
                    model: [
                        { mLabel: qsTr("Local (offline)"), mValue: 0 },
                        { mLabel: qsTr("Claude (internet)"), mValue: 1 }
                    ]
                    currValue: liveTools.assistantEngine
                    onValueChanged: (value) => liveTools.assistantEngine = value
                }

                GenericButton
                {
                    width: UISettings.bigItemHeight * 1.5
                    height: UISettings.listItemHeight
                    visible: liveTools.assistantEngine === 1
                    label: qsTr("API key...")
                    onClicked:
                    {
                        keyInput.text = ""
                        modelInput.text = liveTools.claudeModel
                        keyPopup.open()
                    }
                }

                Item { Layout.fillWidth: true }

                GenericButton
                {
                    width: UISettings.bigItemHeight * 1.5
                    height: UISettings.listItemHeight
                    label: liveTools.assistantBusy ? qsTr("Wait...") : qsTr("Propose")
                    enabled: !liveTools.assistantBusy && requestText.text.trim() !== ""
                    onClicked: liveTools.generate(requestText.text)
                }
            }

            ListView
            {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: liveTools.proposal
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: CustomScrollBar { }

                delegate:
                    RowLayout
                    {
                        width: ListView.view.width
                        height: UISettings.listItemHeight
                        spacing: 6

                        Image
                        {
                            Layout.preferredWidth: UISettings.iconSizeMedium * 0.8
                            Layout.preferredHeight: Layout.preferredWidth
                            source: popupRoot.kindIcon(modelData.kind)
                            sourceSize: Qt.size(width, height)
                        }
                        RobotoText
                        {
                            Layout.preferredWidth: parent.width * 0.35
                            label: modelData.name
                        }
                        RobotoText
                        {
                            Layout.fillWidth: true
                            labelColor: UISettings.fgMedium
                            label: modelData.description
                        }
                    }
            }

            RobotoText
            {
                Layout.fillWidth: true
                visible: label !== ""
                wrapText: true
                label: liveTools.assistantNotes
            }

            RowLayout
            {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                GenericButton
                {
                    width: UISettings.bigItemHeight * 2
                    height: UISettings.listItemHeight
                    label: qsTr("Create functions")
                    enabled: liveTools.canCreate
                    onClicked: liveTools.createProposal()
                }
            }

            CustomPopupDialog
            {
                id: keyPopup
                title: qsTr("Claude API key")
                standardButtons: Dialog.Ok | Dialog.Cancel

                contentItem:
                    GridLayout
                    {
                        columns: 2

                        RobotoText
                        {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            wrapText: true
                            label: qsTr("Anthropic API key, stored in the QLC+ settings of this computer. " +
                                        "Only the fixture list (names, types, capabilities) and your text are sent.") +
                                   (liveTools.claudeConfigured ? "\n" + qsTr("A key is already set: leave the field empty to keep it.") : "")
                        }
                        RobotoText { label: qsTr("Key") }
                        CustomTextEdit
                        {
                            id: keyInput
                            Layout.fillWidth: true
                            echoMode: TextInput.Password
                        }
                        RobotoText { label: qsTr("Model") }
                        CustomTextEdit
                        {
                            id: modelInput
                            Layout.fillWidth: true
                        }
                        GenericButton
                        {
                            Layout.columnSpan: 2
                            height: UISettings.listItemHeight
                            width: UISettings.bigItemHeight * 2
                            visible: liveTools.claudeConfigured
                            label: qsTr("Remove the stored key")
                            onClicked: { liveTools.removeClaudeKey(); keyPopup.close() }
                        }
                    }

                onAccepted: liveTools.setClaudeSettings(keyInput.text, modelInput.text)
            }
        }
}
