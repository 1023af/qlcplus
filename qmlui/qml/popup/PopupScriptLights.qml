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

    readonly property var zoneKeys: [ "color", "alt", "color3", "color4" ]
    function zoneChoices()
    {
        var list = []
        for (var i = 0; i < liveTools.designZones.length; i++)
            list.push({ mLabel: liveTools.designZones[i].name, mValue: i })
        list.push({ mLabel: "Fora da peça", mValue: -1 })
        return list
    }

    onOpened: liveTools.reloadDesign()

    // the QLC+ colours, black (zone off) and any colour by its code
    Popup
    {
        id: colorPicker
        property int cue: -1
        property string key: "color"
        width: UISettings.listItemHeight * 6.4
        height: UISettings.listItemHeight * 4.2
        modal: true
        padding: 6
        background: Rectangle { color: UISettings.bgMedium; border.color: UISettings.fgMedium; radius: 4 }

        function openFor(cueIndex, zoneKey, item)
        {
            cue = cueIndex
            key = zoneKey
            var p = item.mapToItem(popupRoot.contentItem, 0, item.height)
            x = Math.min(p.x, popupRoot.width - width - 20)
            y = p.y
            hexEdit.text = ""
            open()
        }
        function pick(c)
        {
            liveTools.setDesignValue(cue, key, c)
            close()
        }

        ColumnLayout
        {
            anchors.fill: parent
            spacing: 4
            Grid
            {
                columns: 5
                spacing: 4
                Repeater
                {
                    model: popupRoot.palette.concat([ "#ffcc00", "#000000" ])
                    Rectangle
                    {
                        width: UISettings.listItemHeight
                        height: UISettings.listItemHeight * 0.8
                        radius: 3
                        color: modelData
                        border.color: UISettings.fgMedium
                        Text
                        {
                            anchors.centerIn: parent
                            text: modelData === "#000000" ? "off" : ""
                            color: "#999"
                            font.pixelSize: UISettings.textSizeDefault * 0.7
                        }
                        MouseArea { anchors.fill: parent; onClicked: colorPicker.pick(modelData) }
                    }
                }
            }
            RowLayout
            {
                Layout.fillWidth: true
                RobotoText { label: "#" }
                CustomTextEdit
                {
                    id: hexEdit
                    Layout.fillWidth: true
                    onEditingFinished: if (/^[0-9a-fA-F]{6}$/.test(text)) colorPicker.pick("#" + text)
                }
            }
        }
    }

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
                Layout.preferredHeight: UISettings.bigItemHeight * 0.6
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

            // Zones: which light plays which colour. A light in no zone plays zone 1
            GenericButton
            {
                Layout.fillWidth: true
                height: UISettings.listItemHeight
                label: (zonesBox.visible ? "▾ " : "▸ ") + "Zonas de luzes (" + liveTools.designZones.length + ")" +
                       "  ·  cada zona tem a sua cor em cada cue"
                onClicked: zonesBox.visible = !zonesBox.visible
            }

            Rectangle
            {
                id: zonesBox
                visible: false
                Layout.fillWidth: true
                Layout.preferredHeight: zonesCol.implicitHeight + 12
                color: UISettings.bgMedium
                radius: 4

                ColumnLayout
                {
                    id: zonesCol
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 4

                    RowLayout
                    {
                        Layout.fillWidth: true
                        RobotoText { label: "Zonas" }
                        CustomSpinBox
                        {
                            from: 1
                            to: 4
                            value: liveTools.designZones.length
                            onValueModified: liveTools.setDesignZoneCount(value)
                        }
                        Repeater
                        {
                            model: liveTools.designZones
                            CustomTextEdit
                            {
                                Layout.fillWidth: true
                                text: modelData.name
                                onEditingFinished: liveTools.setDesignZoneName(index, text)
                            }
                        }
                    }

                    Repeater
                    {
                        model: liveTools.designFixtures
                        RowLayout
                        {
                            Layout.fillWidth: true
                            RobotoText
                            {
                                Layout.fillWidth: true
                                label: modelData.name
                            }
                            CustomComboBox
                            {
                                id: zoneCombo
                                Layout.preferredWidth: UISettings.bigItemHeight * 2.2
                                height: UISettings.listItemHeight
                                // the value first, then the entries: given the other way
                                // round the combo settles on its first entry
                                Component.onCompleted: { currValue = modelData.zone; model = popupRoot.zoneChoices() }
                                // only a choice made in the open list
                                onValueChanged: (value) => { if (zoneCombo.popup.visible && value !== modelData.zone) liveTools.setDesignFixtureZone(modelData.id, value) }
                            }
                        }
                    }

                    RobotoText
                    {
                        Layout.fillWidth: true
                        Layout.preferredHeight: UISettings.iconSizeDefault * 1.2
                        wrapText: true
                        fontSize: UISettings.textSizeDefault * 0.8
                        labelColor: UISettings.fgMedium
                        label: "Uma luz nova entra na zona 1. \"Fora da peça\" = as cues não lhe tocam (ex.: luz de frente da sala). " +
                               "Depois de mudares as zonas carrega em Criar no QLC+."
                    }
                }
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
                        id: cueRow
                        property int cueIndex: index
                        property var cue: modelData
                        width: sceneList.width - 16
                        height: UISettings.listItemHeight * 2.5 + 8
                        color: UISettings.bgMedium
                        radius: 4

                        ColumnLayout
                        {
                            anchors.fill: parent
                            anchors.margins: 4
                            spacing: 4

                            RowLayout
                            {
                                Layout.fillWidth: true
                                Layout.preferredHeight: UISettings.listItemHeight
                                spacing: 6

                                RobotoText
                                {
                                    Layout.preferredWidth: UISettings.listItemHeight * 0.9
                                    label: (cueRow.cueIndex + 1) + "."
                                }

                                // one colour per zone: click to change
                                Repeater
                                {
                                    model: liveTools.designZones
                                    Rectangle
                                    {
                                        Layout.preferredWidth: UISettings.listItemHeight * 0.9
                                        Layout.preferredHeight: UISettings.listItemHeight * 0.9
                                        radius: 3
                                        color: cueRow.cue.colors[index]
                                        border.color: UISettings.fgMedium
                                        MouseArea
                                        {
                                            anchors.fill: parent
                                            onClicked: colorPicker.openFor(cueRow.cueIndex, popupRoot.zoneKeys[index], parent)
                                        }
                                        Text
                                        {
                                            anchors.centerIn: parent
                                            text: cueRow.cue.colors[index] === "#000000" ? "off" : ""
                                            color: "#888"
                                            font.pixelSize: UISettings.textSizeDefault * 0.6
                                        }
                                    }
                                }

                                CustomTextEdit
                                {
                                    Layout.fillWidth: true
                                    text: cueRow.cue.title
                                    onEditingFinished: liveTools.setDesignValue(cueRow.cueIndex, "title", text)
                                }

                                CustomComboBox
                                {
                                    id: effectCombo
                                    Layout.preferredWidth: UISettings.bigItemHeight * 1.7
                                    height: UISettings.listItemHeight
                                    Component.onCompleted: { currValue = cueRow.cue.effect; model = liveTools.designEffects() }
                                    onValueChanged: (value) => { if (effectCombo.popup.visible && value !== cueRow.cue.effect) liveTools.setDesignValue(cueRow.cueIndex, "effect", value) }
                                }
                                RobotoText { label: "Vel."; visible: cueRow.cue.effect > 0 }
                                CustomSpinBox
                                {
                                    visible: cueRow.cue.effect > 0
                                    from: 0
                                    to: 100
                                    suffix: "%"
                                    value: cueRow.cue.speed
                                    onValueModified: liveTools.setDesignValue(cueRow.cueIndex, "speed", value)
                                }

                                RobotoText { label: "Nível" }
                                CustomSpinBox
                                {
                                    from: 0
                                    to: 100
                                    suffix: "%"
                                    value: cueRow.cue.level
                                    onValueModified: liveTools.setDesignValue(cueRow.cueIndex, "level", value)
                                }

                                RobotoText { label: "Fade" }
                                CustomDoubleSpinBox
                                {
                                    realFrom: 0
                                    realTo: 60
                                    realStep: 0.5
                                    decimals: 1
                                    suffix: "s"
                                    realValue: cueRow.cue.fade
                                    onRealValueChanged: if (Math.abs(realValue - cueRow.cue.fade) > 0.01) liveTools.setDesignValue(cueRow.cueIndex, "fade", realValue)
                                }

                                RobotoText { label: "Cascata" }   // the zones come in one after another (negative: last zone first)
                                CustomDoubleSpinBox
                                {
                                    realFrom: -5
                                    realTo: 5
                                    realStep: 0.5
                                    decimals: 1
                                    suffix: "s"
                                    realValue: cueRow.cue.cascade
                                    onRealValueChanged: if (Math.abs(realValue - cueRow.cue.cascade) > 0.01) liveTools.setDesignValue(cueRow.cueIndex, "cascade", realValue)
                                }
                            }

                            RowLayout
                            {
                                Layout.fillWidth: true
                                Layout.preferredHeight: UISettings.listItemHeight
                                spacing: 4

                                RobotoText { label: "Deixa"; labelColor: UISettings.fgMedium }
                                CustomTextEdit
                                {
                                    Layout.fillWidth: true
                                    text: cueRow.cue.reason
                                    onEditingFinished: liveTools.setDesignValue(cueRow.cueIndex, "reason", text)
                                }

                                RobotoText { label: "Notas"; labelColor: UISettings.fgMedium }   // sala, micros, som, vídeo
                                CustomTextEdit
                                {
                                    Layout.fillWidth: true
                                    text: cueRow.cue.tech
                                    onEditingFinished: liveTools.setDesignValue(cueRow.cueIndex, "tech", text)
                                }

                                Repeater
                                {
                                    model: [
                                        { icon: FontAwesome.fa_arrow_up, tip: "Subir" },
                                        { icon: FontAwesome.fa_arrow_down, tip: "Descer" },
                                        { icon: FontAwesome.fa_clone, tip: "Duplicar" },
                                        { icon: FontAwesome.fa_plus, tip: "Nova cue a seguir a esta" },
                                        { icon: FontAwesome.fa_camera, tip: "Gravar nesta cue o que está agora no palco" },
                                        { icon: FontAwesome.fa_xmark, tip: "Tirar esta cue" }
                                    ]
                                    IconButton
                                    {
                                        Layout.preferredWidth: UISettings.iconSizeMedium
                                        Layout.preferredHeight: UISettings.iconSizeMedium
                                        faSource: modelData.icon
                                        faColor: UISettings.fgMain
                                        tooltip: modelData.tip
                                        onClicked:
                                        {
                                            var i = cueRow.cueIndex
                                            switch (index)
                                            {
                                                case 0: liveTools.moveDesignScene(i, -1); break
                                                case 1: liveTools.moveDesignScene(i, 1); break
                                                case 2: liveTools.duplicateDesignScene(i); break
                                                case 3: liveTools.insertDesignScene(i); break
                                                case 4: liveTools.captureDesignScene(i); break
                                                case 5: liveTools.removeDesignScene(i); break
                                            }
                                        }
                                    }
                                }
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
                    width: UISettings.bigItemHeight * 2.2
                    height: UISettings.listItemHeight
                    label: "🖨 Folha de cues"
                    enabled: liveTools.designScenes.length > 0
                    onClicked:
                    {
                        liveTools.designTitle = titleEdit.text
                        liveTools.printCueSheet()
                    }
                }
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
