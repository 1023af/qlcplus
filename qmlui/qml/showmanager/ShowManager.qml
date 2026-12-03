/*
  Q Light Controller Plus
  ShowManager.qml

  Copyright (c) Massimo Callegari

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
import QtQuick.Controls

import org.qlcplus.classes 1.0

import "TimeUtils.js" as TimeUtils
import "."

Rectangle
{
    id: showMgrContainer
    anchors.fill: parent
    color: "transparent"

    property string contextName: "SHOWMGR"

    property int trackHeight: UISettings.mediumItemHeight
    property int trackWidth: UISettings.bigItemHeight * 1.6

    property real timeScale: showManager.timeScale
    property real tickSize: showManager.tickSize
    property int headerHeight: UISettings.iconSizeMedium
    property real xViewOffset: 0
    property real vScrollBarWidth: showContents.ScrollBar.vertical && showContents.ScrollBar.vertical.visible ?
                                   showContents.ScrollBar.vertical.width : 0

    property int showID: showManager.currentShowID
    property int selectedTrackIndex: -1

    onShowIDChanged: renderAndCenter()
    Component.onCompleted: renderAndCenter()

    Connections
    {
        target: showManager
        // page the timeline forward while the cursor line nears the right
        // edge of the currently visible area, so playback stays in view
        function onCurrentTimeChanged()
        {
            if (showManager.isPlaying)
                followCursor()
        }
    }

    function centerView()
    {
        var xPos = TimeUtils.timeToSize(showManager.currentTime, timeScale, tickSize) - (timelineHeader.width / 2)
        if (xPos >= 0)
            xViewOffset = xPos
    }

    function cursorPixelX()
    {
        if (showManager.timeDivision === Show.Time)
            return TimeUtils.timeToSize(showManager.currentTime, timeScale, tickSize)
        else
            return TimeUtils.timeToBeatPosition(showManager.currentTime, tickSize, ioManager.bpmNumber, showManager.beatsDivision)
    }

    // jumps xViewOffset forward by a page when the cursor gets within a
    // small margin of the visible area's right edge. Left untouched
    // otherwise, so manual scrolling/flicking during playback isn't fought
    function followCursor()
    {
        var pageWidth = timelineHeader.width
        if (pageWidth <= 0)
            return

        var cursorX = cursorPixelX()
        var margin = pageWidth * 0.01
        var rightEdge = xViewOffset + pageWidth

        if (cursorX < rightEdge - margin)
            return

        var maxOffset = Math.max(0, timelineHeader.contentWidth - pageWidth)
        xViewOffset = Math.min(maxOffset, Math.max(0, cursorX - margin))
    }

    function renderAndCenter()
    {
        //console.log("Show Manager tick size: " + tickSize + "pixel")
        showManager.renderView(itemsArea.contentItem)
        centerView()
    }

    Rectangle
    {
        id: topBar
        width: showMgrContainer.width - rightPanel.width
        height: UISettings.iconSizeDefault
        z: 5
        gradient: Gradient
        {
            GradientStop { position: 0; color: UISettings.toolbarStartSub }
            GradientStop { position: 1; color: UISettings.toolbarEnd }
        }

        RowLayout
        {
            id: topBarRowLayout
            anchors.fill: parent
            y: 1

            spacing: 4

            RobotoText { label: qsTr("Name") }

            CustomTextEdit
            {
                width: showMgrContainer.width / 5
                height: parent.height - 10
                text: showManager.showName
                enabled: showManager.isEditing

                onTextEdited: showManager.showName = text
            }

            IconButton
            {
                id: colPickButton
                z: 2
                width: parent.height - 6
                height: width
                imgSource: "qrc:/color.svg"
                checkable: true
                enabled: showManager.isEditing
                tooltip: qsTr("Show items color")
                onCheckedChanged: colTool.visible = !colTool.visible

                ColorTool
                {
                    id: colTool
                    parent: mainView
                    x: colPickButton.x
                    y: UISettings.bigItemHeight //colPickButton.y + colPickButton.height
                    z: 15
                    visible: false

                    onToolColorChanged:
                        function(r, g, b, w, a, uv)
                        {
                            showManager.itemsColor = Qt.rgba(r, g, b, 1.0)
                        }
                    onClose: colPickButton.toggle()
                }
            }

            IconButton
            {
                id: lockItem
                z: 2
                width: parent.height - 6
                height: width
                imgSource: "qrc:/lock.svg"
                counter: showManager.selectedItemsCount

                function checkLockStatus()
                {
                    if (showManager.selectedItemsLocked())
                    {
                        imgSource = "qrc:/unlock.svg"
                        tooltip = qsTr("Unlock the selected items")
                    }
                    else
                    {
                        imgSource = "qrc:/lock.svg"
                        tooltip = qsTr("Lock the selected items")
                    }
                }

                onCounterChanged:
                {
                    checkLockStatus()
                }

                onClicked:
                {
                    var lock = showManager.selectedItemsLocked()
                    if (lock === true)
                        showManager.setSelectedItemsLock(false)
                    else
                        showManager.setSelectedItemsLock(true)
                    checkLockStatus()
                }
            }

            IconButton
            {
                id: gridButton
                z: 2
                width: parent.height - 6
                height: width
                imgSource: "qrc:/grid.svg"
                tooltip: qsTr("Snap to grid")
                checkable: true
                checked: showManager.gridEnabled
                onToggled: showManager.gridEnabled = checked
            }

            IconButton
            {
                id: stretchBtn
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_arrows_left_right_to_line
                faColor: "lightyellow"
                tooltip: qsTr("Stretch the original function")
                checkable: true
                checked: showManager.stretchFunctions
                onToggled: showManager.stretchFunctions = checked
            }

            IconButton
            {
                id: removeItem
                z: 2
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_minus
                faColor: "crimson"
                tooltip: qsTr("Remove the selected items")
                counter: showManager.selectedItemsCount
                onClicked:
                {
                    var selNames = showManager.selectedItemNames()
                    //console.log(selNames)
                    deleteItemsPopup.message = qsTr("Are you sure you want to remove the following items?\n" +
                                                    "(Note that the original functions will not be deleted)") + "\n" + selNames
                    deleteItemsPopup.open()
                }

                CustomPopupDialog
                {
                    id: deleteItemsPopup
                    title: qsTr("Delete show items")
                    onAccepted: showManager.deleteShowItems(showManager.selectedItemRefs())
                }
            }

            IconButton
            {
                id: copyBtn
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_copy
                faColor: UISettings.fgMain
                tooltip: qsTr("Copy the selected items in the clipboard")
                counter: showManager.selectedItemsCount
                onClicked: showManager.copyToClipboard()
            }

            IconButton
            {
                id: pasteBtn
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_paste
                faColor: UISettings.fgMain
                tooltip: qsTr("Paste items in the clipboard at cursor position")
                counter: showManager.clipboardItemsCount
                onClicked:
                {
                    if (showManager.pasteFromClipboard() === false)
                        pasteErrorPopup.open()
                }

                CustomPopupDialog
                {
                    id: pasteErrorPopup
                    title: qsTr("Paste error")
                    standardButtons: Dialog.Ok
                    message: qsTr("It is not possible to paste the items on the selected track at the current cursor position")
                }
            }

            // filler
            Rectangle
            {
                Layout.fillWidth: true
            }

            RobotoText
            {
                id: timeBox
                radius: height / 5
                border.color: UISettings.fgMedium
                border.width: 1
                leftMargin: UISettings.textSizeDefault
                rightMargin: UISettings.textSizeDefault
                property int currentTime: showManager.currentTime

                label: "00:00:00.00"

                onCurrentTimeChanged:
                {
                    label = TimeUtils.msToStringWithPrecision(currentTime, showManager.isPlaying ? 1 : 2)
                }
            }

            IconButton
            {
                id: playbackBtn
                width: parent.height - 6
                height: width
                faSource: (showManager.isPlaying && !showManager.isPaused) ? FontAwesome.fa_pause : FontAwesome.fa_play
                faColor: UISettings.fgMain
                bgColor: showManager.isPaused ? "green" :
                         (showManager.isPlaying ? "darkorange" : UISettings.bgLight)
                tooltip: (showManager.isPlaying && !showManager.isPaused) ? qsTr("Pause") : qsTr("Play or resume")
                checkable: false
                enabled: showManager.isEditing
                onClicked: showManager.playShow()
            }
            IconButton
            {
                id: stopBtn
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_stop
                faColor: UISettings.fgMain
                bgColor: showManager.isPlaying ? "red" : UISettings.bgLight
                tooltip: qsTr("Stop or rewind")
                checkable: false
                enabled: showManager.isEditing
                onClicked: showManager.stopShow()
            }
            IconButton
            {
                id: recBtn
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_circle
                faColor: showManager.recording ? "#ff3030" : "#c04040"
                checkable: true
                checked: showManager.recording
                tooltip: "Gravar ao vivo: toca nos pads (ou teclas 1-0) enquanto a música toca"
                enabled: showManager.isEditing
                onToggled: showManager.recording = checked
            }
            IconButton
            {
                id: loopBtn
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_repeat
                faColor: UISettings.fgMain
                checkable: true
                checked: showManager.loopEnabled
                tooltip: "Repetir a parte onde está o cursor, entre dois marcadores (L)"
                enabled: showManager.isEditing
                onToggled: showManager.loopEnabled = checked
            }

            // filler
            Rectangle
            {
                Layout.fillWidth: true
            }

            // QLC+ Ultimate: the beat grid of the music
            GenericButton
            {
                id: rhythmBtn
                width: UISettings.bigItemHeight * 1.5
                height: parent.height - 6
                label: showManager.analysing ? "A ouvir…" :
                       (showManager.hasBeatGrid ? showManager.gridBpm.toFixed(2) + " BPM" : "♪ Ritmo")
                enabled: showManager.isEditing && !showManager.analysing
                onClicked:
                {
                    if (showManager.hasBeatGrid)
                        gridPopup.open()
                    else
                        showManager.analyzeMusic()
                }
            }
            IconButton
            {
                width: parent.height - 6
                height: width
                visible: showManager.hasBeatGrid
                faSource: FontAwesome.fa_magnet
                faColor: UISettings.fgMain
                checkable: true
                checked: showManager.beatSnap
                tooltip: "Encaixar nas batidas da música"
                onToggled: showManager.beatSnap = checked
            }
            IconButton
            {
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_wand_magic_sparkles
                faColor: "#c0a0ff"
                tooltip: "Luzes a partir da música"
                enabled: showManager.isEditing && !showManager.analysing
                onClicked: lightsPopup.open()
            }
            IconButton
            {
                width: parent.height - 6
                height: width
                faSource: FontAwesome.fa_flag
                faColor: "#ffcc33"
                tooltip: "Novo marcador no cursor (M)"
                enabled: showManager.isEditing
                onClicked: showManager.addMarker(showManager.currentTime, "")
            }

            RobotoText
            {
                label: qsTr("Markers")
            }

            CustomComboBox
            {
                id: timeDivisionCombo
                model: [
                    { mLabel: qsTr("Time"), mValue: Show.Time },
                    { mLabel: qsTr("BPM 4/4"), mValue: Show.BPM_4_4 },
                    { mLabel: qsTr("BPM 3/4"), mValue: Show.BPM_3_4 },
                    { mLabel: qsTr("BPM 2/4"), mValue: Show.BPM_2_4 }
                ]
                enabled: showManager.isEditing
                currValue: showManager.timeDivision
                onValueChanged:
                {
                    if (currValue !== Show.Time &&
                            showManager.timeDivision === Show.Time &&
                            showManager.hasBeatBasedItems())
                    {
                        beatAlignWarningPopup.pendingDivision = currValue
                        beatAlignWarningPopup.open()
                    }
                    else
                    {
                        showManager.timeDivision = currValue
                    }
                }

                CustomPopupDialog
                {
                    id: beatAlignWarningPopup
                    title: qsTr("Switch to BPM markers")
                    message: qsTr("Warning: all beat-based functions will be aligned to the nearest beat")
                    standardButtons: Dialog.Ok | Dialog.Cancel

                    property var pendingDivision: Show.Time

                    // the OK/Cancel buttons only emit clicked(role) (see
                    // CustomPopupDialog's footer), while accepted()/rejected()
                    // only fire when confirming with the Enter key, so both
                    // paths must be handled to cover mouse and keyboard
                    onClicked: (role) =>
                    {
                        if (role === Dialog.Ok)
                            showManager.timeDivision = pendingDivision
                        else
                            timeDivisionCombo.currValue = showManager.timeDivision
                        close()
                    }
                    onAccepted: showManager.timeDivision = pendingDivision
                    onRejected: timeDivisionCombo.currValue = showManager.timeDivision
                }
            }

            ZoomItem
            {
                id: zoomItem
                implicitWidth: UISettings.mediumItemHeight * 1.3
                implicitHeight: parent.height - 2
                fontColor: "#222"

                onZoomOutClicked:
                {
                    if (showManager.timeScale >= 1.0)
                        showManager.timeScale += 1.0
                    else
                        showManager.timeScale += 0.1
                    centerView()
                }

                onZoomInClicked:
                {
                    if (showManager.timeScale > 1.0)
                        showManager.timeScale -= 1.0
                    else
                        showManager.timeScale -= 0.1
                    centerView()
                }
            }
        }
    } // top bar

    /* ---------------- QLC+ Ultimate: rhythm, markers, shortcuts ---------------- */

    // bar numbers of the beat grid visible in the header
    property var headerGrid: (showManager.hasBeatGrid && showManager.timeDivision === Show.Time && timelineHeader.width > 0 &&
                              showManager.tickSize > 0 && showManager.timeScale > 0 && showManager.gridBpm > 0 && showManager.gridOffset >= 0)
                             ? showManager.gridLines(Math.max(0, xViewOffset - 40), xViewOffset + timelineHeader.width + 40) : []

    function timeX(ms) { return TimeUtils.timeToSize(ms, showManager.timeScale, showManager.tickSize) }
    function editingText()
    {
        var f = showMgrContainer.Window.activeFocusItem
        return f && (f.hasOwnProperty("cursorPosition") || f.hasOwnProperty("selectByMouse"))
    }

    CustomPopupDialog
    {
        id: gridPopup
        title: "Ritmo da música"
        standardButtons: Dialog.Close

        contentItem:
            ColumnLayout
            {
                spacing: 8
                RobotoText
                {
                    Layout.fillWidth: true
                    wrapText: true
                    Layout.preferredHeight: UISettings.iconSizeDefault * 1.6
                    label: (showManager.analysisStatus !== "" ? showManager.analysisStatus + "\n" : "") +
                           "As linhas laranja são os compassos. Se a grelha estiver um pouco ao lado das batidas, empurra-a."
                }
                RowLayout
                {
                    RobotoText { label: "Empurrar" }
                    GenericButton { width: UISettings.bigItemHeight; height: UISettings.listItemHeight; label: "◀ 10 ms"; onClicked: showManager.nudgeBeatGrid(-10) }
                    GenericButton { width: UISettings.bigItemHeight; height: UISettings.listItemHeight; label: "10 ms ▶"; onClicked: showManager.nudgeBeatGrid(10) }
                    GenericButton { width: UISettings.bigItemHeight; height: UISettings.listItemHeight; label: "◀ batida"; onClicked: showManager.nudgeBeatGrid(-Math.round(60000 / showManager.gridBpm)) }
                    GenericButton { width: UISettings.bigItemHeight; height: UISettings.listItemHeight; label: "batida ▶"; onClicked: showManager.nudgeBeatGrid(Math.round(60000 / showManager.gridBpm)) }
                }
                RowLayout
                {
                    RobotoText { label: "Tempo" }
                    GenericButton { width: UISettings.bigItemHeight; height: UISettings.listItemHeight; label: "÷ 2"; onClicked: showManager.scaleBeatGrid(0.5) }
                    GenericButton { width: UISettings.bigItemHeight; height: UISettings.listItemHeight; label: "× 2"; onClicked: showManager.scaleBeatGrid(2) }
                }
                RowLayout
                {
                    GenericButton
                    {
                        width: UISettings.bigItemHeight * 2
                        height: UISettings.listItemHeight
                        label: "Analisar outra vez"
                        onClicked: { gridPopup.close(); showManager.analyzeMusic() }
                    }
                    GenericButton
                    {
                        width: UISettings.bigItemHeight * 2
                        height: UISettings.listItemHeight
                        label: "Tirar a grelha"
                        onClicked: { showManager.clearBeatGrid(); gridPopup.close() }
                    }
                }
            }
    }

    // the analysis could not run: say why (no music in the Show, unknown file...)
    CustomPopupDialog
    {
        id: rhythmInfoPopup
        title: "Ritmo da música"
        standardButtons: Dialog.Ok
        message: showManager.analysisStatus
    }
    CustomPopupDialog
    {
        id: lightsPopup
        title: "Luzes a partir da música"
        standardButtons: Dialog.Close
        property int style: 0

        contentItem:
            ColumnLayout
            {
                spacing: 8
                RobotoText
                {
                    Layout.fillWidth: true
                    Layout.preferredHeight: UISettings.iconSizeDefault * 2.6
                    wrapText: true
                    label: "Ouve a música, encontra as partes (intro, verso, subida, refrão, drop, pausa, final) e cria uma faixa " +
                           "\"💡 Luzes da música\" com um look para cada parte, sempre no ritmo. As funções ficam na pasta Música/<show>: " +
                           "podes mexer em tudo depois. Se já a criaste antes, é substituída."
                }
                RowLayout
                {
                    RobotoText { label: "Estilo" }
                    CustomComboBox
                    {
                        Layout.preferredWidth: UISettings.bigItemHeight * 3
                        height: UISettings.listItemHeight
                        model: [ { mLabel: "Festa: cores fortes, efeitos na batida", mValue: 0 },
                                 { mLabel: "Suave: fades lentos, mais calmo", mValue: 1 } ]
                        currValue: lightsPopup.style
                        onValueChanged: (value) => lightsPopup.style = value
                    }
                }
                RobotoText
                {
                    Layout.fillWidth: true
                    Layout.preferredHeight: UISettings.iconSizeDefault * 1.2
                    wrapText: true
                    labelColor: UISettings.fgMedium
                    label: showManager.analysing ? "A ouvir a música…" : showManager.analysisStatus
                }
                GenericButton
                {
                    Layout.alignment: Qt.AlignRight
                    width: UISettings.bigItemHeight * 2.4
                    height: UISettings.listItemHeight
                    label: "💡 Criar as luzes"
                    enabled: showManager.canGenerateLights
                    onClicked: showManager.generateLights(lightsPopup.style)
                }
            }
    }

    Connections
    {
        target: showManager
        function onLightsGenerated() { renderAndCenter() }
        function onAnalysisChanged()
        {
            if (!showManager.analysing && !showManager.hasBeatGrid && showManager.analysisStatus !== "" && !lightsPopup.opened)
                rhythmInfoPopup.open()
        }
    }

    CustomPopupDialog
    {
        id: markerPopup
        title: "Marcador"
        standardButtons: Dialog.Ok | Dialog.Cancel
        property int markerIndex: -1

        function openFor(index, name)
        {
            markerIndex = index
            markerName.text = name
            open()
            markerName.forceActiveFocus()
        }

        contentItem:
            ColumnLayout
            {
                CustomTextEdit
                {
                    id: markerName
                    Layout.fillWidth: true
                    onAccepted: markerPopup.accept()
                }
                RowLayout
                {
                    GenericButton
                    {
                        width: UISettings.bigItemHeight * 2
                        height: UISettings.listItemHeight
                        label: "Mover para o cursor"
                        onClicked: { showManager.moveMarker(markerPopup.markerIndex, showManager.currentTime); markerPopup.close() }
                    }
                    GenericButton
                    {
                        width: UISettings.bigItemHeight * 1.5
                        height: UISettings.listItemHeight
                        label: "Apagar"
                        onClicked: { showManager.removeMarker(markerPopup.markerIndex); markerPopup.close() }
                    }
                }
            }

        onClicked: (role) => { if (role === Dialog.Ok) showManager.renameMarker(markerIndex, markerName.text); close() }
        onAccepted: showManager.renameMarker(markerIndex, markerName.text)
    }

    // keyboard: the usual DAW keys while the Show Manager is on screen
    // live recording pads, above the bottom of the timeline
    Rectangle
    {
        id: recPanel
        visible: showManager.recording
        z: 7
        x: trackWidth + verticalDivider.width
        width: showMgrContainer.width - x - rightPanel.width - vScrollBarWidth
        height: UISettings.bigItemHeight * 1.25
        y: showMgrContainer.height - height - (bottomPanel.visible ? bottomPanel.height : 0) - UISettings.scrollBarWidth - 4
        color: "#e01a1d24"
        border.color: "#ff3030"
        radius: 6

        RowLayout
        {
            anchors.fill: parent
            anchors.margins: 6
            spacing: 6

            ColumnLayout
            {
                Layout.preferredWidth: UISettings.bigItemHeight * 1.3
                Layout.maximumWidth: UISettings.bigItemHeight * 1.3
                Text
                {
                    text: "⏺ GRAVAR"
                    color: "#ff5050"
                    font.bold: true
                    font.family: UISettings.robotoFontName
                    font.pixelSize: UISettings.textSizeDefault
                }
                Text
                {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Teclas 1-0 · Esc para a luz · carrega outra vez no mesmo pad para o acabar"
                    color: UISettings.fgMedium
                    font.family: UISettings.robotoFontName
                    font.pixelSize: UISettings.textSizeDefault * 0.75
                }
                RowLayout
                {
                    visible: showManager.recordPages > 1
                    GenericButton { width: UISettings.iconSizeMedium; height: UISettings.iconSizeMedium * 0.8; label: "◀"; onClicked: showManager.setRecordPage(showManager.recordPage - 1) }
                    Text { text: (showManager.recordPage + 1) + "/" + showManager.recordPages; color: UISettings.fgMain; font.pixelSize: UISettings.textSizeDefault * 0.8 }
                    GenericButton { width: UISettings.iconSizeMedium; height: UISettings.iconSizeMedium * 0.8; label: "▶"; onClicked: showManager.setRecordPage(showManager.recordPage + 1) }
                }
            }

            Repeater
            {
                model: showManager.recordPads
                delegate:
                    Rectangle
                    {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredWidth: UISettings.bigItemHeight
                        Layout.maximumWidth: UISettings.bigItemHeight * 1.6
                        radius: 6
                        color: modelData.color
                        border.width: modelData.active ? 4 : 1
                        border.color: modelData.active ? "#ffffff" : "#000000"

                        Text
                        {
                            x: 5
                            y: 3
                            text: modelData.key
                            color: (modelData.color.r * 0.299 + modelData.color.g * 0.587 + modelData.color.b * 0.114) < 0.55 ? "#fff" : "#000"
                            opacity: 0.7
                            font.bold: true
                            font.pixelSize: UISettings.textSizeDefault * 0.8
                        }
                        Text
                        {
                            anchors.fill: parent
                            anchors.margins: 4
                            anchors.topMargin: UISettings.textSizeDefault
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: Text.WordWrap
                            elide: Text.ElideRight
                            text: modelData.name
                            // dark pads get white text
                            color: (modelData.color.r * 0.299 + modelData.color.g * 0.587 + modelData.color.b * 0.114) < 0.55 ? "#fff" : "#111"
                            font.bold: true
                            font.family: UISettings.robotoFontName
                            font.pixelSize: UISettings.textSizeDefault * 0.85
                        }
                        MouseArea
                        {
                            anchors.fill: parent
                            onPressed: showManager.recordPad(modelData.index)
                        }
                    }
            }

            Item { Layout.fillWidth: true }

            Rectangle
            {
                Layout.preferredWidth: UISettings.bigItemHeight * 0.9
                Layout.fillHeight: true
                radius: 6
                color: "#2a2a2a"
                border.color: "#888"
                Text
                {
                    anchors.centerIn: parent
                    text: "■\nParar luz"
                    horizontalAlignment: Text.AlignHCenter
                    color: "#fff"
                    font.family: UISettings.robotoFontName
                    font.pixelSize: UISettings.textSizeDefault * 0.85
                }
                MouseArea { anchors.fill: parent; onPressed: showManager.recordStop() }
            }
        }
    }

    // pads on the number keys while recording
    Repeater
    {
        model: 10
        delegate: Item
        {
            Shortcut
            {
                sequence: String(index === 9 ? 0 : index + 1)
                enabled: showMgrContainer.visible && showManager.recording && !editingText()
                onActivated: showManager.recordPad(index)
            }
        }
    }
    Shortcut
    {
        sequence: "Escape"
        enabled: showMgrContainer.visible && showManager.recording
        onActivated: showManager.recordStop()
    }

    Shortcut
    {
        sequence: "Space"
        enabled: showMgrContainer.visible && showManager.isEditing && !editingText()
        onActivated: showManager.playShow()
    }
    Shortcut
    {
        sequences: [ "Home", "Return" ]
        enabled: showMgrContainer.visible && showManager.isEditing && !editingText()
        onActivated: showManager.stopShow()
    }
    Shortcut
    {
        sequence: "M"
        enabled: showMgrContainer.visible && showManager.isEditing && !editingText()
        onActivated: showManager.addMarker(showManager.currentTime, "")
    }
    Shortcut
    {
        sequence: "L"
        enabled: showMgrContainer.visible && showManager.isEditing && !editingText()
        onActivated: showManager.loopEnabled = !showManager.loopEnabled
    }
    Shortcut
    {
        sequence: "Left"
        enabled: showMgrContainer.visible && showManager.isEditing && !editingText()
        onActivated: { showManager.jumpToMarker(-1); followCursor() }
    }
    Shortcut
    {
        sequence: "Right"
        enabled: showMgrContainer.visible && showManager.isEditing && !editingText()
        onActivated: { showManager.jumpToMarker(1); followCursor() }
    }
    Shortcut
    {
        sequences: [ "+", "=" ]
        enabled: showMgrContainer.visible && !editingText()
        onActivated: zoomItem.zoomInClicked()
    }
    Shortcut
    {
        sequence: "-"
        enabled: showMgrContainer.visible && !editingText()
        onActivated: zoomItem.zoomOutClicked()
    }
    Shortcut
    {
        sequences: [ StandardKey.Copy ]
        enabled: showMgrContainer.visible && !editingText() && showManager.selectedItemsCount > 0
        onActivated: showManager.copyToClipboard()
    }

    RightPanel
    {
        id: rightPanel
        x: parent.width - width
        z: 5
        height: parent.height - (bottomPanel.visible ? bottomPanel.height : 0)
        inShowManager: true
    }

    BottomPanel
    {
        id: bottomPanel
        objectName: "bottomPanelItem"
        y: parent.height - height
        z: 8
        visible: false
    }

    // top left area to perform time scaling
    Rectangle
    {
        y: topBar.height
        z: 5
        width: trackWidth + verticalDivider.width
        height: showMgrContainer.headerHeight
        color: UISettings.bgStrong

        RowLayout
        {
            anchors.fill: parent

            IconButton
            {
                visible: selectedTrackIndex > 0 ? true : false
                height: parent.height - 2
                width: height
                faSource: FontAwesome.fa_angle_up
                faColor: UISettings.fgMain
                tooltip: qsTr("Move the selected track up")
                onClicked:
                {
                    showManager.moveTrack(selectedTrackIndex, -1)
                    selectedTrackIndex--
                    renderAndCenter()
                }
            }

            IconButton
            {
                visible: selectedTrackIndex < tracksBox.count - 1 ? true : false
                height: parent.height - 2
                width: height
                faSource: FontAwesome.fa_angle_down
                faColor: UISettings.fgMain
                tooltip: qsTr("Move the selected track down")
                onClicked:
                {
                    showManager.moveTrack(selectedTrackIndex, 1)
                    selectedTrackIndex++
                    renderAndCenter()
                }
            }

            // layout filler
            Rectangle
            {
                Layout.fillWidth: true
                color: "transparent"
            }

            Rectangle
            {
                width: verticalDivider.width
                height: parent.height
                color: UISettings.bgLight
            }
        }
    }

    // the timeline header can be flicked horizontally but not vertically
    // so this is kept outside the main vertical flickable
    Flickable
    {
        id: timelineHeader
        x: trackWidth + verticalDivider.width
        y: topBar.height
        z: 4
        height: showMgrContainer.headerHeight
        // the right panel and the tracks column can together be wider than the
        // Show Manager itself (a narrow window, a different screen density or a
        // smaller UI scaling factor), which would make this width negative and
        // hand HeaderAndCursor a zero or negative visibleWidth to divide by
        // The vertical scrollbar of showContents, when displayed, covers the
        // right edge of the timeline, so it must not count as visible area
        width: Math.max(0, showMgrContainer.width - trackWidth - verticalDivider.width - rightPanel.width - vScrollBarWidth)

        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick

        contentWidth: hdrItem.width //> width ? hdrItem.width : width
        contentX: xViewOffset

        onContentXChanged: xViewOffset = contentX

        HeaderAndCursor
        {
            id: hdrItem
            z: 2
            height: parent.height
            visibleWidth: timelineHeader.width
            visibleX: xViewOffset
            headerHeight: showMgrContainer.headerHeight
            cursorHeight: showMgrContainer.height - topBar.height - (bottomPanel.visible ? bottomPanel.height : 0)
            duration: showManager.showDuration

            onClicked: (mouseX, mouseY) =>
            {
                if (timeDivision === Show.Time)
                    showManager.currentTime = TimeUtils.posToMs(mouseX, timeScale, tickSize)
                else
                    showManager.currentTime = TimeUtils.posToBeatMs(mouseX, tickSize, ioManager.bpmNumber, showManager.beatsDivision)
                showManager.resetItemsSelection()
            }
        }

        // bar numbers of the music
        Repeater
        {
            model: showMgrContainer.headerGrid
            delegate:
                Item
                {
                    x: modelData.x
                    z: 3
                    width: 1
                    height: showMgrContainer.headerHeight
                    visible: modelData.beat === 0
                    Rectangle { width: 1; height: parent.height * 0.4; y: parent.height - height; color: "#ffb020" }
                    Text
                    {
                        x: 3
                        y: parent.height * 0.6
                        text: modelData.bar
                        color: "#ffb020"
                        font.family: UISettings.robotoFontName
                        font.pixelSize: parent.height * 0.32
                    }
                }
        }

        // the loop
        Rectangle
        {
            z: 3
            visible: showManager.loopEnabled
            x: timeX(showManager.loopStart)
            width: Math.max(2, timeX(showManager.loopEnd) - x)
            height: showMgrContainer.headerHeight * 0.18
            color: "#2fbf5a"
        }

        // markers: click = go there, double click = rename / move / delete
        Repeater
        {
            model: showManager.markers
            delegate:
                Item
                {
                    x: timeX(modelData.time)
                    z: 4
                    width: flag.width + 2
                    height: showMgrContainer.headerHeight
                    Rectangle { width: 2; height: parent.height; color: modelData.color }
                    Rectangle
                    {
                        id: flag
                        x: 2
                        y: 1
                        height: parent.height * 0.48
                        width: flagText.implicitWidth + 8
                        radius: 2
                        color: modelData.color
                        Text
                        {
                            id: flagText
                            anchors.centerIn: parent
                            text: modelData.name
                            color: "#111"
                            font.family: UISettings.robotoFontName
                            font.bold: true
                            font.pixelSize: parent.height * 0.62
                        }
                        MouseArea
                        {
                            anchors.fill: parent
                            onClicked: showManager.currentTime = modelData.time
                            onDoubleClicked: markerPopup.openFor(modelData.index, modelData.name)
                        }
                    }
                }
        }
    }

    // the main flickable area containing the tracks list and the Show items
    // this can be flicked only vertically
    Flickable
    {
        id: showContents
        y: topBar.height + headerHeight
        z: 3 // below timelineHeader
        width: parent.width - rightPanel.width
        height: showMgrContainer.height - topBar.height - headerHeight - (bottomPanel.visible ? bottomPanel.height : 0)
        clip: true

        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        ScrollBar.vertical: CustomScrollBar { }

        contentHeight: totalTracksHeight > height ? totalTracksHeight : height
        //contentWidth: timelineHeader.contentWidth

        property real totalTracksHeight: (tracksBox.count + 2) * trackHeight

        Rectangle
        {
            width: trackWidth
            height: parent.height
            color: UISettings.bgMedium
            z: 2

            Column
            {
                width: trackWidth

                Repeater
                {
                    id: tracksBox
                    width: parent.width
                    model: showManager.tracks

                    delegate:
                        TrackDelegate
                        {
                            width: tracksBox.width
                            height: trackHeight
                            trackRef: modelData
                            isSelected: showMgrContainer.selectedTrackIndex === index ? true : false

                            onTrackSelected: showMgrContainer.selectedTrackIndex = index
                        }
                }
            }
        }

        // tracks/timeline vertical divider
        Rectangle
        {
            id: verticalDivider
            x: tracksBox.width
            z: 2
            width: 3
            height: parent.height
            color: UISettings.bgLight
        }

        // the Show items area. This can be flicked horizontally,
        // together with the timelineHeader flickable
        Flickable
        {
            id: itemsArea
            objectName: "showItemsArea"
            x: verticalDivider.x + verticalDivider.width
            z: 1
            width: showMgrContainer.width - trackWidth
            height: parent.height
            clip: true

            boundsBehavior: Flickable.StopAtBounds
            contentHeight: showContents.contentHeight
            contentWidth: timelineHeader.contentWidth
            contentX: xViewOffset
            ScrollBar.horizontal: horScrollBar

            onContentXChanged: xViewOffset = contentX

            // CTRL + mouse wheel zooms the timeline in/out,
            // keeping the time under the mouse pointer in place
            WheelHandler
            {
                acceptedModifiers: Qt.ControlModifier
                target: null
                onWheel: (event) =>
                {
                    var isTime = showManager.timeDivision === Show.Time
                    var mouseX = point.position.x
                    var viewX = mouseX - xViewOffset
                    var mouseTime = isTime ? TimeUtils.posToMs(mouseX, timeScale, tickSize)
                                           : TimeUtils.posToBeatMs(mouseX, tickSize, ioManager.bpmNumber, showManager.beatsDivision)

                    if (event.angleDelta.y > 0)
                        zoomItem.zoomInClicked()
                    else if (event.angleDelta.y < 0)
                        zoomItem.zoomOutClicked()

                    var newX = isTime ? TimeUtils.timeToSize(mouseTime, timeScale, tickSize)
                                      : TimeUtils.timeToBeatPosition(mouseTime, tickSize, ioManager.bpmNumber, showManager.beatsDivision)
                    xViewOffset = Math.max(0, newX - viewX)
                }
            }

            MouseArea
            {
                anchors.fill: parent
                onClicked: (mouse) =>
                {
                    if (showManager.timeDivision === Show.Time)
                        showManager.currentTime = TimeUtils.posToMs(mouse.x, timeScale, tickSize)
                    else
                        showManager.currentTime = TimeUtils.posToBeatMs(mouse.x, tickSize, ioManager.bpmNumber, showManager.beatsDivision)
                    showManager.resetItemsSelection()
                }
            }

            // track divider horizontal lines
            Repeater
            {
                model: tracksBox.count
                delegate:
                    Rectangle
                    {
                        height: 1
                        width: timelineHeader.contentWidth
                        y: (index * trackHeight) + trackHeight - 1
                        color: UISettings.bgLight
                    }
            }

            /** Vertical grid dividers, drawn with the same chunk strategy
              * and the same marker calculations of the timeline header:
              * the Canvas is 3 times the visible area and gets shifted
              * and repainted while flicking horizontally */
            Canvas
            {
                id: gridCanvas
                visible: showManager.gridEnabled
                z: 0
                x: -itemsArea.width
                y: 0
                width: itemsArea.width * 3
                height: itemsArea.contentHeight
                antialiasing: true
                contextType: "2d"

                property real tickSize: showManager.tickSize
                property int beatsDivision: showManager.beatsDivision

                function updatePosition()
                {
                    if (itemsArea.width <= 0)
                        return

                    var chunk = parseInt(xViewOffset / itemsArea.width) * itemsArea.width
                    gridCanvas.x = chunk - itemsArea.width
                    gridCanvas.requestPaint()
                }

                onTickSizeChanged: requestPaint()
                onBeatsDivisionChanged: requestPaint()

                // the beat grid of the music replaces the time ticks
                property bool musicGrid: showManager.hasBeatGrid && showManager.timeDivision === Show.Time
                property real gridKey: showManager.gridBpm + showManager.gridOffset + showManager.timeScale
                onMusicGridChanged: requestPaint()
                onGridKeyChanged: requestPaint()
                onHeightChanged: requestPaint()
                onVisibleChanged: if (visible) updatePosition()

                Connections
                {
                    target: showMgrContainer

                    function onXViewOffsetChanged()
                    {
                        if (itemsArea.width <= 0)
                            return

                        if (xViewOffset < gridCanvas.x + itemsArea.width ||
                            xViewOffset > gridCanvas.x + (itemsArea.width * 2))
                            gridCanvas.updatePosition()
                    }
                }

                onPaint:
                {
                    var subDividers = showManager.beatsDivision
                    if (!context)
                        return

                    context.globalAlpha = 1.0
                    context.lineWidth = 1
                    context.strokeStyle = UISettings.bgLight
                    context.clearRect(0, 0, width, height)

                    if (tickSize <= 0)
                        return

                    if (musicGrid)
                    {
                        var lines = showManager.gridLines(Math.max(0, x), x + width)
                        for (var l = 0; l < lines.length; l++)
                        {
                            context.beginPath()
                            context.strokeStyle = lines[l].beat === 0 ? "#7a5a20" : "#3a3a3a"
                            context.moveTo(lines[l].x - x, 0)
                            context.lineTo(lines[l].x - x, height)
                            context.stroke()
                        }
                        return
                    }

                    var divNum = width / tickSize
                    var absPos = parseInt((x + width) / tickSize) * tickSize
                    var xPos = absPos - x

                    context.beginPath()

                    // paint dividers from the end to the beginning
                    for (var i = 0; i < divNum; i++)
                    {
                        // don't even bother to paint if we're outside the timeline
                        if (absPos >= 0)
                        {
                            if (subDividers > 1)
                            {
                                var subX = xPos - (tickSize / subDividers)
                                for (var sd = 0; sd < subDividers - 1; sd++)
                                {
                                    context.moveTo(subX, 0)
                                    context.lineTo(subX, height)
                                    subX -= (tickSize / subDividers)
                                }
                            }

                            context.moveTo(xPos, 0)
                            context.lineTo(xPos, height)
                        }
                        absPos -= tickSize
                        xPos -= tickSize
                    }
                    context.closePath()
                    context.stroke()
                }
            }

            // markers and loop across the tracks
            Repeater
            {
                model: showManager.markers
                delegate:
                    Rectangle
                    {
                        x: timeX(modelData.time)
                        z: 9
                        width: 1
                        height: itemsArea.contentHeight
                        color: modelData.color
                        opacity: 0.7
                    }
            }
            Rectangle
            {
                z: 0
                visible: showManager.loopEnabled
                x: timeX(showManager.loopStart)
                width: Math.max(2, timeX(showManager.loopEnd) - x)
                height: itemsArea.contentHeight
                color: "#2fbf5a"
                opacity: 0.08
            }

            /* Snap-to-item guide line */
            Rectangle
            {
                id: snapGuide
                x: showManager.snapGuideX
                y: 0
                z: 10
                width: 1
                height: parent.height
                color: "#00FF00"
                visible: showManager.snapGuideX >= 0
            }

            DropArea
            {
                id: newFuncDrop
                x: xViewOffset
                width: showMgrContainer.width - trackWidth
                height: tracksBox.count * trackHeight
                z: 2

                keys: [ "function" ]
                onDropped:
                {
                    console.log("Function items dropped here. x: " + drag.x + " y: " + drag.y)

                    /* Check if the dragging was started from a Function Manager */
                    if (drag.source.hasOwnProperty("fromFunctionManager"))
                    {
                        var trackIdx = (itemsArea.contentY + drag.y) / trackHeight
                        var fTime
                        if (showManager.timeDivision === Show.Time)
                            fTime = showManager.snapToBeat(TimeUtils.posToMs(itemsArea.contentX + drag.x, timeScale, tickSize))
                        else
                            fTime = TimeUtils.posToBeat(itemsArea.contentX + drag.x, tickSize, showManager.beatsDivision)
                        console.log("Drop on time1: " + fTime)
                        showManager.addItems(itemsArea.contentItem, trackIdx, fTime, drag.source.itemsList)
                    }
/*
                    if (drag.source.funcID !== showID)
                    {
                        showManager.addItem(itemsArea.contentItem, trackIdx, fTime, drag.source.funcID)
                    }
                    else
                    {
                        var args = []
                        actionManager.requestActionPopup(ActionManager.None,
                                                         qsTr("Cannot drag a Show into itself!"),
                                                         ActionManager.OK, args)
                    }
*/
                }
            }

            Rectangle
            {
                id: newTrackBox
                x: xViewOffset
                y: tracksBox.count * trackHeight
                height: trackHeight
                width: itemsArea.width
                color: "transparent"
                radius: 10

                RobotoText
                {
                    id: ntText
                    visible: false
                    anchors.centerIn: parent
                    label: qsTr("Create a new track")
                }

                DropArea
                {
                    id: funcNewTrackDrop
                    anchors.fill: parent

                    keys: [ "function" ]

                    states: [
                        State
                        {
                            when: funcNewTrackDrop.containsDrag
                            PropertyChanges
                            {
                                target: newTrackBox
                                color: "#3F00FF00"
                            }
                            PropertyChanges
                            {
                                target: ntText
                                visible: true
                            }
                        }
                    ]

                    onDropped:
                    {
                        console.log("Function item dropped here. x: " + drag.x + " y: " + drag.y)

                        /* Check if the dragging was started from a Function Manager */
                        if (drag.source.hasOwnProperty("fromFunctionManager"))
                        {
                            var fTime

                            if (showManager.timeDivision === Show.Time)
                                fTime = showManager.snapToBeat(TimeUtils.posToMs(xViewOffset + drag.x, timeScale, tickSize))
                            else
                                fTime = TimeUtils.posToBeat(xViewOffset + drag.x, tickSize, showManager.beatsDivision)

                            console.log("Drop on time2: " + fTime)
                            showManager.addItems(itemsArea.contentItem, -1, fTime, drag.source.itemsList)
                        }
                    }
                }
            }
        } // Flickable (horizontal)
    } // Flickable (vertical)

    Rectangle
    {
        anchors.centerIn: parent
        width: parent.width / 3
        height: UISettings.bigItemHeight
        visible: !showManager.isEditing
        radius: height / 4
        color: UISettings.bgLight

        RobotoText
        {
            anchors.centerIn: parent
            label: qsTr("Create/Edit a Show function or\ndrag a function on the timeline")
        }
    }

    CustomScrollBar
    {
        id: horScrollBar
        x: timelineHeader.x
        y: showMgrContainer.height - height - (bottomPanel.visible ? bottomPanel.height : 0)
        z: 5
        width: timelineHeader.width
        orientation: Qt.Horizontal
    }
}
