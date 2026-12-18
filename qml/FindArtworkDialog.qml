import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Find Artwork Online (MusicDownloadViews.swift): MusicBrainz search, then every front,
// back, disc and booklet image the Cover Art Archive, TheAudioDB and fanart.tv have for
// the chosen album, sorted onto tabs.
Dialog {
    id: root
    property string albumId
    property int selected: -1
    property int chosen: -1          // candidate index
    property string kind: "front"
    readonly property var kinds: ["front", "back", "disc", "booklet"]
    readonly property var kindLabels: ["Front Cover", "Back Cover", "Disc Art", "Booklet"]
    readonly property var shown: app.artCandidates.filter(c => c.kind === root.kind)
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(900, parent.width - 40)
    height: Math.min(620, parent.height - 40)
    modal: true
    padding: 20
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { color: Theme.panel; radius: 10; border.color: Theme.hairline }

    // kind: which tab to open on ("front", "back", "disc", "booklet").
    function start(id, startKind) {
        albumId = id
        kind = startKind || "front"
        const info = app.albumInfo(id)
        titleField.text = info.title || ""
        artistField.text = info.artist === "Various Artists" ? "" : (info.artist || "")
        selected = -1; chosen = -1
        app.clearLookup()
        open()
        search()
    }
    function search() { selected = -1; chosen = -1; app.searchArtwork(titleField.text, artistField.text) }
    function useLabel() {
        const c = app.artCandidates[chosen]
        if (!c) return "Use"
        if (c.kind === "front") return "Use as Cover"
        if (c.kind === "back") return "Use as Back Cover"
        if (c.kind === "disc") return "Use as Disc " + (c.disc || 1) + " Art"
        if (c.kind === "booklet") return "Use This Page"
        return "Use"
    }
    onClosed: app.clearLookup()
    // Pick the first result by itself, so the images appear without another click.
    Connections {
        target: app
        function onLookupChanged() {
            if (root.opened && root.selected < 0 && app.artworkResults.length > 0 && !app.lookupBusy) {
                root.selected = 0
                app.loadArtCandidates(0)
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label { text: "Find Artwork Online"; font.pixelSize: 20; font.bold: true; color: Theme.text; Layout.fillWidth: true }
            Button { text: "Close"; onClicked: root.close() }
        }
        RowLayout {
            TextField { id: titleField; Layout.fillWidth: true; placeholderText: "Album title"; onAccepted: root.search(); selectByMouse: true }
            TextField { id: artistField; Layout.fillWidth: true; placeholderText: "Artist"; onAccepted: root.search(); selectByMouse: true }
            Button { text: "Search"; enabled: !app.lookupBusy && titleField.text.trim() !== ""; onClicked: root.search() }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16
            ListView {
                Layout.preferredWidth: 240
                Layout.fillHeight: true
                clip: true
                model: app.artworkResults
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    highlighted: root.selected === index
                    onClicked: { root.selected = index; root.chosen = -1; app.loadArtCandidates(index) }
                    contentItem: ColumnLayout {
                        spacing: 1
                        Label { text: modelData.title; color: Theme.text; font.pixelSize: 13; elide: Text.ElideRight; Layout.fillWidth: true }
                        Label { text: modelData.artist + (modelData.year ? " · " + modelData.year : ""); color: Theme.secondary; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8
                TabBar {
                    id: tabs
                    Layout.fillWidth: true
                    currentIndex: root.kinds.indexOf(root.kind)
                    onCurrentIndexChanged: if (currentIndex >= 0) { root.kind = root.kinds[currentIndex]; root.chosen = -1 }
                    Repeater {
                        model: root.kinds.length
                        TabButton {
                            required property int index
                            readonly property int count: app.artCandidates.filter(c => c.kind === root.kinds[index]).length
                            text: root.kindLabels[index] + (count > 0 ? "  " + count : "")
                        }
                    }
                }
                GridView {
                    id: grid
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    cellWidth: 150; cellHeight: 178
                    model: root.shown
                    ScrollBar.vertical: ScrollBar {}
                    delegate: Item {
                        required property var modelData
                        width: grid.cellWidth; height: grid.cellHeight
                        Rectangle {
                            anchors.fill: parent; anchors.margins: 4
                            radius: 6
                            color: root.chosen === modelData.index ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.25) : Theme.fieldBg
                            border.color: root.chosen === modelData.index ? Theme.accent : "transparent"
                            border.width: 2
                            Image {
                                id: thumb
                                x: 8; y: 8; width: parent.width - 16; height: width
                                source: modelData.preview
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                sourceSize: Qt.size(260, 260)
                                BusyIndicator { anchors.centerIn: parent; running: thumb.status === Image.Loading; visible: running; width: 28; height: 28 }
                            }
                            Label {
                                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                anchors.margins: 6
                                text: [modelData.kind === "disc" ? "Disc " + (modelData.disc || 1) : modelData.kind === "booklet" ? "Page " + modelData.disc : "",
                                       modelData.source, modelData.note].filter(s => s).join(" · ")
                                color: Theme.secondary; font.pixelSize: 10
                                elide: Text.ElideRight
                                horizontalAlignment: Text.AlignHCenter
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: root.chosen = modelData.index
                                onDoubleClicked: app.useArtCandidate(root.albumId, modelData.index)
                            }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: grid.count === 0 && !app.lookupBusy && root.selected >= 0
                        text: "No " + root.kindLabels[tabs.currentIndex].toLowerCase() + " images for this album."
                        color: Theme.secondary
                    }
                    BusyIndicator { anchors.centerIn: parent; running: app.lookupBusy; visible: running }
                }
            }
        }
        Label { visible: app.lookupMessage !== ""; text: app.lookupMessage; color: Theme.secondary; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            Label {
                Layout.fillWidth: true
                text: "Search by MusicBrainz. Images from the Cover Art Archive, TheAudioDB" + (String(app.setting("artwork.fanartKey", "")).trim() ? " and fanart.tv" : "")
                      + ". Double-click an image to use it."
                color: Theme.secondary; font.pixelSize: 11; wrapMode: Text.Wrap
            }
            Button {
                text: "Add Back && Disc Art"
                enabled: !app.lookupBusy && app.artCandidates.some(c => c.kind === "back" || c.kind === "disc")
                onClicked: app.useSuggestedArt(root.albumId, false)
                ToolTip.visible: hovered; ToolTip.text: "Saves the usual picks: a back cover and one image for each disc."
            }
            Button {
                text: "Use Whole Booklet"
                visible: root.kind === "booklet"
                enabled: !app.lookupBusy && root.chosen >= 0
                onClicked: app.useBooklet(root.albumId, root.chosen)
            }
            Button { text: root.useLabel(); highlighted: true; enabled: !app.lookupBusy && root.chosen >= 0; onClicked: app.useArtCandidate(root.albumId, root.chosen) }
        }
    }
}
