import QtQuick
import QtQuick.Controls as T
import QtQuick.Layouts
import Main

// A preset from the community presets site (photon://preset/<id>): what it
// is, and Install into the Community folder.
T.Popup {
    id: root
    popupType: T.Popup.Item
    parent: T.Overlay.overlay
    modal: true
    focus: true  // closes on Back (Android) and Esc
    width: Math.min(parent ? parent.width - 32 : 360, 420)
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    padding: 20

    property string presetName: ""
    property string author: ""
    property string description: ""
    property int settingCount: 0
    property bool installing: false

    function offer(name, by, text, count) {
        presetName = name
        author = by
        description = text
        settingCount = count
        installing = false
        open()
    }

    onClosed: if (!installing) PresetInstaller.dismiss()

    background: Rectangle { radius: Theme.radiusLg; color: Theme.surface; border.color: Theme.border }

    contentItem: ColumnLayout {
        spacing: 10
        Text {
            Layout.fillWidth: true
            text: root.presetName
            font: Theme.fontTitle
            color: Theme.foreground
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            text: "by " + root.author + ", from the Photon presets site"
            font: Theme.fontRegular
            color: Theme.mutedFg
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            visible: root.description !== ""
            text: root.description
            font: Theme.fontRegular
            color: Theme.foreground
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            text: (root.settingCount === 1 ? "Changes 1 setting" : "Changes " + root.settingCount + " settings")
                  + ". It goes in your Community presets folder."
            font: Theme.fontRegular
            color: Theme.mutedFg
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8
            Item { Layout.fillWidth: true }
            PhotonButton { text: "Cancel"; variantOutline: true; onClicked: root.close() }
            PhotonButton {
                text: root.installing ? "Installing" : "Install"
                enabled: !root.installing
                onClicked: {
                    root.installing = true
                    PresetInstaller.install()
                }
            }
        }
    }

    Connections {
        target: PresetInstaller
        function onInstalled() { root.installing = false; root.close() }
        function onFailed() { root.installing = false; root.close() }
    }
}
