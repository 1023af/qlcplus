/*
  Q Light Controller Plus
  PopupScriptLights.qml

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

/* Guião -> Luzes: a look per scene of a play script (or of a short prompt),
   then real QLC+ functions and a cue list. The scenes are shared with the
   Script tab of the Live page. */
CustomPopupDialog
{
    id: popupRoot
    width: mainView.width * 0.7
    height: mainView.height * 0.85
    title: "Guião → Luzes"
    standardButtons: Dialog.Close

    // QLC+ palette, to change a colour with a click
    readonly property var palette: [ "#ff0000", "#ff9900", "#ffff00", "#00ff00", "#00ffff",
                                     "#0000ff", "#9900ff", "#ff00ff", "#ffffff" ]
    function nextColor(c)
    {
        var lc = String(c).toLowerCase()
        var i = palette.indexOf(lc)
        return palette[(i + 1) % palette.length]
    }

    onOpened: liveTools.reloadDesign()

    contentItem:
        ColumnLayout
        {
            spacing: 8

            RobotoText
            {
                Layout.fillWidth: true
                Layout.preferredHeight: UISettings.iconSizeDefault * 2.4
                wrapText: true
                labelColor: UISettings.fgMedium
                label: "Escreve o que queres, por exemplo \"peça de terror numa floresta, começa calma e acaba numa festa, 6 cenas\", " +
                       "ou deixa vazio para usar o guião da aba Guião da página Live" +
                       (liveTools.scriptAvailable ? " (há um guião guardado)." : " (ainda não há guião guardado).") +
                       " Depois ajusta as cenas e carrega em Criar no QLC+: ficam Scenes, Sequences e uma cue list que editas aqui."
            }

            Rectangle
            {
                Layout.fillWidth: true
                Layout.preferredHeight: UISettings.bigItemHeight
                color: UISettings.bgControl
                radius: 3

                ScrollView
                {
                    anchors.fill: parent
                    anchors.margins: 4

                    TextArea
                    {
                        id: promptText
                        color: UISettings.fgMain
                        font.family: UISettings.robotoFontName
                        font.pixelSize: UISettings.textSizeDefault
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        placeholderText: "Prompt (vazio = usar o guião)"
                        placeholderTextColor: UISettings.fgMedium
                        background: null
                    }
                }
            }

            RowLayout
            {
                Layout.fillWidth: true

                RobotoText { label: "Peça" }
                CustomTextEdit
                {
                    id: titleEdit
                    Layout.fillWidth: true
                    text: liveTools.designTitle
                    onEditingFinished: liveTools.designTitle = text
                }

                GenericButton
                {
                    width: UISettings.bigItemHeight * 1.6
                    height: UISettings.listItemHeight
                    label: "✨ Criar cenas"
                    enabled: !liveTools.designBusy
                    onClicked: liveTools.designFromText(promptText.text, false)
                }
                GenericButton
                {
                    width: UISettings.bigItemHeight * 1.6
                    height: UISettings.listItemHeight
                    label: liveTools.designBusy ? "A pensar…" : "🤖 Com IA"
                    enabled: !liveTools.designBusy
                    onClicked:
                    {
                        if (!liveTools.claudeConfigured)
                            mainView.openSceneAssistant()
                        else
                            liveTools.designFromText(promptText.text, true)
                    }
                }
            }

            RobotoText
            {
                Layout.fillWidth: true
                Layout.preferredHeight: UISettings.iconSizeDefault * 0.8
                visible: !liveTools.claudeConfigured
                wrapText: true
                fontSize: UISettings.textSizeDefault * 0.85
                labelColor: UISettings.fgMedium
                label: "Para usar a IA, põe a chave da Claude no Assistant (botão API key…). Sem chave, as cenas são criadas pelas regras locais."
            }

            ListView
            {
                id: sceneList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: liveTools.designScenes
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: CustomScrollBar { }

                delegate:
                    Rectangle
                    {
                        width: sceneList.width - 16
                        height: UISettings.listItemHeight * 2.2
                        color: UISettings.bgMedium
                        radius: 4

                        RowLayout
                        {
                            anchors.fill: parent
                            anchors.margins: 4
                            spacing: 6

                            // main colour / second colour: click to change
                            Rectangle
                            {
                                Layout.preferredWidth: UISettings.listItemHeight * 0.9
                                Layout.fillHeight: true
                                radius: 3
                                color: modelData.color
                                border.color: "#000"
                                MouseArea
                                {
                                    anchors.fill: parent
                                    onClicked: liveTools.setDesignValue(index, "color", popupRoot.nextColor(modelData.color))
                                }
                            }
                            Rectangle
                            {
                                Layout.preferredWidth: UISettings.listItemHeight * 0.9
                                Layout.fillHeight: true
                                radius: 3
                                color: modelData.alt
                                border.color: "#000"
                                MouseArea
                                {
                                    anchors.fill: parent
                                    onClicked: liveTools.setDesignValue(index, "alt", popupRoot.nextColor(modelData.alt))
                                }
                            }

                            ColumnLayout
                            {
                                Layout.fillWidth: true
                                spacing: 0
                                CustomTextEdit
                                {
                                    Layout.fillWidth: true
                                    text: modelData.title
                                    onEditingFinished: liveTools.setDesignValue(index, "title", text)
                                }
                                RobotoText
                                {
                                    Layout.fillWidth: true
                                    height: UISettings.listItemHeight * 0.8
                                    fontSize: UISettings.textSizeDefault * 0.8
                                    labelColor: UISettings.fgMedium
                                    label: modelData.reason
                                }
                            }

                            CustomComboBox
                            {
                                Layout.preferredWidth: UISettings.bigItemHeight * 1.7
                                height: UISettings.listItemHeight
                                model: liveTools.designEffects()
                                currValue: modelData.effect
                                onValueChanged: (value) => { if (value !== modelData.effect) liveTools.setDesignValue(index, "effect", value) }
                            }

                            RobotoText { label: "Nível" }
                            CustomSpinBox
                            {
                                from: 0
                                to: 100
                                suffix: "%"
                                value: modelData.level
                                onValueModified: liveTools.setDesignValue(index, "level", value)
                            }

                            RobotoText { label: "Fade" }
                            CustomDoubleSpinBox
                            {
                                realFrom: 0
                                realTo: 60
                                realStep: 0.5
                                decimals: 1
                                suffix: "s"
                                realValue: modelData.fade
                                onRealValueChanged: if (Math.abs(realValue - modelData.fade) > 0.01) liveTools.setDesignValue(index, "fade", realValue)
                            }

                            IconButton
                            {
                                Layout.preferredWidth: UISettings.iconSizeMedium
                                Layout.preferredHeight: UISettings.iconSizeMedium
                                faSource: FontAwesome.fa_xmark
                                faColor: UISettings.fgMain
                                tooltip: "Tirar esta cena"
                                onClicked: liveTools.removeDesignScene(index)
                            }
                        }
                    }
            }

            RobotoText
            {
                Layout.fillWidth: true
                Layout.preferredHeight: UISettings.iconSizeDefault * 1.6
                visible: label !== ""
                wrapText: true
                label: liveTools.designStatus
            }

            RowLayout
            {
                Layout.fillWidth: true
                GenericButton
                {
                    width: UISettings.bigItemHeight * 1.4
                    height: UISettings.listItemHeight
                    label: "Limpar"
                    enabled: liveTools.designScenes.length > 0
                    onClicked: liveTools.clearDesign()
                }
                Item { Layout.fillWidth: true }
                GenericButton
                {
                    width: UISettings.bigItemHeight * 2.4
                    height: UISettings.listItemHeight
                    label: "🎛️ Criar no QLC+"
                    enabled: liveTools.designScenes.length > 0
                    onClicked:
                    {
                        liveTools.designTitle = titleEdit.text
                        liveTools.createDesignFunctions()
                    }
                }
            }
        }
}
