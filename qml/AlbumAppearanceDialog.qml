import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// AlbumAppearanceView.swift: the panel's colours (automatic from the cover, or your own)
// and the still scene grown from the cover behind it, with a live preview.
Dialog {
    id: root
    property string albumId: ""
    property var saved: ({})
    property var draft: ({})
    property var info: ({})
    readonly property var colors: (albumId, draftRevision, app.draftPalette(albumId, draft))
    readonly property string scene: (albumId, draftRevision, app.sceneSource(albumId, draft))
    property int draftRevision: 0

    function start(id) {
        albumId = id
        info = app.albumInfo(id)
        saved = app.albumAppearance(id)
        draft = {
            backgroundHex: saved.backgroundHex, textHex: saved.textHex, accentHex: saved.accentHex,
            sceneEnabled: saved.sceneEnabled, sceneStrength: saved.sceneStrength, sceneVariation: saved.sceneVariation
        }
        draftRevision++
        open()
    }
    function set(key, value) { const d = Object.assign({}, draft); d[key] = value; draft = d; draftRevision++ }

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    width: Math.min(900, parent.width - 40)
    title: "Colors & Scene"
    padding: 20
    standardButtons: Dialog.Cancel | Dialog.Save
    onAccepted: app.setAlbumAppearance(albumId, draft)

    component ColorRow: RowLayout {
        id: row
        property string label
        property string key
        property string automatic
        readonly property string current: root.draft[key] || ""
        spacing: 8
        Label { text: row.label; color: Theme.text; Layout.preferredWidth: 90 }
        Rectangle {
            width: 22; height: 22; radius: 4
            color: row.current || row.automatic
            border.color: Theme.hairline
        }
        TextField {
            Layout.fillWidth: true
            text: row.current || row.automatic
            placeholderText: "#RRGGBB"
            validator: RegularExpressionValidator { regularExpression: /#?[0-9A-Fa-f]{0,6}/ }
            onEditingFinished: {
                const v = text.startsWith("#") ? text : "#" + text
                root.set(row.key, v.length === 7 && v.toLowerCase() !== row.automatic.toLowerCase() ? v : "")
            }
        }
        Button {
            text: "Auto"
            enabled: row.current !== ""
            onClicked: root.set(row.key, "")
        }
    }

    contentItem: RowLayout {
        spacing: 24
        ColumnLayout {
            Layout.preferredWidth: 480
            spacing: 10
            // Preview: the panel as it will look.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 300
                radius: 8
                clip: true
                color: root.colors.background || Theme.panel
                Image {
                    anchors.fill: parent
                    source: root.opened ? root.scene : ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    opacity: status === Image.Ready ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: 250 } }
                    BusyIndicator {
                        anchors.centerIn: parent
                        running: parent.status === Image.Loading
                        visible: running
                    }
                }
                ColumnLayout {
                    anchors.left: parent.left; anchors.top: parent.top
                    anchors.margins: 22
                    width: parent.width * 0.55
                    spacing: 4
                    Label { text: root.info.title || ""; color: root.colors.foreground || Theme.text; font.pixelSize: 22; font.family: "Georgia"; font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.fillWidth: true }
                    Label { text: root.info.artist || ""; color: root.colors.accent || Theme.accent; font.pixelSize: 14; elide: Text.ElideRight; Layout.fillWidth: true }
                    Item { Layout.preferredHeight: 10 }
                    Repeater {
                        model: Math.min(5, (root.opened ? app.albumTracks(root.albumId) : []).length)
                        RowLayout {
                            required property int index
                            spacing: 10
                            Label { text: index + 1; color: root.colors.secondary || Theme.secondary; font.pixelSize: 12; Layout.preferredWidth: 16 }
                            Label { text: app.albumTracks(root.albumId)[index].title; color: root.colors.foreground || Theme.text; font.pixelSize: 13; elide: Text.ElideRight; Layout.fillWidth: true }
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.secondary; font.pixelSize: 12
                text: root.saved.hasArtwork === false ? "This album has no cover to grow a scene from."
                    : "The scene stays still. It uses the cover’s shapes, textures and colours, with a quieter area behind titles and tracks. Text always keeps its contrast."
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 10
            Label { text: "Colours"; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold }
            ColorRow { label: "Background"; key: "backgroundHex"; automatic: (root.saved.automatic || {}).background || ""; Layout.fillWidth: true }
            ColorRow { label: "Text"; key: "textHex"; automatic: (root.saved.automatic || {}).text || ""; Layout.fillWidth: true }
            ColorRow { label: "Accent"; key: "accentHex"; automatic: (root.saved.automatic || {}).accent || ""; Layout.fillWidth: true }
            Label { text: "Colours you choose are adjusted if needed so text stays readable."; color: Theme.secondary; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: "Scene"; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold; Layout.topMargin: 8 }
            CheckBox {
                text: "Show a scene behind the panel"
                palette.windowText: Theme.text
                checked: root.draft.sceneEnabled !== false
                enabled: root.saved.hasArtwork !== false
                onToggled: root.set("sceneEnabled", checked)
            }
            RowLayout {
                enabled: root.draft.sceneEnabled !== false && root.saved.hasArtwork !== false
                Label { text: "Strength"; color: Theme.text; Layout.preferredWidth: 90 }
                Slider {
                    id: strength
                    Layout.fillWidth: true
                    from: 0; to: 1
                    value: root.draft.sceneStrength !== undefined ? root.draft.sceneStrength : 0.55
                    onPressedChanged: if (!pressed) root.set("sceneStrength", Math.round(value * 100) / 100)
                }
                Label { text: Math.round(strength.value * 100) + " %"; color: Theme.secondary; Layout.preferredWidth: 40 }
            }
            RowLayout {
                enabled: root.draft.sceneEnabled !== false && root.saved.hasArtwork !== false
                Button { text: "New Scene"; onClicked: root.set("sceneVariation", (root.draft.sceneVariation || 0) + 1) }
                Label { text: "A different arrangement of the cover’s textures."; color: Theme.secondary; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            }
            Button {
                text: "Reset to Automatic"
                Layout.topMargin: 8
                onClicked: { root.draft = { backgroundHex: "", textHex: "", accentHex: "", sceneEnabled: true, sceneStrength: 0.55, sceneVariation: 0 }; root.draftRevision++ }
            }
        }
    }
}
