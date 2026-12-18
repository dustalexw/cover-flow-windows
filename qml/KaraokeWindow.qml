import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

// KaraokeView.swift + StemMixView.swift: prepare a track once with a UVR MDX model,
// then switch between the original, its instrumental and its vocals (or mix the two)
// while the lyrics follow along.
ApplicationWindow {
    id: root
    title: "Karaoke"
    width: 600; height: 760
    minimumWidth: 480; minimumHeight: 520
    color: Theme.panel
    palette.window: Theme.base
    palette.windowText: Theme.text
    palette.base: Theme.panel
    palette.text: Theme.text
    palette.button: Theme.fieldBg
    palette.buttonText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.base
    palette.placeholderText: Theme.secondary
    palette.toolTipBase: Theme.panel
    palette.toolTipText: Theme.text
    palette.mid: Theme.hairline
    palette.light: Theme.panel
    palette.dark: Theme.secondary

    readonly property int active: app.lyricsSynced ? app.lyricsActiveIndex(player.position) : -1
    readonly property var modes: [["original", "Original"], ["instrumental", "Karaoke"], ["vocals", "Vocals"]]
    property url pendingModel

    function showKaraoke() { show(); raise(); requestActivate() }
    function choose(mode) { if (player.hasTrack && (mode === "original" || karaoke.ready)) karaoke.mode = mode }

    Component.onCompleted: {
        const g = app.setting("karaokeWindow/geometry")
        if (g && g.width > 0) { x = g.x; y = g.y; width = g.width; height = g.height }
    }
    onClosing: app.setSetting("karaokeWindow/geometry", Qt.rect(x, y, width, height))
    Shortcut { sequence: "Space"; onActivated: player.togglePlayPause() }
    Shortcut { sequence: "Ctrl+W"; onActivated: root.close() }
    Shortcut { sequence: "1"; onActivated: root.choose("original") }
    Shortcut { sequence: "2"; onActivated: root.choose("instrumental") }
    Shortcut { sequence: "3"; onActivated: root.choose("vocals") }
    Shortcut { sequence: "P"; enabled: player.hasTrack && karaoke.modelId !== "" && !karaoke.busy && !karaoke.ready; onActivated: karaoke.prepare() }

    header: Rectangle {
        color: Theme.bar
        implicitHeight: top.implicitHeight + 24
        ColumnLayout {
            id: top
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10
            RowLayout {
                spacing: 12
                Image { Layout.preferredWidth: 54; Layout.preferredHeight: 54; source: app.currentArtwork; sourceSize: Qt.size(160, 160); fillMode: Image.PreserveAspectFit; asynchronous: true }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    MarqueeText { Layout.fillWidth: true; text: player.hasTrack ? player.title : "Nothing playing"; font.pixelSize: 18; font.weight: Font.DemiBold; color: Theme.text }
                    Label { text: player.artist; color: Theme.secondary; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                }
                Button {
                    text: "Add Model…"
                    enabled: !karaoke.busy && karaoke.available
                    onClicked: modelDialog.open()
                }
            }
            RowLayout {
                visible: karaoke.models.length > 0
                spacing: 8
                Label { text: "Model"; color: Theme.secondary }
                ComboBox {
                    id: modelPicker
                    Layout.fillWidth: true
                    enabled: !karaoke.busy
                    model: karaoke.models
                    textRole: "name"
                    valueRole: "id"
                    currentIndex: karaoke.models.findIndex(m => m.id === karaoke.modelId)
                    onActivated: karaoke.modelId = currentValue
                    ToolTip.visible: hovered && currentIndex >= 0
                    ToolTip.text: currentIndex >= 0 ? karaoke.models[currentIndex].detail : ""
                }
                ToolButton {
                    text: Glyphs.more; font.family: Glyphs.family
                    onClicked: modelMenu.popup()
                    Menu {
                        id: modelMenu
                        MenuItem { text: "Remove “" + karaoke.modelName + "”"; enabled: !karaoke.busy && karaoke.modelId !== ""; onTriggered: karaoke.removeModel(karaoke.modelId) }
                        MenuItem { text: "Show Models Folder"; onTriggered: karaoke.showModelsFolder() }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondary
                font.pixelSize: 12
                text: !karaoke.available ? "This build of Cover Flow can’t run karaoke models."
                    : karaoke.models.length === 0 ? "Add a UVR MDX-Net vocal model (.onnx) to prepare karaoke. Cover Flow knows the settings of the common UVR models; for others, add the model’s UVR JSON settings too."
                    : karaoke.busy ? "Finish or cancel preparation to switch models." : ""
                visible: text !== ""
            }
            // Status: preparing, ready, or a prompt.
            RowLayout {
                visible: karaoke.busy
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label { Layout.fillWidth: true; text: "Preparing " + karaoke.processingTitle; color: Theme.text; font.weight: Font.Medium; elide: Text.ElideRight }
                    Label { text: karaoke.stage; color: Theme.secondary; font.pixelSize: 12 }
                    ProgressBar { Layout.fillWidth: true; value: karaoke.progress }
                }
                Button { text: "Cancel"; onClicked: karaoke.cancel() }
            }
            RowLayout {
                visible: !karaoke.busy && player.hasTrack && karaoke.modelId !== ""
                Label {
                    Layout.fillWidth: true
                    text: karaoke.ready ? "✓ Karaoke audio ready" : "Prepare this track once, then switch to its instrumental."
                    color: karaoke.ready ? Theme.accent : Theme.secondary
                    font.pixelSize: karaoke.ready ? 13 : 12
                    wrapMode: Text.Wrap
                }
                Button { visible: karaoke.ready; text: "Export…"; onClicked: exportMenu.popup() }
                Menu {
                    id: exportMenu
                    MenuItem { text: "Instrumental…"; onTriggered: { exportDialog.stem = "instrumental"; exportDialog.open() } }
                    MenuItem { text: "Vocals…"; onTriggered: { exportDialog.stem = "vocals"; exportDialog.open() } }
                }
            }
            Label {
                visible: !player.hasTrack && karaoke.modelId !== ""
                text: "Play or select a track in Cover Flow to prepare karaoke."
                color: Theme.secondary
            }
            Label {
                Layout.fillWidth: true
                visible: karaoke.error !== ""
                text: karaoke.error
                color: "#e5534b"
                wrapMode: Text.Wrap
                font.pixelSize: 12
            }
            // Playback choice + Prepare, with their keyboard shortcuts.
            RowLayout {
                spacing: 6
                Repeater {
                    model: root.modes
                    Button {
                        required property var modelData
                        required property int index
                        text: modelData[1] + "  " + (index + 1)
                        checkable: true
                        checked: karaoke.mode === modelData[0]
                        highlighted: checked
                        enabled: player.hasTrack && (modelData[0] === "original" || karaoke.ready)
                        onClicked: root.choose(modelData[0])
                        ToolTip.visible: hovered; ToolTip.delay: 600
                        ToolTip.text: modelData[1] + " (" + (index + 1) + ")"
                    }
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: "Prepare  P"
                    enabled: player.hasTrack && karaoke.modelId !== "" && !karaoke.busy && !karaoke.ready
                    onClicked: karaoke.prepare()
                    ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: "Prepare karaoke (P)"
                }
            }
            Label {
                visible: karaoke.ready
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: "Karaoke plays the instrumental. Vocals plays the separated voice. Switching keeps your playback position."
                color: Theme.secondary
                font.pixelSize: 11
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        // Stem mix: both stems at their own level.
        Rectangle {
            Layout.fillWidth: true
            visible: karaoke.ready
            implicitHeight: mix.implicitHeight + 20
            color: Theme.fieldBg
            ColumnLayout {
                id: mix
                anchors.fill: parent
                anchors.margins: 10
                anchors.leftMargin: 14; anchors.rightMargin: 14
                spacing: 4
                RowLayout {
                    Label { text: "Stem Mix"; color: Theme.text; font.weight: Font.DemiBold }
                    Label { text: karaoke.mode === "mix" ? "· in use" : ""; color: Theme.accent; font.pixelSize: 11 }
                    Item { Layout.fillWidth: true }
                    Button { text: "Use Stem Mix"; visible: karaoke.mode !== "mix"; enabled: player.hasTrack; onClicked: karaoke.mode = "mix"; flat: true }
                    Button { text: "Reset"; flat: true; onClicked: karaoke.resetMix() }
                }
                Repeater {
                    model: [["Instrumental", "instrumentalLevel"], ["Vocals", "vocalLevel"]]
                    RowLayout {
                        required property var modelData
                        spacing: 8
                        Label { text: modelData[0]; color: Theme.secondary; Layout.preferredWidth: 90 }
                        Slider {
                            Layout.fillWidth: true
                            from: 0; to: 1
                            value: karaoke[modelData[1]]
                            onMoved: karaoke[modelData[1]] = value
                        }
                        Label { text: Math.round(karaoke[modelData[1]] * 100) + "%"; color: Theme.secondary; font.family: "monospace"; font.pixelSize: 11; Layout.preferredWidth: 36 }
                    }
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: !player.hasTrack || !app.hasLyrics ? 0 : app.lyricsSynced ? 1 : 2
            Label {
                text: player.hasTrack ? "No lyrics for this track yet. Add them in the Lyrics window." : ""
                color: Theme.secondary; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; wrapMode: Text.Wrap
            }
            ListView {
                clip: true
                model: app.lyricLines
                spacing: 24
                topMargin: 80; bottomMargin: 80
                leftMargin: 28; rightMargin: 28
                ScrollBar.vertical: ScrollBar {}
                highlightRangeMode: ListView.ApplyRange
                preferredHighlightBegin: height / 2 - 20
                preferredHighlightEnd: height / 2 + 20
                highlightMoveDuration: Theme.reduceMotion ? 0 : 250
                currentIndex: root.active
                delegate: Label {
                    required property var modelData
                    required property int index
                    width: ListView.view.width - 56
                    text: modelData.text
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: index === root.active ? 30 : 24
                    font.weight: Font.DemiBold
                    color: index === root.active ? Theme.accent : Theme.secondary
                    Behavior on color { ColorAnimation { duration: 150 } }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: player.seek(modelData.time) }
                }
            }
            ScrollView {
                TextArea {
                    readOnly: true
                    text: app.lyricsPlain
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: 22
                    font.weight: Font.Medium
                    color: Theme.text
                    leftPadding: 28; rightPadding: 28; topPadding: 28
                    background: Item {}
                }
            }
        }
    }

    footer: Rectangle {
        color: Theme.bar
        height: 72
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 2
            RowLayout {
                Item { Layout.fillWidth: true }
                TransportControls { size: 26; showModes: false }
                Item { Layout.fillWidth: true }
            }
            SeekBar { Layout.fillWidth: true }
        }
    }

    FileDialog {
        id: modelDialog
        title: "Add a Karaoke Model"
        nameFilters: ["UVR MDX-Net model (*.onnx)"]
        onAccepted: {
            root.pendingModel = selectedFile
            karaoke.addModel(selectedFile)
            // Models Cover Flow doesn't know need their UVR settings file.
            if (karaoke.error.indexOf("UVR JSON") >= 0) settingsDialog.open()
        }
    }
    FileDialog {
        id: settingsDialog
        title: "Choose the Model’s UVR JSON Settings"
        nameFilters: ["UVR settings (*.json)"]
        onAccepted: karaoke.addModel(root.pendingModel, selectedFile)
    }
    FileDialog {
        id: exportDialog
        property string stem: "instrumental"
        title: stem === "vocals" ? "Export Vocals" : "Export Instrumental"
        fileMode: FileDialog.SaveFile
        nameFilters: ["WAV audio (*.wav)"]
        onAccepted: karaoke.exportStem(stem, selectedFile)
    }
}
