import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import CoverFlow.Native

// VisualizerController.swift: eight native styles, ← / → to change, Auto every 25 s,
// full screen, Esc leaves full screen or closes, Space plays/pauses.
ApplicationWindow {
    id: root
    title: "Visualizer"
    width: 960; height: 600
    minimumWidth: 420; minimumHeight: 280
    color: "black"
    property bool auto: app.setting("visualizer/auto", false) === true || app.setting("visualizer/auto", false) === "true"
    property bool chromeVisible: true

    component VizButton: ToolButton {
        font.family: Glyphs.family
        palette.buttonText: "white"
        background: Rectangle { color: parent.hovered ? Qt.rgba(1, 1, 1, 0.15) : "transparent"; radius: 6 }
    }

    Component.onCompleted: {
        viz.style = parseInt(app.setting("visualizer/style", 0))
        viz.response = parseFloat(app.setting("visualizer/response", 1.25))
    }
    function showVisualizer() { show(); raise(); requestActivate() }
    function step(d) { viz.style = viz.style + d; app.setSetting("visualizer/style", viz.style) }
    function styleIndex() { return viz.style }

    Visualizer {
        id: viz
        anchors.fill: parent
        running: root.visible
        tint: app.backdropTint(player.currentAlbumId, true) || "#d4a65a"
        reduceMotion: Theme.reduceMotion
    }
    Timer {
        interval: 25000; repeat: true
        running: root.auto && player.playing && root.visible && !Theme.reduceMotion
        onTriggered: root.step(1)
    }
    // Controls fade out after 2.5 s without the mouse.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onPositionChanged: { root.chromeVisible = true; hide.restart() }
        onDoubleClicked: root.visibility === Window.FullScreen ? root.showNormal() : root.showFullScreen()
        acceptedButtons: Qt.LeftButton
    }
    Timer { id: hide; interval: 2500; onTriggered: root.chromeVisible = settingsPopup.opened }

    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        height: 54
        color: Qt.rgba(0, 0, 0, 0.45)
        opacity: root.chromeVisible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 250 } }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14; anchors.rightMargin: 14
            spacing: 8
            VizButton { text: Glyphs.back; font.family: Glyphs.family; onClicked: root.step(-1); ToolTip.visible: hovered; ToolTip.text: "Previous style (←)" }
            Label { text: viz.styleNames[viz.style]; color: "white"; font.pixelSize: 15; font.weight: Font.Medium; Layout.preferredWidth: 120; horizontalAlignment: Text.AlignHCenter }
            VizButton { text: Glyphs.forward; font.family: Glyphs.family; onClicked: root.step(1); ToolTip.visible: hovered; ToolTip.text: "Next style (→)" }
            CheckBox {
                text: "Auto"; checked: root.auto
                palette.windowText: "white"
                onToggled: { root.auto = checked; app.setSetting("visualizer/auto", checked) }
                ToolTip.visible: hovered; ToolTip.text: "Change styles every 25 seconds while playing"
            }
            ToolButton {
                text: "MilkDrop"
                visible: app.milkDropAvailable()
                palette.buttonText: "white"
                background: Rectangle { color: parent.hovered ? Qt.rgba(1, 1, 1, 0.15) : Qt.rgba(1, 1, 1, 0.06); radius: 6 }
                onClicked: {
                    const problem = app.openMilkDrop()
                    if (problem.length > 0) console.warn(problem)
                }
                ToolTip.visible: hovered
                ToolTip.text: "Open the MilkDrop visualizer (projectM) with " + app.milkDropPresets().length + " presets. Right-click to add your own."
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: presetMenu.popup()
                }
                Menu {
                    id: presetMenu
                    MenuItem { text: "Add MilkDrop Presets…"; onTriggered: presetPicker.open() }
                    MenuItem { text: "Show Presets Folder"; onTriggered: app.showMilkDropPresetsFolder() }
                }
                FileDialog {
                    id: presetPicker
                    title: "Add MilkDrop Presets"
                    fileMode: FileDialog.OpenFiles
                    nameFilters: ["MilkDrop presets (*.milk)"]
                    onAccepted: app.addMilkDropPresets(selectedFiles)
                }
            }
            Item { Layout.fillWidth: true }
            Label { text: player.hasTrack ? player.title + " — " + player.artist : ""; color: Qt.rgba(1, 1, 1, 0.7); elide: Text.ElideRight; Layout.maximumWidth: 360 }
            Item { Layout.fillWidth: true }
            VizButton { text: player.playing ? Glyphs.pause : Glyphs.play; font.family: Glyphs.family; onClicked: player.togglePlayPause() }
            VizButton {
                text: Glyphs.settings; font.family: Glyphs.family; 
                onClicked: settingsPopup.open()
                Popup {
                    id: settingsPopup
                    y: -height - 8
                    width: 260
                    background: Rectangle { color: Theme.panel; radius: 8; border.color: Theme.hairline }
                    ColumnLayout {
                        anchors.fill: parent
                        Label { text: "Response"; color: Theme.text }
                        Slider {
                            Layout.fillWidth: true
                            from: 0.5; to: 2.5; value: viz.response
                            onMoved: { viz.response = value; app.setSetting("visualizer/response", value) }
                        }
                        Label { text: "Affects the picture only, never playback volume."; color: Theme.secondary; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    }
                }
            }
            VizButton {
                text: Glyphs.fullScreen; font.family: Glyphs.family; 
                onClicked: root.visibility === Window.FullScreen ? root.showNormal() : root.showFullScreen()
                ToolTip.visible: hovered; ToolTip.text: "Full screen"
            }
        }
    }
    Shortcut { sequence: "Left"; onActivated: root.step(-1) }
    Shortcut { sequence: "Right"; onActivated: root.step(1) }
    Shortcut { sequence: "Space"; onActivated: player.togglePlayPause() }
    Shortcut { sequence: "Esc"; onActivated: root.visibility === Window.FullScreen ? root.showNormal() : root.close() }
    Shortcut { sequence: "F11"; onActivated: root.visibility === Window.FullScreen ? root.showNormal() : root.showFullScreen() }
}
