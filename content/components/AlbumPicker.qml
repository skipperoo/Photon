import QtQuick
import QtQuick.Controls as T
import QtQuick.Layouts
import Main

// Picks a library album for the selection ("Add to album", "Move to album"),
// or makes a new one: open(), then picked(albumId).
T.Popup {
    id: root
    popupType: T.Popup.Item
    parent: T.Overlay.overlay
    modal: true
    focus: true  // closes on Back (Android) and Esc
    width: Math.min(parent ? parent.width - 24 : 400, 440)
    x: parent ? (parent.width - width) / 2 : 0
    // Slides up from the bottom edge, and back down. The slide is animated, not y,
    // which stays bound (the height settles once the albums are listed).
    property real slide: 0
    y: parent ? parent.height - height - 12 - (window.safeBottom || 0) + slide * (height + 12 + (window.safeBottom || 0)) : 0
    enter: Transition {
        NumberAnimation { property: "slide"; from: 1; to: 0; duration: Theme.ms(300); easing.type: Theme.easeMove }
    }
    exit: Transition {
        NumberAnimation { property: "slide"; from: 0; to: 1; duration: Theme.ms(200); easing.type: Easing.InCubic }
    }
    height: Math.min(implicitHeight, parent ? parent.height * 0.7 : 600)
    padding: 12

    property string title: "Add to album"
    property string excludeId: ""  // the album the photos are moved out of
    property var albums: []

    signal picked(string albumId)

    onAboutToShow: albums = AppState.userAlbums().filter(a => a.id !== excludeId)

    background: Rectangle { radius: Theme.radiusLg; color: Theme.surface; border.color: Theme.border }

    contentItem: ColumnLayout {
        spacing: 8
        Text { text: root.title; font: Theme.fontTitle; color: Theme.foreground }
        Text {
            visible: root.albums.length === 0
            Layout.fillWidth: true
            text: "No other albums yet: make one for these photos."
            wrapMode: Text.WordWrap
            font: Theme.fontSmall
            color: Theme.mutedFg
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 6 * 52)
            clip: true
            model: root.albums
            boundsBehavior: Flickable.StopAtBounds
            delegate: T.AbstractButton {
                id: row
                required property var modelData
                width: ListView.view.width
                height: 52
                onClicked: { root.picked(modelData.id); root.close() }
                background: Rectangle { radius: Theme.radius; color: row.pressed || row.hovered ? Theme.highlight : "transparent" }
                contentItem: RowLayout {
                    spacing: 12
                    Rectangle {
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                        radius: Theme.radius
                        color: Theme.secondary
                        clip: true
                        Image {
                            anchors.fill: parent
                            fillMode: Image.PreserveAspectCrop
                            source: row.modelData.cover !== "" ? "image://thumbnail/" + row.modelData.cover : ""
                            asynchronous: true
                            cache: false
                        }
                    }
                    Text { Layout.fillWidth: true; text: row.modelData.name; font: Theme.fontMedium; color: Theme.foreground; elide: Text.ElideRight }
                    Text { text: row.modelData.count; font: Theme.fontSmall; color: Theme.mutedFg }
                }
            }
        }
        PhotonButton {
            Layout.fillWidth: true
            text: "New album"
            variantOutline: true
            icon.source: "qrc:/Main/assets/icons/plus.svg"
            icon.color: Theme.foreground
            onClicked: { root.close(); nameDialog.open() }
        }
    }

    AlbumNameDialog {
        id: nameDialog
        onAccepted: (name) => {
            const id = AppState.createAlbum(name)
            if (id !== "") root.picked(id)
        }
    }
}
