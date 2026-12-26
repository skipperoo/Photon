import QtQuick
import QtQuick.Controls as T
import QtQuick.Layouts
import Main

// Asks for an album name (a new album, or a rename): open(), then accepted(name).
T.Popup {
    id: root
    popupType: T.Popup.Item
    parent: T.Overlay.overlay
    modal: true
    focus: true  // closes on Back (Android) and Esc
    width: Math.min(parent ? parent.width - 32 : 360, 400)
    x: parent ? (parent.width - width) / 2 : 0
    // High on the screen: the keyboard takes the bottom half on phones.
    y: parent ? Math.round(parent.height * 0.18) : 0
    padding: 16

    property string title: "New album"
    property string confirmText: "Create"
    property string initialName: ""

    signal accepted(string name)

    onOpened: {
        nameField.text = initialName
        nameField.selectAll()
        nameField.forceActiveFocus()
    }

    function confirm() {
        if (nameField.text.trim() === "") return
        root.accepted(nameField.text.trim())
        root.close()
    }

    background: Rectangle { radius: Theme.radiusLg; color: Theme.surface; border.color: Theme.border }

    contentItem: ColumnLayout {
        spacing: 12
        Text { text: root.title; font: Theme.fontTitle; color: Theme.foreground }
        PhotonInput {
            id: nameField
            Layout.fillWidth: true
            placeholderText: "Album name"
            onAccepted: root.confirm()
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            PhotonButton { text: "Cancel"; variantOutline: true; onClicked: root.close() }
            PhotonButton { text: root.confirmText; enabled: nameField.text.trim() !== ""; onClicked: root.confirm() }
        }
    }
}
