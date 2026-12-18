import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

// SettingsView.swift, LastFmSettings.swift and AnalogSettingsView in one window with a
// sidebar: General, Last.fm, Analog, Media & Demo. showPage(n) opens it on a page.
ApplicationWindow {
    id: root
    title: "Settings"
    width: 640; height: 640
    minimumWidth: 520; minimumHeight: 420
    color: Theme.base

    function showPage(index) { pages.currentIndex = index; show(); raise(); requestActivate() }

    // QSettings hands back strings from the INI file on some platforms.
    function flag(key, fallback) { app.mediaRevision; const v = app.setting(key, fallback); return v === true || v === "true" }
    function num(key, fallback) { app.mediaRevision; const v = parseFloat(app.setting(key, fallback)); return isNaN(v) ? fallback : v }
    function str(key, fallback) { app.mediaRevision; return String(app.setting(key, fallback)) }

    component SectionTitle: Label {
        color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold
        Layout.topMargin: 14; Layout.fillWidth: true
    }
    component Note: Label {
        color: Theme.secondary; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
    }
    component Check: CheckBox { palette.windowText: Theme.text; Layout.fillWidth: true }
    component SettingCheck: Check {
        property string key
        property bool fallback: true
        checked: root.flag(key, fallback)
        onToggled: app.setSetting(key, checked)
    }
    component Choice: RowLayout {
        id: choice
        property string label
        property string key
        property string fallback
        property var values: []
        property var labels: []
        Layout.fillWidth: true
        spacing: 10
        Label { text: choice.label; color: Theme.text; Layout.preferredWidth: 170 }
        ComboBox {
            Layout.fillWidth: true
            model: choice.labels
            currentIndex: Math.max(0, choice.values.indexOf(root.str(choice.key, choice.fallback)))
            onActivated: (i) => app.setSetting(choice.key, choice.values[i])
        }
    }
    component Percent: RowLayout {
        id: percent
        property string label
        property string key
        property real fallback
        Layout.fillWidth: true
        spacing: 10
        Label { text: percent.label; color: Theme.text; Layout.preferredWidth: 170; wrapMode: Text.WordWrap }
        Slider {
            id: slider
            Layout.fillWidth: true
            from: 0; to: 1
            value: root.num(percent.key, percent.fallback)
            onMoved: app.setSetting(percent.key, Math.round(value * 100) / 100)
        }
        Label { text: Math.round(slider.value * 100) + " %"; color: Theme.secondary; Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight }
        Label {
            text: "Reset"; font.pixelSize: 11; color: Theme.accent
            Layout.preferredWidth: 36
            opacity: Math.abs(slider.value - percent.fallback) > 0.005 ? 1 : 0
            MouseArea { anchors.fill: parent; enabled: parent.opacity > 0; cursorShape: Qt.PointingHandCursor; onClicked: app.setSetting(percent.key, percent.fallback) }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 160
            color: Theme.bar
            ListView {
                id: sidebar
                anchors.fill: parent
                anchors.topMargin: 12
                model: ["General", "Last.fm", "Analog", "Media and Demo"]
                currentIndex: pages.currentIndex
                delegate: ItemDelegate {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    text: modelData
                    palette.text: Theme.text
                    highlighted: ListView.isCurrentItem
                    onClicked: pages.currentIndex = index
                }
            }
        }

        StackLayout {
            id: pages
            Layout.fillWidth: true
            Layout.fillHeight: true

            // ----- General -----
            ScrollView {
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width - 40
                    x: 20
                    spacing: 8
                    SectionTitle { text: "Appearance"; Layout.topMargin: 18 }
                    RowLayout {
                        Label { text: "Theme"; color: Theme.text; Layout.preferredWidth: 170 }
                        ComboBox { model: ["Dark", "Light", "Match System"]; currentIndex: app.theme; onActivated: (i) => app.theme = i; Layout.fillWidth: true }
                    }
                    Choice {
                        label: "Cover Flow theme"; key: "coverFlow.theme"; fallback: "standard"
                        values: ["standard", "responsive", "midnight", "paper", "ember", "ocean", "forest", "rose", "sleek", "minimal", "realistic"]
                        labels: ["Standard", "Responsive (colors from the cover)", "Midnight", "Paper", "Ember", "Ocean", "Forest", "Rose",
                                 "Sleek (glossy black shelf)", "Minimal (plain white shelf)", "Realistic (walnut shelf)"]
                    }
                    Note { text: "Dark lets covers stand out most. The background takes a quiet tint from the album you’re browsing." }

                    SectionTitle { text: "Album View" }
                    Check { text: "Keep Album View above other windows"; checked: app.albumViewKeepOnTop; onToggled: app.albumViewKeepOnTop = checked }
                    SettingCheck { text: "Artwork focus: hide controls when idle"; key: "albumView/focusMode"; fallback: false }
                    Note { text: "Size and position are remembered between launches. Immersive always hides controls after a few seconds; move the pointer or press any key to bring them back." }

                    SectionTitle { text: "Back Covers & Disc Art" }
                    Choice {
                        label: "When turning a cover over"; key: "coverFlip.style"; fallback: "flip"
                        values: ["flip", "spin", "back", "jewel"]
                        labels: ["Flip, with Discs Sliding Out", "Flip, with a Spinning Disc", "Flip to the Back Cover Only", "Open Like a Jewel Case"]
                    }
                    Note { text: "Flip a cover in Cover Flow (F or Alt-click) to see its back and its discs. Cover Flow looks for images named like “Back.jpg” or “CD1.png” beside your music (and in Scans or Artwork folders), pictures embedded in the files, and online in the Cover Art Archive and TheAudioDB (Find Back Cover & Disc Art Online)." }
                    RowLayout {
                        Label { text: "fanart.tv personal key"; color: Theme.text; Layout.preferredWidth: 170 }
                        TextField {
                            Layout.fillWidth: true
                            text: root.str("artwork.fanartKey", "")
                            placeholderText: "Optional"
                            selectByMouse: true
                            onEditingFinished: app.setSetting("artwork.fanartKey", text.trim())
                        }
                    }
                    Note { text: "A free personal key from fanart.tv adds its large collection of disc art." }

                    SectionTitle { text: "Editing" }
                    Check { text: "Save album and track edits to the audio files"; checked: app.writeEditsToFiles; onToggled: app.writeEditsToFiles = checked }
                    Note { text: app.canEmbedArtwork
                                 ? "Edits and new artwork are also written into the files’ tags (MP3, M4A, FLAC, Ogg, Opus, WAV, AIFF), so other players see them. Files are replaced safely: Cover Flow writes a copy first."
                                 : "Edits are also written into the files’ tags, so other players see them. This build can’t embed artwork in files." }

                    SectionTitle { text: "Your Library & Saved Data" }
                    Note { text: "Library data is kept in " + app.dataFolder + ": the collection and album edits (Library.json), queue and playback position (Playback.json) and artwork originals (Artwork)." }
                    RowLayout {
                        Button { text: "Show Data Folder"; onClicked: app.revealDataFolder() }
                        Button { text: "Remove Everything from Collection…"; enabled: app.albums.count > 0; onClicked: confirmClear.open() }
                    }
                    Item { Layout.preferredHeight: 20 }
                }
            }

            // ----- Last.fm -----
            ScrollView {
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width - 40
                    x: 20
                    spacing: 8
                    SectionTitle { text: "Last.fm"; Layout.topMargin: 18 }
                    Note { text: "Send your listening history to Last.fm. Songs count after you listen to half the track or four minutes; pauses and seeking don’t count." }
                    Check { text: "Scrobble my listening"; enabled: app.lastfm.connected; checked: app.lastfm.enabled; onToggled: app.lastfm.enabled = checked }
                    Label {
                        Layout.fillWidth: true
                        color: Theme.text
                        wrapMode: Text.WordWrap
                        text: app.lastfm.connected ? "Connected as " + app.lastfm.username
                                                     + (app.lastfm.pendingCount > 0 ? " · " + app.lastfm.pendingCount + " pending" : "")
                            : app.lastfm.authorizationPending ? "Waiting for you to allow access in your browser…"
                            : app.lastfm.configured ? "Not connected" : "Not set up"
                    }
                    Note { text: app.lastfm.status; visible: app.lastfm.status.length > 0 }
                    RowLayout {
                        Button { text: app.lastfm.configured ? "Change App Credentials…" : "Set Up Last.fm…"; enabled: !app.lastfm.busy; onClicked: setupPane.visible = !setupPane.visible }
                        Button { text: "Connect…"; visible: app.lastfm.configured && !app.lastfm.connected && !app.lastfm.authorizationPending; enabled: !app.lastfm.busy; onClicked: app.lastfm.beginConnection() }
                        Button { text: "I’ve Allowed Access"; visible: app.lastfm.authorizationPending; enabled: !app.lastfm.busy; onClicked: app.lastfm.finishConnection() }
                        Button { text: "Cancel"; visible: app.lastfm.authorizationPending; onClicked: app.lastfm.cancelConnection() }
                        Button { text: "Send Pending Now"; visible: app.lastfm.connected && app.lastfm.pendingCount > 0; enabled: !app.lastfm.busy; onClicked: app.lastfm.retryPending() }
                        Button { text: "Disconnect"; visible: app.lastfm.connected; onClicked: app.lastfm.disconnect() }
                    }
                    Note { text: "Disconnecting clears pending listens on this PC."; visible: app.lastfm.connected }
                    ColumnLayout {
                        id: setupPane
                        visible: false
                        Layout.fillWidth: true
                        spacing: 8
                        SectionTitle { text: "Set Up Last.fm" }
                        Note { text: "Register a Last.fm API account for Cover Flow (last.fm/api/account/create), then enter its API key and shared secret. Last.fm uses these to identify the player; you’ll authorize your listening account in your browser next." }
                        TextField { id: apiKey; placeholderText: "API key"; Layout.fillWidth: true; selectByMouse: true }
                        TextField { id: secret; placeholderText: "Shared secret"; echoMode: TextInput.Password; Layout.fillWidth: true; selectByMouse: true }
                        Note { text: "Changing app credentials disconnects your account and clears pending listens. Your Last.fm password is never entered here." }
                        RowLayout {
                            Button {
                                text: "Save"
                                enabled: apiKey.text.trim().length > 0 && secret.text.trim().length > 0
                                onClicked: if (app.lastfm.configure(apiKey.text.trim(), secret.text.trim())) { apiKey.text = ""; secret.text = ""; setupPane.visible = false }
                            }
                            Button { text: "Cancel"; onClicked: setupPane.visible = false }
                        }
                    }
                    Note { text: "Credentials are kept in Windows Credential Manager. Eligible listens wait on this PC when offline. Demo tracks and tracks with incomplete tags are skipped." }
                    Item { Layout.preferredHeight: 20 }
                }
            }

            // ----- Analog -----
            ScrollView {
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width - 40
                    x: 20
                    spacing: 8
                    readonly property bool fx: root.flag("analog.fx.enabled", true)
                    SectionTitle { text: "Analog Emulation"; Layout.topMargin: 18 }
                    Choice {
                        label: "Show albums as"; key: "analog.media"; fallback: "cd"
                        values: ["cd", "vinyl", "cassette", "auto"]
                        labels: ["CD", "Vinyl LP", "Cassette", "Auto (by genre and year)"]
                    }
                    Note { text: "Auto picks from an album’s genre tag (“Vinyl”, “LP”, “Cassette”, “Tape”, “CD”), otherwise its decade: before 1980 vinyl, the 1980s cassette, later CD. Right-click an album’s Record or Cassette button to choose its media yourself." }
                    SettingCheck { text: "Enable Physical Audio FX"; key: "analog.fx.enabled" }

                    SectionTitle { text: "Vinyl" }
                    Percent { label: "Surface Noise / Rumble"; key: "analog.vinyl.surfaceNoise"; fallback: 0.25; enabled: parent.fx }
                    Percent { label: "Dust & Scratches (Clicks/Pops)"; key: "analog.vinyl.dust"; fallback: 0.15; enabled: parent.fx }
                    Choice { label: "Vinyl Rotation Speed"; key: "analog.vinyl.speed"; fallback: "33"; values: ["33", "45"]; labels: ["33⅓ RPM", "45 RPM"] }
                    Choice { label: "Record"; key: "analog.vinyl.color"; fallback: "black"; values: ["black", "album"]; labels: ["Black", "Coloured to Match the Cover"] }
                    SettingCheck { text: "Show the paper inner sleeve"; key: "analog.vinyl.innerSleeve" }

                    SectionTitle { text: "Cassette" }
                    Percent { label: "Tape Hiss Level"; key: "analog.cassette.hiss"; fallback: 0.20; enabled: parent.fx }
                    Choice {
                        label: "Tape Type Profile"; key: "analog.cassette.tapeType"; fallback: "typeI"; enabled: parent.fx
                        values: ["typeI", "typeII", "typeIV"]
                        labels: ["Type I (Normal)", "Type II (Chrome)", "Type IV (Metal)"]
                    }
                    Percent { label: "Wow & Flutter (Wear & Age)"; key: "analog.cassette.wowFlutter"; fallback: 0.10; enabled: parent.fx }
                    Choice { label: "Shell"; key: "analog.cassette.shell"; fallback: "smoked"; values: ["smoked", "black", "white"]; labels: ["Smoked Clear", "Black", "White"] }
                    SettingCheck { text: "Keep cassettes in their cases"; key: "analog.cassette.cased" }
                    Note { text: "Type I tapes hiss the most, brightest around 6–12 kHz; chrome and metal are quieter. Every cassette is gently saturated and rolled off above 15 kHz." }

                    SectionTitle { text: "Playback Link" }
                    SettingCheck { text: "Mute surface noise and hiss when paused or stopped"; key: "analog.autoMute"; enabled: parent.fx }
                    RowLayout {
                        enabled: parent.fx
                        Label { text: "Fade"; color: Theme.text; Layout.preferredWidth: 170 }
                        Slider {
                            id: fade
                            Layout.fillWidth: true
                            from: 0.1; to: 2.0; stepSize: 0.1
                            value: root.num("analog.fadeSeconds", 0.5)
                            onMoved: app.setSetting("analog.fadeSeconds", Math.round(value * 10) / 10)
                        }
                        Label { text: fade.value.toFixed(1) + " s"; color: Theme.secondary; Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight }
                    }
                    Note { text: "Noise fades in when playback starts and out when it stops." }
                    Item { Layout.preferredHeight: 20 }
                }
            }

            // ----- Media & Demo -----
            ScrollView {
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width - 40
                    x: 20
                    spacing: 8
                    SectionTitle { text: "Media Folder"; Layout.topMargin: 18 }
                    Check { text: "Keep media organized"; checked: app.keepOrganized; onToggled: app.keepOrganized = checked }
                    RowLayout {
                        enabled: app.keepOrganized
                        Label { text: "When importing"; color: Theme.text; Layout.preferredWidth: 170 }
                        RadioButton { text: "Copy files"; palette.windowText: Theme.text; checked: app.mediaImportMode === "copy"; onClicked: app.mediaImportMode = "copy" }
                        RadioButton { text: "Move files"; palette.windowText: Theme.text; checked: app.mediaImportMode === "move"; onClicked: app.mediaImportMode = "move" }
                    }
                    RowLayout {
                        enabled: app.keepOrganized
                        Label { text: "Location"; color: Theme.text; Layout.preferredWidth: 170 }
                        Label { text: app.mediaFolder; color: Theme.secondary; elide: Text.ElideMiddle; Layout.fillWidth: true }
                        Button { text: "Change…"; onClicked: mediaFolderPicker.open() }
                    }
                    Note {
                        text: !app.keepOrganized ? "Off: Cover Flow plays files where they are and never copies or moves them."
                              : (app.mediaImportMode === "copy"
                                 ? "A copy of each imported file goes into the media folder; your originals stay where they are."
                                 : "Imported files are moved into the media folder. Files that can’t be moved (for example on a read-only drive) are copied instead.")
                                + " Files are arranged as Artist › Album › “01 Title”. Lyric files (.lrc) beside a track come along with it."
                    }
                    RowLayout {
                        Button {
                            text: "Organize Existing Music…"
                            enabled: app.keepOrganized && !app.importing && app.albums.count > 0
                            onClicked: { confirmOrganize.count = app.tracksOutsideMediaFolder(); confirmOrganize.open() }
                        }
                        Button { text: "Show in Explorer"; enabled: app.keepOrganized; onClicked: app.revealMediaFolder() }
                        Button { text: "Use Default"; visible: !app.mediaFolderIsDefault; enabled: app.keepOrganized; onClicked: app.resetMediaFolder() }
                    }

                    SectionTitle { text: "Demo Collection" }
                    Note { text: "Five clearly labelled demo albums with original synthesized music and generated covers, made on this PC. Remove them any time; your own music is unaffected." }
                    RowLayout {
                        Button { text: app.hasDemo ? "Rebuild Demo Collection" : "Add Demo Collection"; enabled: !app.importing; onClicked: app.addDemoCollection() }
                        Button { text: "Remove Demo Collection"; visible: app.hasDemo; enabled: !app.importing; onClicked: app.removeDemoCollection() }
                    }
                    Item { Layout.preferredHeight: 20 }
                }
            }
        }
    }

    FolderDialog {
        id: mediaFolderPicker
        title: "Choose Media Folder"
        onAccepted: app.setMediaFolder(selectedFolder)
    }
    Dialog {
        id: confirmOrganize
        property int count: 0
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, root.width - 40)
        modal: true
        title: confirmOrganize.count === 0 ? "Everything is already in your media folder"
                           : (app.mediaImportMode === "copy" ? "Copy " : "Move ") + (confirmOrganize.count === 1 ? "1 file" : confirmOrganize.count + " files") + " into your media folder?"
        standardButtons: confirmOrganize.count === 0 ? Dialog.Ok : (Dialog.Ok | Dialog.Cancel)
        background: Rectangle { color: Theme.panel; radius: 10; border.color: Theme.hairline }
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            color: Theme.text
            text: confirmOrganize.count === 0 ? "Every track in your collection is already inside " + app.mediaFolder + "."
                  : (app.mediaImportMode === "copy" ? "Cover Flow will copy them into " : "Cover Flow will move them into ")
                    + app.mediaFolder + ", arranged as Artist › Album › “01 Title”, and play them from there."
        }
        onAccepted: if (confirmOrganize.count > 0) app.organizeExisting()
    }
    Dialog {
        id: confirmClear
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, root.width - 40)
        modal: true
        title: "Remove every album from Cover Flow?"
        standardButtons: Dialog.Cancel | Dialog.Ok
        background: Rectangle { color: Theme.panel; radius: 10; border.color: Theme.hairline }
        Label { width: parent.width; wrapMode: Text.WordWrap; color: Theme.text; text: "Your audio files stay on disk. You can import them again later." }
        onAccepted: app.removeAll()
    }
}
