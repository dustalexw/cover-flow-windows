import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// CoverFlowView.swift. One continuous `position` drives every cover; the snap is a
// spring (response 0.42 s, damping 0.86) integrated per frame.
FocusScope {
    id: root
    required property var albums          // AlbumModel
    property var selectedIds: ({})
    signal albumActivated(string albumId, int modifiers)   // click on a cover
    signal openTracks(string albumId)
    signal extendSelection(string albumId)      // Shift+arrow

    readonly property int count: albums.count
    property real position: 0
    property int target: 0
    property real velocity: 0
    readonly property int index: count === 0 ? 0 : Math.max(0, Math.min(count - 1, Math.round(position)))
    readonly property string currentId: { revision; return albums.idAt(index) }
    property int revision: 0                // bumps when album data changes
    // Turning covers over (CoverFlip.swift): F, Alt-click the centred cover, or Flip.
    property string flippedId: ""
    readonly property string turnStyle: { app.mediaRevision; return app.setting("coverFlip.style", "flip") }
    function toggleFlip(albumId) { flippedId = flippedId === albumId ? "" : albumId }

    // ----- themes (CoverFlowTheme.swift): T cycles, Shift+T goes back -----
    readonly property var themeIds: ["standard", "responsive", "midnight", "paper", "ember", "ocean", "forest", "rose", "sleek", "minimal", "realistic"]
    readonly property string theme: { app.mediaRevision; const t = String(app.setting("coverFlow.theme", "standard")); return themeIds.indexOf(t) >= 0 ? t : "standard" }
    readonly property var fixedThemes: ({
        midnight: ["#16203A", "#070A12", "#E8ECF6", "#86AEFF"], paper: ["#F6F1E6", "#E6DDCB", "#2A241C", "#8A4B1F"],
        ember: ["#34130C", "#120605", "#F7E7DD", "#FF8E52"], ocean: ["#0D313B", "#04141A", "#E0F4F6", "#52D6C8"],
        forest: ["#182C20", "#08110C", "#E5F0E7", "#92D17F"], rose: ["#F8E7EA", "#EACFD5", "#3A1E26", "#B0385A"],
        sleek: ["#1D1E22", "#060607", "#F2F2F4", "#D9DEE6"], minimal: ["#F7F7F5", "#F7F7F5", "#141414", "#141414"],
        realistic: ["#3B2A1F", "#17100B", "#F4EADB", "#E2AA5C"] })
    readonly property var responsivePalette: theme === "responsive" && currentId ? app.albumPalette(currentId) : null
    readonly property var themeColors: {
        if (fixedThemes[theme]) return fixedThemes[theme]
        if (responsivePalette) {
            const base = Qt.color(responsivePalette.background)
            const deeper = Qt.darker(base, responsivePalette.dark ? 1.6 : 1.15)
            return [base, deeper, responsivePalette.foreground, responsivePalette.accent]
        }
        return null
    }
    readonly property bool themed: themeColors !== null
    readonly property bool darkWall: themed ? (lum(wallTop) + lum(wallBottom)) / 2 < 0.3 : Theme.dark
    function lum(c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b }
    readonly property color wallTop: themed ? themeColors[0] : "transparent"
    readonly property color wallBottom: themed ? themeColors[1] : Theme.base
    readonly property color fg: themed ? themeColors[2] : Theme.text
    readonly property color accent: themed ? themeColors[3] : Theme.accent
    readonly property color secondary: themed ? Qt.rgba(fg.r, fg.g, fg.b, 0.68) : Theme.secondary
    readonly property color hover: themed ? Qt.rgba(fg.r, fg.g, fg.b, 0.10) : Theme.hover
    readonly property color hairline: themed ? Qt.rgba(fg.r, fg.g, fg.b, 0.18) : Theme.hairline
    readonly property color onAccent: (0.299 * accent.r + 0.587 * accent.g + 0.114 * accent.b) > 0.55 ? "#111111" : "white"
    readonly property real reflectionStrength: theme === "sleek" ? 1.8 : (theme === "minimal" || theme === "realistic") ? 0 : 1
    readonly property bool hasShelf: theme === "sleek" || theme === "minimal" || theme === "realistic"
    function cycleTheme(delta) {
        const i = themeIds.indexOf(theme)
        app.setSetting("coverFlow.theme", themeIds[(i + delta + themeIds.length) % themeIds.length])
    }

    // The wall behind the carousel.
    Rectangle {
        anchors.fill: parent
        z: -10
        visible: root.themed
        gradient: Gradient {
            GradientStop { position: 0; color: root.wallTop; Behavior on color { ColorAnimation { duration: 900 } } }
            GradientStop { position: 1; color: root.wallBottom; Behavior on color { ColorAnimation { duration: 900 } } }
        }
        Canvas {   // plaster for Realistic
            anchors.fill: parent
            visible: root.theme === "realistic"
            renderStrategy: Canvas.Threaded
            onWidthChanged: requestPaint(); onHeightChanged: requestPaint(); onVisibleChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                if (!visible) return
                let seed = 7
                const rnd = () => { seed = (seed * 1103515245 + 12345) % 2147483648; return seed / 2147483648 }
                const count = Math.min(6000, width * height / 140)
                for (let i = 0; i < count; ++i) {
                    ctx.fillStyle = rnd() > 0.5 ? "rgba(255,255,255,0.05)" : "rgba(0,0,0,0.10)"
                    ctx.fillRect(rnd() * width, rnd() * height, 1.2, 1.2)
                }
            }
        }
        Rectangle {   // a glow from above: lamp light (Realistic), a sheen (Sleek), the accent elsewhere
            anchors.fill: parent
            visible: root.theme !== "minimal"
            gradient: Gradient {
                GradientStop { position: 0; color: root.theme === "realistic" ? Qt.rgba(1, 0.84, 0.6, 0.20) : root.theme === "sleek" ? Qt.rgba(1, 1, 1, 0.06)
                                                     : Qt.rgba(root.accent.r, root.accent.g, root.accent.b, 0.12) }
                GradientStop { position: 0.55; color: "transparent" }
            }
        }
    }
    // The shelf the covers stand on, under the centre cover's bottom edge.
    Item {
        id: shelf
        visible: root.hasShelf && root.count > 0
        z: -5
        x: 0; width: root.width
        y: stage.y + root.coverSize
        height: root.coverSize * 0.5
        Rectangle {   // Sleek: lit front edge and a dark gloss below
            visible: root.theme === "sleek"
            width: parent.width; height: 1
            gradient: Gradient { orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "transparent" } GradientStop { position: 0.5; color: Qt.rgba(1, 1, 1, 0.35) } GradientStop { position: 1; color: "transparent" } }
        }
        Rectangle {
            visible: root.theme === "sleek"
            y: 1; width: parent.width; height: parent.height
            gradient: Gradient { GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.05) } GradientStop { position: 0.6; color: Qt.rgba(0, 0, 0, 0.35) } GradientStop { position: 1; color: "transparent" } }
        }
        Rectangle {   // Minimal: a thin line
            visible: root.theme === "minimal"
            width: parent.width; height: 1.5
            color: Qt.rgba(root.fg.r, root.fg.g, root.fg.b, 0.85)
        }
        Item {   // Realistic: a walnut shelf, its front edge and its shadow on the wall
            visible: root.theme === "realistic"
            readonly property real depth: Math.min(26, Math.max(10, root.coverSize * 0.05))
            readonly property real front: Math.min(30, Math.max(12, root.coverSize * 0.06))
            y: -depth * 0.55
            width: parent.width
            Canvas {
                id: wood
                width: parent.width; height: parent.depth + parent.front
                renderStrategy: Canvas.Threaded
                onWidthChanged: requestPaint()
                onVisibleChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    const depth = parent.depth, front = parent.front
                    function grain(y0, h, base, seed0) {
                        ctx.fillStyle = base; ctx.fillRect(0, y0, width, h)
                        let seed = seed0
                        const rnd = () => { seed = (seed * 1103515245 + 12345) % 2147483648; return seed / 2147483648 }
                        const lines = Math.max(4, Math.floor(h / 2.2))
                        for (let i = 0; i < lines; ++i) {
                            const yy = y0 + (i + rnd()) * h / lines, amp = 0.6 + rnd() * 1.6, wave = 120 + rnd() * 260, phase = rnd() * Math.PI * 2
                            ctx.beginPath(); ctx.moveTo(0, yy)
                            for (let x = 0; x <= width; x += 6) ctx.lineTo(x, yy + amp * Math.sin(x / wave * Math.PI * 2 + phase))
                            ctx.strokeStyle = rnd() > 0.35 ? "rgba(0,0,0," + (0.10 + rnd() * 0.14) + ")" : "rgba(255,255,255,0.05)"
                            ctx.lineWidth = 0.6 + rnd() * 0.9
                            ctx.stroke()
                        }
                    }
                    grain(0, depth, "#805130", 3)
                    let g = ctx.createLinearGradient(0, 0, 0, depth); g.addColorStop(0, "rgba(0,0,0,0.35)"); g.addColorStop(1, "rgba(255,255,255,0.06)")
                    ctx.fillStyle = g; ctx.fillRect(0, 0, width, depth)
                    grain(depth, front, "#5c381f", 11)
                    ctx.fillStyle = "rgba(255,219,168,0.35)"; ctx.fillRect(0, depth, width, 1)
                    g = ctx.createLinearGradient(0, depth, 0, depth + front); g.addColorStop(0, "rgba(0,0,0,0)"); g.addColorStop(1, "rgba(0,0,0,0.35)")
                    ctx.fillStyle = g; ctx.fillRect(0, depth, width, front)
                }
            }
            Rectangle {
                y: wood.height; width: parent.width; height: parent.front * 2.5
                gradient: Gradient { GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.55) } GradientStop { position: 1; color: "transparent" } }
            }
        }
    }

    // ----- layout (CoverFlowLayout) -----
    readonly property bool compactCaption: width >= 900
    readonly property real captionHeight: compactCaption ? 100 : 148
    readonly property bool showScrubber: count > 6
    readonly property real scrubberHeight: showScrubber ? 20 : 0
    readonly property real coverSize: Math.max(1, Math.min((height - captionHeight - scrubberHeight - 4 - 16 - 3) / 1.14, width * 0.58))
    readonly property real unit: coverSize * 0.3

    Connections {
        target: root.albums
        function onModelReset() { root.revision++; root.jumpToBrowsed() }
        function onDataChanged() { root.revision++ }
    }
    Component.onCompleted: jumpToBrowsed()
    onIndexChanged: {
        if (count > 0) app.browsedAlbumId = albums.idAt(index)
        if (flippedId && albums.idAt(index) !== flippedId) flippedId = ""
    }

    function jumpToBrowsed() {
        const i = albums.indexOf(app.browsedAlbumId)
        position = i >= 0 ? i : 0
        target = Math.round(position)
        velocity = 0
        spring.running = false
    }
    function snapTo(i) {
        target = Math.max(0, Math.min(count - 1, i))
        if (Theme.reduceMotion) { position = target; return }
        spring.running = true
    }
    function step(delta) {
        const base = Math.abs(target - position) < 1.5 ? target : index
        snapTo(base + delta)
    }
    function reveal(albumId) {
        const i = albums.indexOf(albumId)
        if (i >= 0) snapTo(i)
    }
    // Rubber band beyond the ends.
    function banded(p) {
        const max = Math.max(0, count - 1)
        if (p < 0) return -0.25 * (-p) / (1 - p)
        if (p > max) { const d = p - max; return max + 0.25 * d / (1 + d) }
        return p
    }

    // Spring: stiffness (2π/0.42)², damping 4π·0.86/0.42.
    FrameAnimation {
        id: spring
        onTriggered: {
            const k = 223.8, c = 25.7
            let dt = Math.min(frameTime, 0.05)
            const steps = Math.ceil(dt / 0.004)
            const h = dt / steps
            for (let s = 0; s < steps; ++s) {
                const a = -k * (root.position - root.target) - c * root.velocity
                root.velocity += a * h
                root.position += root.velocity * h
            }
            if (Math.abs(root.position - root.target) < 0.0005 && Math.abs(root.velocity) < 0.002) {
                root.position = root.target
                root.velocity = 0
                running = false
            }
        }
    }

    // ----- keyboard -----
    Keys.onPressed: (event) => {
        const shift = event.modifiers & Qt.ShiftModifier
        switch (event.key) {
        case Qt.Key_Left: step(-1); if (shift) root.extendSelection(albums.idAt(target)); event.accepted = true; break
        case Qt.Key_Right: step(1); if (shift) root.extendSelection(albums.idAt(target)); event.accepted = true; break
        case Qt.Key_Home: snapTo(0); event.accepted = true; break
        case Qt.Key_End: snapTo(count - 1); event.accepted = true; break
        case Qt.Key_PageUp: step(-5); event.accepted = true; break
        case Qt.Key_PageDown: step(5); event.accepted = true; break
        case Qt.Key_Return: case Qt.Key_Enter: if (count) root.openTracks(currentId); event.accepted = true; break
        case Qt.Key_T: if (!(event.modifiers & Qt.ControlModifier)) { root.cycleTheme(event.modifiers & Qt.ShiftModifier ? -1 : 1); event.accepted = true } break
        case Qt.Key_F: if (count && !(event.modifiers & Qt.ControlModifier)) { root.toggleFlip(currentId); event.accepted = true } break
        }
    }

    // ----- stage -----
    Item {
        id: stage
        anchors.top: parent.top
        anchors.topMargin: 8
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width
        height: root.coverSize * 1.14 + 3

        readonly property int windowStart: Math.max(0, root.index - 8)
        readonly property int windowEnd: Math.min(root.count - 1, root.index + 8)

        Repeater {
            model: root.count === 0 ? 0 : stage.windowEnd - stage.windowStart + 1
            delegate: Item {
                id: cover
                required property int index
                readonly property int albumIndex: stage.windowStart + index
                readonly property var album: { root.revision; return root.albums.get(albumIndex) }
                readonly property real size: root.coverSize
                readonly property real d: albumIndex - root.position
                readonly property real a: Math.abs(d)
                readonly property real sign: d < 0 ? -1 : 1
                readonly property real t: Math.min(a, 1)
                readonly property real eased: t * t * (3 - 2 * t)
                readonly property real gap: size * 0.68
                readonly property real spacing: size * (Theme.reduceMotion ? 0.30 : 0.18)
                readonly property real offsetX: sign * (a * spacing + (gap - spacing) * eased)
                readonly property real angle: -sign * (Theme.reduceMotion ? 0 : 62) * eased
                readonly property real scaleFactor: 1 - (Theme.reduceMotion ? 0.22 : 0.10) * eased
                readonly property real shade: Math.min(a, 1)
                readonly property real emphasis: Math.max(0, 1 - a)
                readonly property bool selected: !!root.selectedIds[album.albumId]
                readonly property bool playing: album.albumId === player.currentAlbumId
                readonly property bool centred: albumIndex === root.index && a < 0.5
                readonly property string media: { app.mediaRevision; root.revision; return app.mediaFor(album.albumId) }
                readonly property bool flipped: root.flippedId === album.albumId
                // The record or cassette leaves its sleeve while its album plays in the
                // centre (or with F); CD art slides out when the cover is turned over.
                readonly property bool out: centred && ((playing && player.hasTrack && media !== "cd") || flipped)
                readonly property string rev: album.mediaRev || "0"
                readonly property real pw: art.paintedWidth > 0 ? art.paintedWidth : size
                readonly property real ph: art.paintedHeight > 0 ? art.paintedHeight : size
                readonly property real turned: media === "cd" ? flipAngle : 0
                readonly property bool jewel: media === "cd" && root.turnStyle === "jewel"
                property real flipAngle: flipped && media === "cd" && !jewel ? 180 : 0
                // Jewel case: the lid swings open on its left hinge (0 closed … 1 open).
                property real openness: flipped && jewel ? 1 : 0
                Behavior on openness { NumberAnimation { duration: Theme.reduceMotion ? 0 : 700; easing.type: Easing.InOutCubic } }
                readonly property real lidAngle: -165 * openness
                Behavior on flipAngle { NumberAnimation { duration: Theme.reduceMotion ? 0 : 520; easing.type: Easing.InOutCubic } }
                property real slide: out ? 1 : 0
                Behavior on slide { NumberAnimation { duration: Theme.reduceMotion ? 0 : 650; easing.type: Easing.OutCubic } }
                readonly property bool spinning: playing && player.playing && centred

                width: size
                height: size * 1.14 + 3
                x: (stage.width - width) / 2
                z: -a
                opacity: Math.max(0, Math.min(1, 8 - a))
                // Rotation about the vertical centre line with perspective (eye ≈ size / 0.42),
                // then scale, then horizontal offset.
                transform: [
                    Matrix4x4 {
                        matrix: {
                            // Anchor = centre of the cover + reflection column (as on macOS).
                            const cx = cover.width / 2, cy = cover.height / 2
                            const dist = Math.max(cover.height, 1) / 0.42
                            const m = Qt.matrix4x4()
                            m.translate(Qt.vector3d(cx, cy, 0))
                            const p = Qt.matrix4x4(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -1 / dist, 1)
                            const r = Qt.matrix4x4()
                            r.rotate(cover.angle, Qt.vector3d(0, 1, 0))
                            const back = Qt.matrix4x4()
                            back.translate(Qt.vector3d(-cx, -cy, 0))
                            return m.times(p).times(r).times(back)
                        }
                    },
                    Scale { origin.x: cover.width / 2; origin.y: root.hasShelf ? cover.size : cover.height / 2; xScale: cover.scaleFactor; yScale: cover.scaleFactor },
                    Translate { x: cover.offsetX }
                ]

                // Soft shadow under the cover: a few widening, fading layers.
                Repeater {
                    model: 4
                    Rectangle {
                        required property int index
                        readonly property real spread: 2 + index * (3 + 3 * cover.emphasis)
                        x: art.paintedX - spread; y: art.paintedY - spread + 4 + 8 * cover.emphasis
                        width: art.paintedWidth + spread * 2; height: art.paintedHeight + spread * 2
                        radius: spread + 3
                        color: "black"
                        opacity: (root.darkWall ? 0.14 : 0.035) * (0.4 + 0.6 * cover.emphasis)
                    }
                }
                Rectangle {   // selection ring
                    visible: cover.selected
                    x: art.paintedX - 5; y: art.paintedY - 5
                    width: art.paintedWidth + 10; height: art.paintedHeight + 10
                    radius: 6; color: "transparent"
                    border.color: root.accent; border.width: 3
                }
                // ----- CD discs (behind the cover, slide out when it is turned over) -----
                Repeater {
                    model: cover.media === "cd" && root.turnStyle !== "back" && !cover.jewel && cover.centred && (cover.flipped || cover.slide > 0)
                           ? Math.max(1, Math.min(3, cover.album.discCount || 1)) : 0
                    Image {
                        required property int index
                        readonly property real d: cover.ph * 0.94
                        width: d; height: d
                        x: art.paintedX + (cover.pw - d) / 2 + cover.slide * cover.pw * (0.52 + index * 0.16)
                        y: art.paintedY + (cover.ph - d) / 2 + index * cover.ph * 0.02
                        z: -1 - index
                        source: "image://artwork/disc/" + cover.album.albumId + "/" + (index + 1) + "/" + cover.rev
                        sourceSize: Qt.size(720, 720)
                        asynchronous: true
                        smooth: true
                        RotationAnimator on rotation {
                            from: 0; to: 360; duration: 2400; loops: Animation.Infinite
                            running: root.turnStyle === "spin" && cover.slide > 0.9 && !Theme.reduceMotion
                        }
                    }
                }
                // ----- jewel case: the tray with the disc on its hub -----
                Item {
                    visible: cover.openness > 0.001
                    x: art.paintedX; y: art.paintedY
                    width: cover.pw; height: cover.ph
                    z: -0.5
                    Rectangle {
                        anchors.fill: parent; radius: 3
                        gradient: Gradient { GradientStop { position: 0; color: "#292929" } GradientStop { position: 1; color: "#0d0d0d" } }
                        border.color: Qt.rgba(1, 1, 1, 0.12)
                    }
                    Rectangle {   // moulded ring around the disc well
                        anchors.centerIn: parent
                        width: Math.min(cover.pw, cover.ph) * 0.95; height: width; radius: width / 2
                        color: "transparent"; border.color: Qt.rgba(1, 1, 1, 0.07); border.width: Math.max(1, cover.size * 0.006)
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.min(cover.pw, cover.ph) * 0.88; height: width; radius: width / 2
                        color: Qt.rgba(0, 0, 0, 0.35)
                    }
                    Image {
                        anchors.centerIn: parent
                        width: Math.min(cover.pw, cover.ph) * 0.86; height: width
                        source: cover.openness > 0.001 ? "image://artwork/disc/" + cover.album.albumId + "/1/" + cover.rev : ""
                        sourceSize: Qt.size(720, 720)
                        asynchronous: true
                        smooth: true
                    }
                    Rectangle {   // the hub's clear ring and centre hole
                        anchors.centerIn: parent
                        width: cover.size * 0.16; height: width; radius: width / 2
                        color: Qt.rgba(1, 1, 1, 0.10)
                        border.color: Qt.rgba(1, 1, 1, 0.28); border.width: Math.max(1, cover.size * 0.01)
                        Rectangle { anchors.centerIn: parent; width: cover.size * 0.05; height: width; radius: width / 2; color: "#0f0f0f" }
                    }
                    Rectangle {   // hinge ribs
                        width: cover.size * 0.055; height: parent.height
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.10) }
                            GradientStop { position: 0.5; color: Qt.rgba(0, 0, 0, 0.25) }
                            GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0.08) }
                        }
                    }
                }
                // ----- vinyl: the record peeks out of its jacket and slides out to play -----
                Item {
                    id: record
                    visible: cover.media === "vinyl"
                    z: -1
                    readonly property real d: cover.ph * 0.97
                    width: d; height: d
                    x: art.paintedX + (cover.pw - d) / 2 + cover.pw * (0.13 + 0.45 * cover.slide)
                    y: art.paintedY + (cover.ph - d) / 2
                    Image {
                        id: recordImage
                        anchors.fill: parent
                        source: record.visible ? "image://artwork/vinyl/" + cover.album.albumId + "/" + cover.rev + "/"
                                                 + (app.mediaRevision, app.setting("analog.vinyl.color", "black")) : ""
                        sourceSize: Qt.size(cover.size > 360 ? 1100 : 720, cover.size > 360 ? 1100 : 720)
                        asynchronous: true
                        smooth: true
                        RotationAnimator on rotation {
                            id: spin
                            from: 0; to: 360; loops: Animation.Infinite
                            duration: (app.mediaRevision, app.setting("analog.vinyl.speed", "33")) === "45" ? 1333 : 1800
                            running: cover.spinning && cover.slide > 0.9 && !Theme.reduceMotion && !scratchHandle.held
                            onRunningChanged: if (!running) recordImage.rotation = recordImage.rotation % 360
                        }
                    }
                    Image {   // highlight stays still while the record turns
                        anchors.fill: parent
                        source: record.visible ? "image://artwork/sheen/0" : ""
                        sourceSize: Qt.size(720, 720)
                        asynchronous: true
                        opacity: 0.9
                    }
                    // Grab the playing record and turn it by hand: the music follows,
                    // backwards and forwards, and carries on from there when you let go.
                    MouseArea {
                        id: scratchHandle
                        anchors.fill: parent
                        enabled: cover.playing && player.hasTrack && cover.slide > 0.9
                        visible: enabled
                        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                        preventStealing: true
                        property real lastAngle: 0
                        property real turned: 0
                        property bool held: false
                        readonly property real rpm: { const s = app.recordSpeed(cover.album.albumId); return s === "45" ? 45 : s === "78" ? 78 : 100 / 3 }
                        function angleAt(mx, my) { return Math.atan2(my - height / 2, mx - width / 2) * 180 / Math.PI }
                        onPressed: (mouse) => {
                            const dx = mouse.x - width / 2, dy = mouse.y - height / 2
                            if (dx * dx + dy * dy > width * width / 4) { mouse.accepted = false; return }
                            lastAngle = angleAt(mouse.x, mouse.y); turned = 0; held = true
                            app.beginScratch(false)
                        }
                        onPositionChanged: (mouse) => {
                            if (!held) return
                            const dx = mouse.x - width / 2, dy = mouse.y - height / 2
                            if (dx * dx + dy * dy < width * width * 0.0025) return   // too close to the spindle
                            const angle = angleAt(mouse.x, mouse.y)
                            let delta = angle - lastAngle
                            while (delta > 180) delta -= 360
                            while (delta < -180) delta += 360
                            turned += delta; lastAngle = angle
                            recordImage.rotation += delta
                            app.scratchTo(turned / (rpm * 6))
                        }
                        function release() { if (held) { held = false; app.endScratch() } }
                        onReleased: release()
                        onCanceled: release()
                        Component.onDestruction: release()
                    }
                    // A thin paper inner sleeve between the record and the jacket.
                    Rectangle {
                        visible: cover.slide > 0.01
                                 && (app.mediaRevision, app.setting("analog.vinyl.innerSleeve", true)) !== false
                                 && app.setting("analog.vinyl.innerSleeve", true) !== "false"
                        x: -record.x + art.paintedX + cover.pw * (0.03 + 0.06 * (1 - cover.slide))
                        y: (record.height - cover.ph * 0.98) / 2
                        width: cover.pw * 0.98; height: cover.ph * 0.98
                        z: -1
                        color: "#efe9dc"
                        radius: 2
                        opacity: 1 - cover.slide * 0.6
                    }
                }
                // ----- cassette: slides out of its case with turning reels -----
                Item {
                    id: tape
                    visible: cover.media === "cassette" && cover.slide > 0.01
                    z: -1
                    width: cover.pw * 0.98; height: width * 0.63
                    x: art.paintedX + (cover.pw - width) / 2 + cover.slide * cover.pw * 0.62
                    y: art.paintedY + cover.ph - height - cover.ph * 0.04
                    readonly property real progress: { player.position; return cover.playing ? app.albumProgress() : 0 }
                    Repeater {
                        model: 2
                        Image {
                            required property int index
                            readonly property real d: tape.height * 0.42
                            width: d; height: d
                            x: tape.width * (index === 0 ? 0.34 : 0.66) - d / 2
                            y: tape.height * 0.5 - d / 2
                            source: tape.visible ? "image://artwork/reel/" + Math.round((index === 0 ? 1 - tape.progress : tape.progress) * 20) * 5 : ""
                            sourceSize: Qt.size(240, 240)
                            asynchronous: true
                            RotationAnimator on rotation {
                                from: 0; to: 360; loops: Animation.Infinite
                                duration: 2600 + index * 300
                                running: cover.spinning && cover.slide > 0.9 && !Theme.reduceMotion
                            }
                        }
                    }
                    Image {
                        anchors.fill: parent
                        source: tape.visible ? "image://artwork/cassette/" + cover.album.albumId + "/" + cover.rev + "/"
                                               + (app.mediaRevision, app.setting("analog.cassette.shell", "smoked")) : ""
                        sourceSize: Qt.size(720, 460)
                        asynchronous: true
                        smooth: true
                    }
                }
                // ----- 8-track: the cartridge slides out of its sleeve; Program moves the head -----
                Item {
                    id: eight
                    visible: cover.media === "eightTrack" && cover.slide > 0.01
                    z: -1
                    width: cover.pw * 0.96; height: width * 0.77
                    x: art.paintedX + (cover.pw - width) / 2 + cover.slide * cover.pw * 0.6
                    y: art.paintedY + (cover.ph - height) / 2
                    readonly property int program: { player.position; return cover.playing ? app.currentProgram() : 0 }
                    Image {
                        anchors.fill: parent
                        source: eight.visible ? "image://artwork/eight/" + cover.album.albumId + "/" + cover.rev + "/" + eight.program : ""
                        sourceSize: Qt.size(720, 555)
                        asynchronous: true
                        smooth: true
                    }
                    // The Program button, on the open end.
                    ToolButton {
                        visible: cover.playing && cover.slide > 0.9
                        x: eight.width * 0.86; y: eight.height * 0.02
                        width: eight.width * 0.13; height: width
                        text: "P" + Math.max(1, eight.program)
                        font.pixelSize: Math.max(9, width * 0.32); font.bold: true
                        palette.buttonText: "#f2ead6"
                        background: Rectangle { radius: width / 2; color: parent.hovered ? "#7a1f14" : "#5a160d"; border.color: "#00000080" }
                        ToolTip.visible: hovered; ToolTip.text: "Program: on to the next quarter of the album"
                        onClicked: app.nextProgram()
                    }
                }
                Image {
                    id: art
                    width: cover.size; height: cover.size
                    source: cover.album.artwork || ""
                    sourceSize: Qt.size(cover.size > 360 ? 720 : 360, cover.size > 360 ? 720 : 360)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    smooth: true
                    readonly property real paintedX: (width - paintedWidth) / 2
                    readonly property real paintedY: (height - paintedHeight) / 2
                    transform: [
                        Rotation { origin.x: cover.size / 2; origin.y: cover.size / 2; axis { x: 0; y: 1; z: 0 } angle: cover.flipAngle },
                        Rotation { origin.x: art.paintedX; origin.y: cover.size / 2; axis { x: 0; y: 1; z: 0 } angle: cover.lidAngle }
                    ]
                    visible: cover.flipAngle < 90 && cover.lidAngle > -90
                    opacity: status === Image.Ready ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: 200 } }
                    Rectangle {
                        x: art.paintedX; y: art.paintedY; width: art.paintedWidth; height: art.paintedHeight
                        color: "black"
                        opacity: (root.darkWall ? 0.40 : 0.22) * cover.shade
                    }
                }
                // The inside of the jewel case lid: the booklet's first page (or a plain
                // page with the title) behind the plastic, seen once the lid passes edge-on.
                Item {
                    visible: cover.lidAngle <= -90
                    x: art.paintedX; y: art.paintedY
                    width: cover.pw; height: cover.ph
                    transform: [
                        Scale { origin.x: cover.pw / 2; xScale: -1 },
                        Rotation { origin.x: 0; origin.y: cover.ph / 2; axis { x: 0; y: 1; z: 0 } angle: cover.lidAngle }
                    ]
                    Rectangle {
                        anchors.fill: parent; radius: 3
                        visible: !(cover.album.bookletCount > 0)
                        gradient: Gradient {
                            GradientStop { position: 0; color: Qt.darker(cover.album.tint || "#2e2e2e", 1.1) }
                            GradientStop { position: 1; color: "#0b0b0b" }
                        }
                        Column {
                            anchors.centerIn: parent
                            width: parent.width * 0.72
                            spacing: cover.size * 0.02
                            Label { width: parent.width; text: cover.album.title || ""; color: Qt.rgba(1, 1, 1, 0.75); font.family: Theme.serif; font.pixelSize: Math.max(7, cover.size * 0.045); font.weight: Font.DemiBold; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; maximumLineCount: 3 }
                            Label { width: parent.width; text: (cover.album.artist || "").toUpperCase(); color: Qt.rgba(1, 1, 1, 0.5); font.pixelSize: Math.max(5, cover.size * 0.026); font.letterSpacing: cover.size * 0.003; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent; radius: 3
                        visible: cover.album.bookletCount > 0
                        color: "#121212"
                        Repeater {   // page edges peeking out under a multi-page booklet
                            model: Math.min(3, Math.max(0, (cover.album.bookletCount || 0) - 1))
                            Rectangle {
                                required property int index
                                x: parent.width * 0.035 - (index + 1) * cover.size * 0.006
                                y: parent.height * 0.035 + (index + 1) * cover.size * 0.006
                                width: parent.width * 0.93; height: parent.height * 0.93
                                color: Qt.rgba(0.92 - index * 0.08, 0.92 - index * 0.08, 0.92 - index * 0.08, 1)
                            }
                        }
                        Image {
                            anchors.centerIn: parent
                            width: parent.width * 0.93; height: parent.height * 0.93
                            source: cover.lidAngle <= -90 && cover.album.bookletCount > 0 ? "image://artwork/booklet/" + cover.album.albumId + "/1/" + cover.rev : ""
                            sourceSize: Qt.size(720, 720)
                            // A spread (much wider than tall) shows its left-most page, the one facing the disc.
                            fillMode: Image.PreserveAspectCrop
                            horizontalAlignment: Image.AlignLeft
                            asynchronous: true
                        }
                        Rectangle {
                            visible: cover.album.bookletCount > 1
                            x: parent.width * 0.05; y: parent.height * 0.05
                            width: pages.implicitWidth + cover.size * 0.04; height: pages.implicitHeight + cover.size * 0.012
                            radius: height / 2; color: Qt.rgba(0, 0, 0, 0.55)
                            Label { id: pages; anchors.centerIn: parent; text: cover.album.bookletCount + " pages"; color: Qt.rgba(1, 1, 1, 0.85); font.pixelSize: Math.max(6, cover.size * 0.028); font.weight: Font.DemiBold }
                        }
                    }
                    Rectangle {   // clear plastic: sheen, hinge ribs and edge
                        anchors.fill: parent; radius: 3
                        border.color: Qt.rgba(1, 1, 1, 0.2)
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.05) }
                            GradientStop { position: 0.5; color: "transparent" }
                            GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0.12) }
                        }
                    }
                    Rectangle { x: parent.width - width; width: cover.size * 0.055; height: parent.height; color: Qt.rgba(1, 1, 1, 0.06) }
                }
                // The back of the sleeve (scanned back, or a printed track list).
                Image {
                    visible: cover.flipAngle >= 90
                    x: art.paintedX; y: art.paintedY
                    width: cover.pw; height: cover.ph
                    source: cover.flipAngle > 1 ? "image://artwork/back/" + cover.album.albumId + "/" + cover.rev : ""
                    sourceSize: Qt.size(720, 720)
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    transform: [
                        Scale { origin.x: cover.pw / 2; xScale: -1 },
                        Rotation { origin.x: cover.pw / 2; origin.y: cover.ph / 2; axis { x: 0; y: 1; z: 0 } angle: cover.flipAngle }
                    ]
                }
                // Cassettes sit in a clear case.
                Rectangle {
                    visible: cover.media === "cassette" && (app.mediaRevision, app.setting("analog.cassette.cased", true)) !== false
                             && app.setting("analog.cassette.cased", true) !== "false"
                    x: art.paintedX - 3; y: art.paintedY - 3
                    width: cover.pw + 6; height: cover.ph + 6
                    radius: 3
                    color: Qt.rgba(1, 1, 1, 0.05)
                    border.color: Qt.rgba(1, 1, 1, 0.35); border.width: 1.5
                    Rectangle { x: 6; width: 2; height: parent.height; color: Qt.rgba(1, 1, 1, 0.22) }
                    Rectangle {
                        anchors.fill: parent; radius: 3
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.0) }
                            GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0.10) }
                            GradientStop { position: 0.62; color: Qt.rgba(1, 1, 1, 0.0) }
                        }
                    }
                }
                Rectangle {   // now playing badge
                    visible: cover.playing
                    anchors.right: art.right; anchors.top: art.top
                    anchors.rightMargin: art.paintedX + cover.size * 0.035
                    anchors.topMargin: art.paintedY + cover.size * 0.035
                    width: bars.width + 14; height: bars.height + 14
                    radius: 6; color: Qt.rgba(0, 0, 0, 0.55)
                    NowPlayingBars {
                        id: bars
                        anchors.centerIn: parent
                        barHeight: Math.max(10, cover.size * 0.035)
                        color: "white"
                        animating: player.playing
                    }
                }
                // Reflection: the bottom 14 % of the cover, mirrored, fading out.
                Item {
                    y: cover.size + 3
                    width: cover.size; height: cover.size * 0.14
                    clip: true
                    visible: root.reflectionStrength > 0
                    opacity: Math.min(1, (1 - cover.shade * 0.5) * (root.darkWall ? 0.22 : 0.16) * root.reflectionStrength)
                    Image {
                        width: cover.size; height: cover.size
                        y: -(cover.size - art.paintedY - art.paintedHeight)
                        source: art.source
                        sourceSize: art.sourceSize
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        transform: Scale { origin.y: cover.size / 2; yScale: -1 }
                    }
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            GradientStop { position: 0; color: "transparent" }
                            GradientStop { position: 1; color: root.wallBottom }
                        }
                    }
                }
                function hit(px, py) {
                    const p = cover.mapFromItem(stage, px, py)
                    return p.x >= art.paintedX && p.x <= art.paintedX + art.paintedWidth && p.y >= art.paintedY && p.y <= art.paintedY + art.paintedHeight
                }
            }
        }

        // Drag, click and wheel handling for the whole stage.
        MouseArea {
            id: input
            anchors.fill: parent
            property real pressX: 0
            property real dragStart: 0
            property bool dragging: false
            property var samples: []
            acceptedButtons: Qt.LeftButton
            onPressed: (mouse) => {
                root.forceActiveFocus()
                pressX = mouse.x
                dragStart = root.position
                dragging = false
                samples = [{ x: mouse.x, t: Date.now() }]
            }
            onPositionChanged: (mouse) => {
                const dx = mouse.x - pressX
                if (!dragging && Math.abs(dx) >= 4 && !(mouse.modifiers & Qt.ShiftModifier)) {
                    dragging = true
                    spring.running = false
                    root.velocity = 0
                }
                if (dragging) {
                    root.position = root.banded(dragStart - dx / root.unit)
                    samples.push({ x: mouse.x, t: Date.now() })
                    if (samples.length > 6) samples.shift()
                }
            }
            onReleased: (mouse) => {
                if (dragging) {
                    const first = samples[0], last = samples[samples.length - 1]
                    const dt = Math.max(1, last.t - first.t) / 1000
                    const v = (last.x - first.x) / dt
                    const predicted = (mouse.x - pressX) + v * 0.25
                    const travel = Math.max(-12, Math.min(12, predicted / root.unit))
                    root.velocity = 0
                    root.snapTo(Math.round(dragStart - travel))
                    dragging = false
                    return
                }
                // Click: topmost cover under the pointer.
                let best = null
                for (let i = 0; i < stage.children.length; ++i) {
                    const c = stage.children[i]
                    if (c.hit && c.hit(mouse.x, mouse.y) && (!best || c.z > best.z)) best = c
                }
                if (!best) return
                const id = best.album.albumId
                if ((mouse.modifiers & Qt.AltModifier) && best.albumIndex === root.index) { root.toggleFlip(id); return }
                if (!(mouse.modifiers & (Qt.ShiftModifier | Qt.ControlModifier))) root.snapTo(best.albumIndex)
                root.albumActivated(id, mouse.modifiers)
            }
            onDoubleClicked: (mouse) => { if (root.count) app.toggleAlbum(root.currentId) }

            // Mouse wheel: one album per notch. Touchpads (pixel deltas) scroll
            // continuously and snap after 0.18 s idle.
            property real accumulated: 0
            property real scrollStart: NaN
            property real scrollDelta: 0
            onWheel: (wheel) => {
                const usePixel = wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0
                if (usePixel) {
                    const delta = Math.abs(wheel.pixelDelta.x) > Math.abs(wheel.pixelDelta.y) ? wheel.pixelDelta.x : wheel.pixelDelta.y
                    if (isNaN(scrollStart)) { scrollStart = root.position; scrollDelta = 0; spring.running = false; root.velocity = 0 }
                    scrollDelta += delta
                    const raw = Math.max(-2, Math.min(root.count + 1, scrollStart - scrollDelta / root.unit))
                    root.position = root.banded(raw)
                    idle.restart()
                } else {
                    const d = Math.abs(wheel.angleDelta.x) > Math.abs(wheel.angleDelta.y) ? wheel.angleDelta.x : wheel.angleDelta.y
                    accumulated += d / 120
                    if (Math.abs(accumulated) >= 0.9) {
                        root.step(accumulated > 0 ? -1 : 1)
                        accumulated = 0
                    }
                }
                wheel.accepted = true
            }
            Timer {
                id: idle
                interval: 180
                onTriggered: { input.scrollStart = NaN; root.snapTo(root.index) }
            }
        }
    }

    // ----- caption -----
    Item {
        id: caption
        anchors.top: stage.bottom
        anchors.topMargin: 4
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 48, 980)
        height: root.captionHeight
        visible: root.count > 0
        readonly property var album: { root.revision; return root.albums.get(root.index) }
        readonly property bool isCurrent: album.albumId === player.currentAlbumId

        GridLayout {
            anchors.fill: parent
            columns: root.compactCaption ? 2 : 1
            columnSpacing: 24
            rowSpacing: 6

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: root.compactCaption ? Qt.AlignVCenter : Qt.AlignHCenter
                spacing: 2
                RowLayout {
                    Layout.alignment: root.compactCaption ? Qt.AlignLeft : Qt.AlignHCenter
                    Layout.maximumWidth: caption.width
                    Layout.fillWidth: false
                    spacing: 8
                    Rectangle {
                        visible: !!caption.album.isDemo
                        radius: 4; color: root.hover
                        implicitWidth: demo.implicitWidth + 10; implicitHeight: demo.implicitHeight + 4
                        Layout.preferredWidth: implicitWidth; Layout.preferredHeight: implicitHeight
                        Layout.alignment: Qt.AlignVCenter
                        Label { id: demo; anchors.centerIn: parent; text: "DEMO"; font.pixelSize: 10; font.bold: true; color: root.secondary }
                    }
                    Label {
                        text: caption.album.title || ""
                        font.family: Theme.serif
                        font.pixelSize: root.compactCaption ? 24 : 26
                        font.weight: Font.DemiBold
                        color: root.fg
                        elide: Text.ElideRight
                        Layout.maximumWidth: caption.width - 60
                        Layout.preferredWidth: implicitWidth
                    }
                }
                Label {
                    Layout.alignment: root.compactCaption ? Qt.AlignLeft : Qt.AlignHCenter
                    text: caption.album.artist || ""
                    font.pixelSize: 15; font.weight: Font.Medium
                    color: root.secondary
                    elide: Text.ElideRight
                    Layout.maximumWidth: caption.width
                }
                Label {
                    Layout.alignment: root.compactCaption ? Qt.AlignLeft : Qt.AlignHCenter
                    text: (caption.album.meta || "") + (caption.album.missingMetadata ? "  ·  Missing album info" : "")
                    font.pixelSize: 12
                    color: root.secondary
                    opacity: 0.85
                }
            }
            RowLayout {
                Layout.alignment: root.compactCaption ? (Qt.AlignRight | Qt.AlignVCenter) : Qt.AlignHCenter
                spacing: 10
                Button {
                    text: caption.isCurrent ? (player.playing ? "Pause" : "Resume") : "Play"
                    highlighted: true
                    onClicked: app.toggleAlbum(caption.album.albumId)
                    background: Rectangle { implicitWidth: 92; implicitHeight: 30; radius: 15; color: parent.down ? Qt.darker(root.accent, 1.2) : root.accent }
                    contentItem: Label { text: parent.text; color: root.onAccent; font.pixelSize: 13; font.weight: Font.DemiBold; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    id: mediaButton
                    readonly property string media: { app.mediaRevision; root.revision; return app.mediaFor(caption.album.albumId) }
                    readonly property bool flippedHere: root.flippedId === caption.album.albumId
                    text: media === "vinyl" ? "Record" : media === "cassette" ? "Cassette" : media === "eightTrack" ? "8-Track" : (root.turnStyle === "jewel" ? (flippedHere ? "Close" : "Open") : flippedHere ? "Front" : "Flip")
                    onClicked: root.toggleFlip(caption.album.albumId)
                    ToolTip.visible: hovered
                    ToolTip.text: media === "cd" ? "Turn the cover over (F). Right-click for options." : "Take it out of its sleeve (F). Right-click for options."
                    background: Rectangle { implicitWidth: 80; implicitHeight: 30; radius: 15; color: parent.hovered || parent.flippedHere ? root.hover : "transparent"; border.color: root.hairline }
                    contentItem: Label { text: parent.text; color: root.fg; font.pixelSize: 13; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: mediaMenu.popup() }
                    Menu {
                        id: mediaMenu
                        Menu {
                            title: "Show This Album As"
                            Repeater {
                                model: [["", "Follow the Toolbar"], ["cd", "Compact Disc"], ["vinyl", "Vinyl LP"], ["cassette", "Cassette"], ["eightTrack", "8-Track Cartridge"], ["auto", "Auto (from Metadata)"]]
                                MenuItem {
                                    required property var modelData
                                    text: modelData[1]; checkable: true
                                    checked: { app.mediaRevision; return app.albumMediaOverride(caption.album.albumId) === modelData[0] }
                                    onTriggered: app.setAlbumMedia(caption.album.albumId, modelData[0])
                                }
                            }
                        }
                        Menu {
                            title: "Turning Covers Over"
                            Repeater {
                                model: [["flip", "Flip, with Discs Sliding Out"], ["spin", "Flip, with a Spinning Disc"], ["back", "Flip to the Back Cover Only"], ["jewel", "Open Like a Jewel Case"]]
                                MenuItem {
                                    required property var modelData
                                    text: modelData[1]; checkable: true
                                    checked: root.turnStyle === modelData[0]
                                    onTriggered: app.setSetting("coverFlip.style", modelData[0])
                                }
                            }
                        }
                    }
                }
                Button {
                    text: "Tracks"
                    onClicked: root.openTracks(caption.album.albumId)
                    background: Rectangle { implicitWidth: 80; implicitHeight: 30; radius: 15; color: parent.hovered ? root.hover : "transparent"; border.color: root.hairline }
                    contentItem: Label { text: parent.text; color: root.fg; font.pixelSize: 13; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                RowLayout {
                    visible: caption.isCurrent
                    spacing: 6
                    NowPlayingBars { barHeight: 11; animating: player.playing }
                    Label { text: player.playing ? "Now Playing" : "Paused"; color: root.accent; font.pixelSize: 12 }
                }
                Label {
                    visible: !caption.isCurrent && player.hasTrack
                    text: "<a href='#'>Playing: " + player.albumTitle + "</a>"
                    textFormat: Text.StyledText
                    linkColor: root.secondary
                    font.pixelSize: 12
                    onLinkActivated: root.reveal(player.currentAlbumId)
                    elide: Text.ElideRight
                    Layout.maximumWidth: 220
                }
            }
        }
    }

    // ----- scrubber -----
    Slider {
        visible: root.showScrubber
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(560, parent.width - 80)
        height: 20
        opacity: 0.55
        from: 0; to: Math.max(1, root.count - 1); stepSize: 1
        value: pressed ? value : root.index
        onMoved: root.snapTo(Math.round(value))
        focusPolicy: Qt.NoFocus
        Accessible.name: "Browse albums"
    }

    Accessible.role: Accessible.Slider
    Accessible.name: "Cover Flow"
    Accessible.description: count ? (caption.album.title + " by " + caption.album.artist + ", album " + (index + 1) + " of " + count) : ""
}
