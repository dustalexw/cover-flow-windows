import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Edit Track Info (track menu). Changes the library, and the file's tags when
// "Also save changes" is ticked (it follows Settings › Editing).
Dialog {
    id: root
    property string trackId
    property var info: ({})
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent.width - 40)
    modal: true
    title: "Edit Track Info"
    standardButtons: Dialog.Save | Dialog.Cancel
    background: Rectangle { color: Theme.panel; radius: 10; border.color: Theme.hairline }

    function start(id) {
        trackId = id
        info = app.trackInfo(id)
        titleField.text = info.title || ""
        artistField.text = info.artist || ""
        numberField.text = info.trackNumber || ""
        discField.text = info.discNumber || ""
        yearField.text = info.year || ""
        genreField.text = info.genre || ""
        saveBox.checked = app.writeEditsToFiles && !!info.canWrite
        open()
        titleField.forceActiveFocus()
        titleField.selectAll()
    }
    onAccepted: app.updateTrackInfo(trackId, titleField.text, artistField.text, numberField.text, discField.text,
                                    yearField.text, genreField.text, saveBox.checked ? 1 : 0)

    GridLayout {
        anchors.fill: parent
        columns: 4
        columnSpacing: 12
        rowSpacing: 10
        Label { text: "Title"; color: Theme.text }
        TextField { id: titleField; Layout.fillWidth: true; Layout.columnSpan: 3; selectByMouse: true }
        Label { text: "Artist"; color: Theme.text }
        TextField { id: artistField; Layout.fillWidth: true; Layout.columnSpan: 3; selectByMouse: true }
        Label { text: "Track"; color: Theme.text }
        TextField { id: numberField; Layout.preferredWidth: 70; selectByMouse: true; validator: IntValidator { bottom: 0; top: 9999 } }
        Label { text: "Disc"; color: Theme.text; Layout.alignment: Qt.AlignRight }
        TextField { id: discField; Layout.preferredWidth: 70; selectByMouse: true; validator: IntValidator { bottom: 0; top: 999 } }
        Label { text: "Year"; color: Theme.text }
        TextField { id: yearField; Layout.preferredWidth: 90; selectByMouse: true; validator: IntValidator { bottom: 0; top: 9999 } }
        Label { text: "Genre"; color: Theme.text; Layout.alignment: Qt.AlignRight }
        TextField { id: genreField; Layout.fillWidth: true; selectByMouse: true }
        CheckBox {
            id: saveBox
            Layout.columnSpan: 4
            enabled: !!root.info.canWrite
            text: "Also save changes to the audio file"
        }
        Label {
            Layout.columnSpan: 4; Layout.fillWidth: true
            text: root.info.path || ""
            color: Theme.secondary; font.pixelSize: 11
            elide: Text.ElideMiddle
        }
    }
}
