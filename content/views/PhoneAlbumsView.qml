import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Templates as T
import Main
import "../components"

// Phone home: the imported albums (one per import day), import and open a
// folder, the last folder, settings. Replaces Welcome in the phone layout.
Item {
    id: root

    property var albums: []
    function refresh() { albums = AppState.libraryAlbums() }

    Component.onCompleted: refresh()
    Connections {
        target: AppState
        function onCurrentViewChanged() { if (AppState.currentView === AppState.ViewState.Welcome) root.refresh() }
        function onImportFinished() { root.refresh() }
    }

    function openFolder(path) {
        AppState.setCurrentFolder(path)
        AppState.setCurrentView(AppState.ViewState.Library)
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 64
            Layout.leftMargin: 16
            Layout.rightMargin: 4
            Text {
                Layout.fillWidth: true
                text: "Albums"
                font.family: Theme.displayFamily
                font.pixelSize: 28
                color: Theme.foreground
            }
            PhoneIconButton {
                iconName: "settings"
                label: "Settings"
                onClicked: AppState.setCurrentView(AppState.ViewState.Settings)
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            bottomMargin: window.safeBottom  // clear of the home indicator
            spacing: 4
            model: root.albums
            boundsBehavior: Flickable.StopAtBounds

            header: ColumnLayout {
                width: list.width
                spacing: 8

                // Import in progress: the new album fills in as photos arrive.
                Rectangle {
                    visible: window.importTotal > 0
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.preferredHeight: 56
                    radius: Theme.radiusLg
                    color: Theme.surface
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 6
                        Text {
                            text: "Importing " + window.importDone + " of " + window.importTotal
                            font: Theme.fontMedium
                            color: Theme.foreground
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            height: 4
                            radius: 2
                            color: Theme.secondary
                            Rectangle {
                                width: parent.width * (window.importTotal > 0 ? window.importDone / window.importTotal : 0)
                                height: parent.height
                                radius: 2
                                color: Theme.accent
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    spacing: 8
                    // Phones copy photos in; elsewhere (remote, a narrow desktop
                    // window) photos are opened where they are.
                    PhotonButton {
                        visible: Qt.platform.os === "android" || Qt.platform.os === "ios"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.touchTarget
                        text: "Import photos"
                        icon.source: "qrc:/Main/assets/icons/image-plus.svg"
                        icon.color: Theme.primaryFg
                        enabled: window.importTotal === 0
                        onClicked: window.importPhotos()
                    }
                    PhotonButton {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.touchTarget
                        text: "Open a folder"
                        variantOutline: true
                        icon.source: "qrc:/Main/assets/icons/folder.svg"
                        icon.color: Theme.foreground
                        onClicked: folderPicker.open()
                    }
                }

                // The last folder, when it is not one of the albums.
                PhotonButton {
                    readonly property string last: AppState.hasLastSession ? AppState.lastSessionFolder : ""
                    visible: last !== "" && !last.startsWith(AppState.libraryFolder())
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.preferredHeight: Theme.touchTarget
                    variantOutline: true
                    text: "Continue in " + last.substring(last.lastIndexOf("/") + 1)
                    onClicked: {
                        const result = AppState.continueSession()
                        if (result.isSet && !result.exists) toaster.show("Cannot find last session folder!", "error")
                    }
                }

                Text {
                    Layout.leftMargin: 16
                    Layout.topMargin: 8
                    visible: root.albums.length === 0
                    Layout.fillWidth: true
                    Layout.rightMargin: 16
                    wrapMode: Text.WordWrap
                    text: Qt.platform.os === "android" || Qt.platform.os === "ios"
                          ? "No albums yet. Import photos from your phone: Photon copies them into an album for the day, and your originals stay as they are."
                          : "Open a folder of photos to start."
                    font: Theme.fontRegular
                    color: Theme.mutedFg
                }
                Item { Layout.preferredHeight: 4 }
            }

            delegate: T.AbstractButton {
                id: album
                required property var modelData
                width: list.width
                height: 84
                onClicked: root.openFolder(modelData.path)
                Component.onCompleted: if (modelData.cover !== "") thumbnailProvider.generateThumbnailAsync(modelData.cover)
                background: Rectangle { color: album.pressed ? Theme.highlight : "transparent" }
                contentItem: RowLayout {
                    spacing: 14
                    Item { Layout.preferredWidth: 2 }
                    Rectangle {
                        Layout.preferredWidth: 72
                        Layout.preferredHeight: 72
                        radius: Theme.radius
                        color: Theme.secondary
                        clip: true
                        Image {
                            anchors.fill: parent
                            fillMode: Image.PreserveAspectCrop
                            source: album.modelData.cover !== "" ? "image://thumbnail/" + album.modelData.cover : ""
                            asynchronous: true
                            cache: false
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: window.albumTitle(album.modelData.path)
                            font: Theme.fontTitle
                            color: Theme.foreground
                            elide: Text.ElideRight
                        }
                        Text {
                            text: album.modelData.count === 1 ? "1 photo" : album.modelData.count + " photos"
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                        }
                    }
                    PhotonIcon { name: "chevron-right"; size: 18; color: Theme.mutedFg }
                    Item { Layout.preferredWidth: 6 }
                }
            }
        }
    }

    // Folders outside the library: our picker (Android returns content://
    // addresses from the system one).
    FolderPicker {
        id: folderPicker
        title: "Open a folder of photos"
        currentFolder: AppState.currentFolder !== "" ? AppState.currentFolder : AppState.libraryFolder()
        onAccepted: root.openFolder(selectedFolder)
    }
}
