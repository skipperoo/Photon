import QtQuick
import QtQuick.Controls as T
import QtQuick.Layouts
import QtQuick.Controls.impl
import QtCore
import Qt.labs.folderlistmodel
import Main

// The folder picker of a remote session (Qt's in-scene FolderDialog cannot
// create folders): browse folders, go up, create one, choose. Same interface
// as FolderDialog: currentFolder in, selectedFolder (a file:// URL) out.
T.Dialog {
    id: root
    popupType: T.Popup.Item
    // In window coordinates (x / y below), wherever it is declared.
    parent: T.Overlay.overlay
    anchors.centerIn: fullScreen ? undefined : T.Overlay.overlay
    modal: true
    closePolicy: T.Popup.CloseOnEscape
    padding: 0
    // Phones (overlay under 640 px): the whole screen.
    readonly property bool fullScreen: T.Overlay.overlay ? T.Overlay.overlay.width < 640 : false
    width: fullScreen ? T.Overlay.overlay.width : Math.min(560, T.Overlay.overlay ? T.Overlay.overlay.width - 40 : 560)
    // Full screen keeps out of the status bar and the home indicator (iOS
    // draws edge to edge; the margins are 0 elsewhere).
    readonly property var safe: T.Overlay.overlay ? T.Overlay.overlay.SafeArea.margins : null
    x: 0
    y: fullScreen && safe ? safe.top : 0
    height: fullScreen ? T.Overlay.overlay.height - (safe ? safe.top + safe.bottom : 0) : Math.min(620, T.Overlay.overlay ? T.Overlay.overlay.height - 60 : 620)

    title: "Select a folder"
    header: null  // the title is drawn in contentItem (styles add their own otherwise)
    property string currentFolder  // a path or a file:// URL
    property url selectedFolder
    // The folder being browsed (file:// URL).
    property url folder

    onAboutToShow: {
        folder = currentFolder === "" ? StandardPaths.writableLocation(StandardPaths.HomeLocation)
                 : currentFolder.startsWith("file:") ? currentFolder : toUrl(currentFolder)
        creating = false
    }

    property bool creating: false

    function localPath(url) {
        return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, ""))
    }
    function toUrl(path) {  // "/home/x" or "C:/x"
        return (path.startsWith("/") ? "file://" : "file:///") + path
    }

    function createFolder() {
        const path = AppState.createFolder(root.folder.toString(), nameInput.text)
        if (path === "") return
        root.creating = false
        root.folder = root.toUrl(path)
    }

    FolderListModel {
        id: folders
        folder: root.folder
        showFiles: false
        showDotAndDotDot: false
        showHidden: false
        sortCaseSensitive: false
    }

    background: Rectangle {
        radius: root.fullScreen ? 0 : Theme.radiusLg
        color: Theme.background
        border.color: Theme.border
        border.width: root.fullScreen ? 0 : 1
    }

    contentItem: ColumnLayout {
        spacing: 0

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.spacingMd
            spacing: Theme.spacingSm

            Text {
                text: root.title
                color: Theme.foreground
                font: Theme.fontLarge
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                PhotonButton {
                    text: "Up"
                    variantOutline: true
                    enabled: folders.parentFolder.toString() !== ""
                    onClicked: root.folder = folders.parentFolder
                }
                Text {
                    Layout.fillWidth: true
                    text: root.localPath(root.folder)
                    color: Theme.mutedFg
                    font: Theme.fontSmall
                    elide: Text.ElideLeft
                }
                PhotonButton {
                    text: "New folder"
                    variantOutline: true
                    visible: !root.creating
                    onClicked: {
                        root.creating = true
                        nameInput.text = ""
                        nameInput.forceActiveFocus()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.creating
                spacing: Theme.spacingSm
                PhotonInput {
                    id: nameInput
                    Layout.fillWidth: true
                    placeholderText: "Folder name"
                    onAccepted: root.createFolder()
                }
                PhotonButton {
                    text: "Create"
                    enabled: nameInput.text.trim() !== ""
                    onClicked: root.createFolder()
                }
                PhotonButton {
                    text: "Cancel"
                    variantGhost: true
                    onClicked: root.creating = false
                }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: folders
            T.ScrollBar.vertical: T.ScrollBar {}

            delegate: T.ItemDelegate {
                id: row
                required property string fileName
                required property url fileUrl
                width: ListView.view.width
                implicitHeight: 40
                onClicked: root.folder = row.fileUrl
                background: Rectangle { color: row.hovered || row.pressed ? Theme.highlight : "transparent" }
                contentItem: RowLayout {
                    spacing: Theme.spacingSm
                    IconImage {
                        source: "qrc:/Main/assets/icons/folder.svg"
                        sourceSize: Qt.size(16, 16)
                        color: Theme.mutedFg
                        Layout.leftMargin: Theme.spacingSm
                    }
                    Text {
                        Layout.fillWidth: true
                        text: row.fileName
                        color: Theme.foreground
                        font: Theme.fontRegular
                        elide: Text.ElideRight
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: list.count === 0
                text: "No folders here"
                color: Theme.mutedFg
                font: Theme.fontSmall
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.spacingMd
            spacing: Theme.spacingSm
            Item { Layout.fillWidth: true }
            PhotonButton {
                text: "Cancel"
                variantOutline: true
                onClicked: root.reject()
            }
            PhotonButton {
                text: "Choose this folder"
                onClicked: {
                    root.selectedFolder = root.folder
                    root.accept()
                }
            }
        }
    }
}
