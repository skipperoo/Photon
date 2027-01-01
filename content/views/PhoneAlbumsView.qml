import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Templates as T
import QtQuick.Dialogs
import Main
import "../components"

// Phones and tablets: the library's home. All photos, the albums people make
// (lists of photos, LibraryAlbums.h), and the import days (one folder per
// day), with import and open a folder. Replaces Welcome in the phone layout
// and on Android / iOS.
Item {
    id: root

    property var days: []
    property var albums: []
    // The library by shot day ({path: "yyyy-MM-dd", count, cover}), newest first.
    property var shotDays: []
    readonly property int photoCount: days.reduce((n, d) => n + d.count, 0)
    function refresh() {
        days = AppState.libraryAlbums()
        albums = AppState.userAlbums()
        if (AppState.libraryByDate) dayScanner.scanCollectionAsync("home-dates", days.map(d => d.path), [], true)
    }

    FileScanner {
        id: dayScanner
        onScanFinished: (key, files) => {
            if (key !== "home-dates") return
            const groups = {}
            for (const f of files) {
                if (f.copyIndex > 0) continue  // counted as Imported counts: files
                const day = Qt.formatDate(f.shot, "yyyy-MM-dd")
                if (!groups[day]) groups[day] = { path: day, count: 0, cover: f.path }
                groups[day].count++
            }
            root.shotDays = Object.keys(groups).sort().reverse().map(k => groups[k])
        }
    }
    Connections {
        target: AppState
        function onLibraryByDateChanged() { root.refresh() }
    }

    Component.onCompleted: refresh()
    Connections {
        target: AppState
        function onCurrentViewChanged() { if (AppState.currentView === AppState.ViewState.Welcome) root.refresh() }
        function onImportFinished() { root.refresh() }
        function onAlbumsChanged() { root.refresh() }
    }

    function openFolder(path) {
        AppState.setCurrentFolder(path)
        AppState.setCurrentView(AppState.ViewState.Library)
    }
    function openCollection(collection) {
        AppState.openCollection(collection)
        AppState.setCurrentView(AppState.ViewState.Library)
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // One row of the home: a cover, a title, a count.
    component CollectionRow: T.AbstractButton {
        id: row
        property string title
        property string cover
        property int count: 0
        property string iconName: ""  // instead of a cover (All photos when empty)
        width: ListView.view ? ListView.view.width : 0
        height: 84
        Component.onCompleted: if (cover !== "") thumbnailProvider.generateThumbnailAsync(cover)
        onCoverChanged: if (cover !== "") thumbnailProvider.generateThumbnailAsync(cover)
        background: Rectangle { color: row.pressed ? Theme.highlight : "transparent" }
        // Long-press as in the photo grid (a TapHandler: the list's flick
        // takes the button's own press and hold).
        TapHandler { onLongPressed: row.pressAndHold() }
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
                    source: row.cover !== "" ? "image://thumbnail/" + row.cover : ""
                    asynchronous: true
                    cache: false
                }
                PhotonIcon {
                    anchors.centerIn: parent
                    visible: row.cover === ""
                    name: row.iconName !== "" ? row.iconName : "folder"
                    size: 24
                    color: Theme.mutedFg
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    text: row.title
                    font: Theme.fontTitle
                    color: Theme.foreground
                    elide: Text.ElideRight
                }
                Text {
                    text: row.count === 1 ? "1 photo" : row.count + " photos"
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                }
            }
            PhotonIcon { name: "chevron-right"; size: 18; color: Theme.mutedFg }
            Item { Layout.preferredWidth: 6 }
        }
    }

    // Two icon tabs in a muted track; the chosen one is a raised chip.
    component ViewTabs: Rectangle {
        implicitHeight: 44
        radius: Theme.radiusLg
        color: Theme.secondary
        Rectangle {
            // The chip slides to the chosen tab.
            x: 4 + (AppState.libraryByDate ? (parent.width - 8) / 2 : 0)
            y: 4
            width: (parent.width - 8) / 2
            height: parent.height - 8
            radius: Theme.radius
            color: Theme.background
            border.color: Theme.border
            Behavior on x { NumberAnimation { duration: Theme.ms(200); easing.type: Theme.easeMove } }
        }
        Row {
            anchors.fill: parent
            anchors.margins: 4
            Repeater {
                model: [{ label: "Imported", icon: "download", byDate: false }, { label: "Date", icon: "calendar", byDate: true }]
                T.AbstractButton {
                    id: tab
                    required property var modelData
                    readonly property bool current: AppState.libraryByDate === modelData.byDate
                    width: parent.width / 2
                    height: parent.height
                    Accessible.name: modelData.byDate ? "By shot date" : "By import day"
                    onClicked: AppState.libraryByDate = modelData.byDate
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: 8
                            PhotonIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: tab.modelData.icon
                                size: 16
                                color: tab.current ? Theme.foreground : Theme.mutedFg
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: tab.modelData.label
                                font: Theme.fontMedium
                                color: tab.current ? Theme.foreground : Theme.mutedFg
                            }
                        }
                    }
                    background: null
                }
            }
        }
    }

    component SectionTitle: RowLayout {
        property alias text: label.text
        Layout.fillWidth: true
        Layout.leftMargin: 16
        Layout.rightMargin: 4
        Layout.topMargin: 12
        Text {
            id: label
            Layout.fillWidth: true
            font: Theme.fontMedium
            color: Theme.mutedFg
        }
    }

    ColumnLayout {
        // Tablets: a readable column in the middle.
        width: Math.min(parent.width, 720)
        height: parent.height
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 64
            Layout.leftMargin: 16
            Layout.rightMargin: 4
            Text {
                Layout.fillWidth: true
                text: "Library"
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
            model: AppState.libraryByDate ? root.shotDays : root.days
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
                        visible: window.mobileLibrary
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.touchTarget
                        text: "Import photos"
                        icon.source: "qrc:/Main/assets/icons/image-plus.svg"
                        icon.color: Theme.primaryFg
                        enabled: window.importTotal === 0
                        onClicked: window.importPhotos("")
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

                // The last folder, when it is not in the library.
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
                    visible: root.days.length === 0
                    Layout.fillWidth: true
                    Layout.rightMargin: 16
                    wrapMode: Text.WordWrap
                    text: window.mobileLibrary
                          ? "No photos yet. Import photos from your phone: Photon copies them into the library, and your originals stay as they are."
                          : "Open a folder of photos to start."
                    font: Theme.fontRegular
                    color: Theme.mutedFg
                }

                // Every photo in the library, whatever its day or albums.
                CollectionRow {
                    visible: root.days.length > 0
                    Layout.fillWidth: true
                    title: "All photos"
                    count: root.photoCount
                    cover: root.days.length > 0 ? root.days[0].cover : ""
                    iconName: "library"
                    onClicked: root.openCollection("library")
                }

                // The albums people make.
                SectionTitle {
                    visible: window.mobileLibrary
                    text: "Albums"
                    PhoneIconButton {
                        iconName: "plus"
                        label: "New album"
                        onClicked: { nameDialog.renameId = ""; nameDialog.open() }
                    }
                }
                Text {
                    visible: window.mobileLibrary && root.albums.length === 0
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    wrapMode: Text.WordWrap
                    text: "Make an album, then import photos straight into it or add them from All photos."
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                }
                Repeater {
                    model: window.mobileLibrary ? root.albums : []
                    CollectionRow {
                        required property var modelData
                        Layout.fillWidth: true
                        title: modelData.name
                        count: modelData.count
                        cover: modelData.cover
                        onClicked: root.openCollection("album:" + modelData.id)
                        onPressAndHold: { albumMenu.album = modelData; albumMenu.open() }
                    }
                }

                // The library by import day or by shot day.
                ViewTabs {
                    visible: root.days.length > 0
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.topMargin: 16
                    Layout.bottomMargin: 4
                }
            }

            delegate: CollectionRow {
                required property var modelData
                title: window.albumTitle(modelData.path)
                count: modelData.count
                cover: modelData.cover
                onClicked: AppState.libraryByDate ? root.openCollection("date:" + modelData.path)
                                                  : root.openFolder(modelData.path)
            }
        }
    }

    // A new album, or a new name for one (renameId).
    AlbumNameDialog {
        id: nameDialog
        property string renameId: ""
        title: renameId === "" ? "New album" : "Rename album"
        confirmText: renameId === "" ? "Create" : "Rename"
        initialName: renameId === "" ? "" : AppState.albumName(renameId)
        onAccepted: (name) => {
            if (renameId !== "") AppState.renameAlbum(renameId, name)
            else AppState.createAlbum(name)
        }
    }

    // Long-press on an album: rename or delete it.
    T.Popup {
        id: albumMenu
        popupType: T.Popup.Item
        parent: T.Overlay.overlay
        modal: true
        focus: true
        property var album: ({})
        width: Math.min(parent.width - 24, 440)
        // A Templates popup has no implicit size: without this its height is 0 and it sits below the screen.
        implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
        x: (parent.width - width) / 2
        y: parent.height - height - 12 - window.safeBottom
        padding: 12
        background: Rectangle { radius: Theme.radiusLg; color: Theme.surface; border.color: Theme.border }
        contentItem: ColumnLayout {
            spacing: 8
            Text { text: albumMenu.album.name || ""; font: Theme.fontTitle; color: Theme.foreground; elide: Text.ElideRight; Layout.fillWidth: true }
            PhotonButton {
                Layout.fillWidth: true
                text: "Rename"
                variantOutline: true
                onClicked: { albumMenu.close(); nameDialog.renameId = albumMenu.album.id; nameDialog.open() }
            }
            PhotonButton {
                Layout.fillWidth: true
                text: "Delete album"
                variantOutline: true
                icon.source: "qrc:/Main/assets/icons/trash.svg"
                icon.color: Theme.foreground
                onClicked: { albumMenu.close(); deleteDialog.album = albumMenu.album; deleteDialog.open() }
            }
        }
    }

    MessageDialog {
        id: deleteDialog
        popupType: T.Popup.Item
        property var album: ({})
        title: "Delete the album " + (album.name || "") + "?"
        text: "Its photos stay in the library, in All photos and in the day they were imported."
        buttons: MessageDialog.Ok | MessageDialog.Cancel
        onButtonClicked: (button, role) => { if (button === MessageDialog.Ok) AppState.deleteAlbum(album.id) }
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
