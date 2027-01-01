import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Templates as T
import QtQuick.Dialogs
import Main
import "../components"

Control {
    id: root
    property real viewTopPadding: 0
    property string menuSourcePath: ""
    readonly property var operatorLabels: window.ratingOperatorLabels
    property int sortProperty: window.sortProperty
    property bool sortAscending: window.sortAscending
    // Phones and tablets import photos: their date is the import date.
    readonly property var sortLabels: ["Name", window.mobileLibrary ? "Imported" : "Date", "Rating", "Shot date"]
    // Phone: a top bar, filter chips, a square grid; long-press starts
    // selecting, and the selection's actions replace the bottom of the screen.
    readonly property bool phone: window.phoneLayout
    property bool selecting: false
    property bool edgeDragging: false  // the iOS back swipe owns the touch: the grid must not take it over
    onPhoneChanged: selecting = false
    Connections {
        target: AppState
        function onCurrentFolderChanged() { root.selecting = false }
        function onCurrentCollectionChanged() { root.selecting = false }
    }

    background: Rectangle {
        color: Theme.background
    }

    // File scanner for finding RAW files in the current folder
    FileScanner {
        id: fileScanner
        onScanFinished: (folder, files) => {
            if (folder !== window.scanKey()) return
            if (root.fullRefreshPending) {
                root.fullRefreshPending = false
                root.applyFiles(files)
            } else {
                root.appendNewFiles(files)
            }
        }
    }
    // A full refresh (filter, sort, edits) asked for since the last scan;
    // otherwise a scan only adds new files (auto-scan).
    property bool fullRefreshPending: false

    // List model to hold the RAW files
    ListModel {
        id: rawFilesModel
    }

    BulkEditDialog {
        id: bulkEditDialog
        onApplyRequested: (settings) => window.applySettingsToSelection(settings)
    }

    PhotoContextMenu {
        id: thumbnailContextMenu
        selectionCount: AppState.selectionCount
        canCopy: AppState.selectionCount == 1
        canPaste: Object.keys(window.copiedSettings).length > 0
        showFilterSection: true
        filterOperator: window.ratingOperator
        filterRating: window.ratingFilter
        operatorLabels: window.ratingOperatorLabels
        onCopyRequested: {
            if (root.menuSourcePath)
                window.openCopySettingsDialogForPath(root.menuSourcePath)
        }
        onPasteRequested: window.pasteCopiedSettingsToSelection()
        onBulkEditRequested: bulkEditDialog.openFor(AppState.selectionCount)
        onRatingRequested: (rating) => AppState.setRatingForSelected(rating)
        onFilterOperatorCycleRequested: window.ratingOperator = (window.ratingOperator + 1) % 5
        onFilterRatingRequested: (rating) => window.ratingFilter = rating
        // Through the window: the photo loaded in Develop takes the change there.
        onRotateRightRequested: window.rotateSelectionRight()
        onRotateLeftRequested: window.rotateSelectionLeft()
        onFlipHorizontalRequested: window.flipSelectionHorizontal()
        onFlipVerticalRequested: window.flipSelectionVertical()
        onCreatePanoramaRequested: panoramaDialog.open()
        onCreateHdrMergeRequested: hdrDialog.open()
        canRemoveCopy: window.selectionHasVirtualCopy()
        onCreateVirtualCopyRequested: window.createVirtualCopiesOfSelection()
        onRemoveVirtualCopyRequested: AppState.removeVirtualCopies(AppState.selectedImages)
        canRemoveFromLibrary: Qt.platform.os === "android" || Qt.platform.os === "ios"
        albumActions: window.mobileLibrary
        albumId: window.currentAlbumId
        onAddToAlbumRequested: { albumPicker.title = "Add to album"; albumPicker.excludeId = ""; albumPicker.open() }
        onMoveToAlbumRequested: { albumPicker.title = "Move to album"; albumPicker.excludeId = window.currentAlbumId; albumPicker.open() }
        onRemoveFromAlbumRequested: {
            AppState.removeFromAlbum(window.currentAlbumId, AppState.selectedImages)
            AppState.clearSelection()
            root.selecting = false
        }
        onRemoveFromLibraryRequested: {
            removeDialog.paths = AppState.selectedImages
            removeDialog.open()
        }
    }

    // Deletes Photon's copies only: the originals stay in Photos / the gallery.
    MessageDialog {
        id: removeDialog
        popupType: T.Popup.Item
        property var paths: []
        title: paths.length === 1 ? "Remove this photo from the library?" : "Remove " + paths.length + " photos from the library?"
        text: (paths.length === 1 ? "Its edits are" : "Their edits are") + " deleted too. The originals stay in your photo library or files."
        buttons: MessageDialog.Ok | MessageDialog.Cancel
        onButtonClicked: (button, role) => {
            if (button !== MessageDialog.Ok) return
            AppState.removeFromLibrary(paths)
            root.selecting = false
            // The day goes with its last photo: back to the albums.
            if (AppState.currentCollection === "" && !AppState.libraryAlbums().some(a => a.path === AppState.currentFolder))
                AppState.setCurrentView(AppState.ViewState.Welcome)
        }
    }

    // Add the selection to an album, or move it out of the open one.
    AlbumPicker {
        id: albumPicker
        onPicked: (albumId) => {
            const paths = AppState.selectedImages
            if (excludeId !== "") AppState.moveToAlbum(excludeId, albumId, paths)
            else AppState.addToAlbum(albumId, paths)
            toaster.show((paths.length === 1 ? "1 photo" : paths.length + " photos") + " in " + AppState.albumName(albumId), "info")
            AppState.clearSelection()
            root.selecting = false
        }
    }

    // Phone: the square of a photo in the grid, in `target`'s coordinates (null when
    // it is not listed). `reveal` scrolls it into view first.
    function thumbRect(path, target, reveal) {
        for (let i = 0; i < rawFilesModel.count; ++i) {
            if (rawFilesModel.get(i).path !== path) continue
            if (reveal) grid.positionViewAtIndex(i, GridView.Contain)
            const cell = grid.itemAtIndex(i)
            return cell ? cell.mapToItem(target, 1, 1, cell.width - 2, cell.height - 2) : null
        }
        return null
    }

    HdrDialog {
        id: hdrDialog
        photoCount: AppState.selectedImages.length
        onMergeRequested: (align, deghost) => HdrMerge.mergeAsync(AppState.selectedImages, align, deghost)
    }

    PanoramaDialog {
        id: panoramaDialog
        photoCount: AppState.selectedImages.length
    }

    // Refresh the file list: the folder is listed off the UI thread (network
    // mounts), applyFiles() runs with the result.
    function refreshFiles() {
        root.fullRefreshPending = true
        window.scanLibrary(fileScanner)
    }

    function passesFilter(file) {
        var r = file.rating || 0;
        switch (window.ratingOperator) {
            case 0: return r === window.ratingFilter;
            case 1: return r > window.ratingFilter;
            case 2: return r >= window.ratingFilter;
            case 3: return r < window.ratingFilter;
            case 4: return r <= window.ratingFilter;
        }
        return true;
    }

    function applyFiles(files) {
        rawFilesModel.clear();
        if (!files) return;

        // Filter
        // The selected operator always applies (default >= 0 shows all).
        var filtered = files.filter(root.passesFilter);

        // Sort (the same order as the filmstrip)
        filtered.sort(window.comparePhotos);

        for (var j = 0; j < filtered.length; j++) {
            var f = filtered[j];
            rawFilesModel.append({
                "path": f.path,
                "name": f.name,
                "size": f.size,
                "modified": f.modified,
                "rating": f.rating || 0,
                "copyIndex": f.copyIndex || 0
            });
            thumbnailProvider.generateThumbnailAsync(f.path);
        }
    }

    // Function to get all file paths in the model
    function getAllPaths() {
        var paths = [];
        for (var i = 0; i < rawFilesModel.count; i++) {
            paths.push(rawFilesModel.get(i).path);
        }
        return paths;
    }

    // Refresh files when signals are received
    Connections {
        target: AppState
        function onCurrentFolderChanged() {
            rawFilesModel.clear();
            refreshFiles();
        }
        function onCurrentCollectionChanged() {
            rawFilesModel.clear();
            refreshFiles();
        }
        // The open album gained or lost photos.
        function onAlbumsChanged() {
            if (window.currentAlbumId !== "") refreshFiles();
        }
        function onRatingUpdated() {
            refreshFiles();
        }
        function onEditsUpdated() {
            refreshFiles();
        }
    }
    Connections {
        target: window
        function onRatingFilterChanged() {
            refreshFiles();
        }
        function onRatingOperatorChanged() {
            refreshFiles();
        }
    }

    onSortPropertyChanged: refreshFiles()
    onSortAscendingChanged: refreshFiles()

    // Auto-scan timer for new files
    Timer {
        id: scanTimer
        interval: AppState.scanIntervalSeconds * 1000
        repeat: true
        running: AppState.currentFolder !== ""
        onTriggered: window.scanLibrary(fileScanner)
    }

    // Auto-scan result: only the files that are new.
    function appendNewFiles(allFiles) {
        var existing = new Set();
        for (var i = 0; i < rawFilesModel.count; i++)
            existing.add(rawFilesModel.get(i).path);
        var newFiles = allFiles.filter(f => !existing.has(f.path));
        for (var j = 0; j < newFiles.length; j++) {
            var f = newFiles[j];
            if (!passesFilter(f)) continue;
            rawFilesModel.append(f);
            thumbnailProvider.generateThumbnailAsync(f.path);
        }
    }

    // Keyboard shortcuts for selection
    Shortcut {
        sequences: ["Ctrl+A"]
        onActivated: AppState.selectAll(root.getAllPaths())
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: root.phone ? 0 : root.viewTopPadding + 20
        anchors.leftMargin: root.phone ? 0 : 20
        anchors.rightMargin: root.phone ? 0 : 20
        anchors.bottomMargin: root.phone ? 0 : 20
        spacing: root.phone ? 0 : 20

        // --- Phone: top bar (album, or the selection) and filter chips ---
        RowLayout {
            visible: root.phone
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            spacing: 0
            PhoneIconButton {
                iconName: root.selecting ? "x" : "chevron-left"
                label: root.selecting ? "Stop selecting" : "Albums"
                onClicked: {
                    if (root.selecting) {
                        root.selecting = false
                        AppState.clearSelection()
                    } else {
                        AppState.setCurrentView(AppState.ViewState.Welcome)
                    }
                }
            }
            // The album's name gives way to the count while selecting.
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 52  // not fillHeight: the row would then fill the view
                Text {
                    width: parent.width
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: root.selecting ? -6 : 0
                    opacity: root.selecting ? 0 : 1
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Theme.ms(160) } }
                    Behavior on anchors.verticalCenterOffset { NumberAnimation { duration: Theme.ms(220); easing.type: Theme.easeMove } }
                    text: window.libraryTitle()
                    font: Theme.fontTitle
                    color: Theme.foreground
                    elide: Text.ElideMiddle
                }
                Text {
                    width: parent.width
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: root.selecting ? 0 : 6
                    opacity: root.selecting ? 1 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Theme.ms(160) } }
                    Behavior on anchors.verticalCenterOffset { NumberAnimation { duration: Theme.ms(220); easing.type: Theme.easeMove } }
                    text: AppState.selectionCount + " selected"
                    font: Theme.fontTitle
                    color: Theme.foreground
                    elide: Text.ElideMiddle
                }
            }
            PhoneIconButton {
                visible: root.selecting
                iconName: "square-check"
                // Again with everything selected: nothing selected.
                readonly property bool all: AppState.selectionCount > 0 && AppState.selectionCount === rawFilesModel.count
                label: all ? "Deselect all" : "Select all"
                highlighted: all
                onClicked: all ? AppState.clearSelection() : AppState.selectAll(root.getAllPaths())
            }
            PhoneIconButton {
                visible: !root.selecting
                iconName: root.sortAscending ? "arrow-up" : "arrow-down"
                label: "Sort: " + root.sortLabels[root.sortProperty]
                highlighted: phoneSortPopup.opened
                onClicked: phoneSortPopup.open()
            }
            PhoneIconButton {
                visible: !root.selecting
                iconName: "share-2"
                label: "Export album"
                enabled: rawFilesModel.count > 0
                onClicked: { AppState.selectAll(root.getAllPaths()); root.selecting = true; exportPopup.open() }
            }
            PhoneIconButton {
                visible: !root.selecting
                iconName: "square-check"
                label: "Select photos"
                onClicked: { AppState.clearSelection(); root.selecting = true }
            }
            PhoneIconButton {
                visible: !root.selecting && (Qt.platform.os === "android" || Qt.platform.os === "ios" || RemoteSession.active)
                iconName: "image-plus"
                label: RemoteSession.active ? "Upload photos" : "Import photos"
                enabled: window.importTotal === 0
                onClicked: RemoteSession.active ? RemoteSession.showUpload() : window.importPhotos()
            }
        }
        ListView {
            // Shuts while selecting (the photos move up with it).
            visible: root.phone && Layout.preferredHeight > 0
            Layout.fillWidth: true
            Layout.preferredHeight: root.selecting ? 0 : 44
            Behavior on Layout.preferredHeight { NumberAnimation { duration: Theme.ms(220); easing.type: Theme.easeMove } }
            clip: true
            orientation: ListView.Horizontal
            spacing: 6
            leftMargin: 12
            rightMargin: 12
            boundsBehavior: Flickable.StopAtBounds
            // Rating filters: at least n stars.
            model: [{ label: "All", rating: 0 }, { label: "\u2605 1+", rating: 1 }, { label: "\u2605 3+", rating: 3 }, { label: "\u2605 5", rating: 5 }]
            delegate: T.AbstractButton {
                required property var modelData
                readonly property bool current: window.ratingFilter === modelData.rating
                                                && (modelData.rating === 0 || window.ratingOperator === 2)
                y: 4
                height: 34
                width: chipText.implicitWidth + 28
                onClicked: {
                    window.ratingOperator = 2
                    window.ratingFilter = modelData.rating
                }
                background: Rectangle { radius: height / 2; color: parent.current ? Theme.foreground : Theme.secondary }
                contentItem: Text {
                    id: chipText
                    text: parent.modelData.label
                    font: Theme.fontSmall
                    color: parent.current ? Theme.background : Theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        // --- Top Bar ---
        RowLayout {
            visible: !root.phone
            Layout.fillWidth: true
            spacing: window.compactLayout ? 8 : 16

            // Phones: the top bar already says where we are; the row needs the width.
            Text {
                visible: !window.compactLayout
                // Tablets: which collection, album or day is listed.
                text: window.mobileLibrary ? window.libraryTitle() : "Library"
                font: Theme.fontLarge
                color: Theme.foreground
            }

            // Edited previews being rendered in the background (thumbnails
            // switch to them as they land).
            ColumnLayout {
                visible: PreviewManager.isProcessing
                Layout.preferredWidth: 200
                Layout.minimumWidth: 80
                spacing: 4
                Text {
                    Layout.fillWidth: true
                    text: PreviewManager.total > 0
                          ? "Rendering previews " + PreviewManager.done + " / " + PreviewManager.total
                          : "Listing photos\u2026"
                    color: Theme.mutedFg
                    font: Theme.fontSmall
                    elide: Text.ElideRight
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 3
                    radius: 1.5
                    color: Theme.secondary
                    Rectangle {
                        width: parent.width * PreviewManager.progress
                        height: parent.height
                        radius: parent.radius
                        color: Theme.accent
                    }
                }
            }

            Item { Layout.fillWidth: true } // Spacer

            // Photos per row (Ctrl + mouse wheel over the grid too); hidden when
            // at most two fit (phones).
            RowLayout {
                visible: grid.maxColumns > 2
                spacing: 8
                Image {
                    source: "qrc:/Main/assets/icons/layout-grid.svg"
                    sourceSize.width: 16
                    sourceSize.height: 16
                    layer.enabled: true
                    layer.effect: ShaderEffect {
                        property color color: Theme.mutedFg
                        fragmentShader: "qrc:/Main/shaders/ColorMask.frag.qsb"
                    }
                }
                PhotonSlider {
                    id: columnsSlider
                    Layout.preferredWidth: 140
                    from: 1
                    to: Math.max(2, grid.maxColumns)
                    stepSize: 1
                    snapMode: Slider.SnapAlways
                    showNeutralTick: false
                    onMoved: AppState.libraryColumns = Math.round(value)
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: "Photos per row (Ctrl + mouse wheel)"
                }
                // Follows Ctrl+wheel and the saved setting, except while dragged.
                Binding {
                    target: columnsSlider
                    property: "value"
                    value: grid.columns
                    when: !columnsSlider.pressed
                }
            }

            // Android: add photos to the library (copied into an album).
            PhotonButton {
                visible: Qt.platform.os === "android" || Qt.platform.os === "ios"
                enabled: window.importTotal === 0
                display: AbstractButton.IconOnly
                icon.source: "qrc:/Main/assets/icons/image-plus.svg"
                icon.color: Theme.foreground
                variantOutline: true
                ToolTip.visible: hovered
                ToolTip.text: "Import photos"
                onClicked: window.importPhotos()
            }

            // Filter Control
            PhotonButton {
                id: filterButton
                text: (window.compactLayout ? "" : "Filter: ") + (window.ratingFilter === 0 ? "All" : root.operatorLabels[window.ratingOperator] + " " + window.ratingFilter)
                icon.source: window.ratingFilter > 0 ? "qrc:/Main/assets/icons/star-filled.svg"
                             : window.compactLayout ? "qrc:/Main/assets/icons/filter.svg" : ""
                icon.color: window.ratingFilter > 0 ? Theme.ratingStar : Theme.foreground
                variantOutline: true
                onClicked: filterPopup.open()
                
                Popup {
                    id: filterPopup
                    y: filterButton.height + 5
                    x: filterButton.width - width
                    // Follows the rating row (the "None" button is wider than the stars).
                    width: Math.max(330, implicitWidth)
                    padding: 12
                    background: Rectangle {
                        color: Theme.secondary
                        border.color: Theme.border
                        radius: Theme.radius
                    }
                    
                    ColumnLayout {
                        width: parent.width
                        spacing: 10
                        
                        Text { text: "Rating Filter"; color: Theme.foreground; font: Theme.fontMedium }
                        
                        RowLayout {
                            spacing: 8
                            
                            PhotonButton {
                                text: root.operatorLabels[window.ratingOperator]
                                Layout.preferredWidth: 40
                                Layout.preferredHeight: 40
                                variantOutline: true
                                onClicked: {
                                    window.ratingOperator = (window.ratingOperator + 1) % 5
                                    root.refreshFiles()
                                }
                            }

                            RowLayout {
                                spacing: 2
                                Repeater {
                                    model: 6
                                    PhotonButton {
                                        text: index === 0 ? "None" : ""
                                        icon.source: index === 0 ? "" : "qrc:/Main/assets/icons/star-filled.svg"
                                        icon.color: variantOutline ? Theme.foreground : Theme.primaryFg
                                        display: index === 0 ? AbstractButton.TextOnly : AbstractButton.IconOnly
                                        // "None" needs more than a 40 px square.
                                        Layout.preferredWidth: index === 0 ? Math.max(40, implicitContentWidth + leftPadding + rightPadding) : 40
                                        Layout.preferredHeight: 40
                                        variantOutline: (index === 0 && window.ratingFilter > 0) || window.ratingFilter < index
                                        onClicked: {
                                            window.ratingFilter = index
                                            root.refreshFiles()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            
            Item { width: 8; visible: !window.compactLayout }

            // Sort dropdown
            PhotonButton {
                id: sortButton
                text: (window.compactLayout ? "" : "Sort: ") + root.sortLabels[root.sortProperty]
                icon.source: "qrc:/Main/assets/icons/" + (root.sortAscending ? "arrow-up" : "arrow-down") + ".svg"
                icon.color: Theme.foreground
                variantOutline: true
                onClicked: sortPopup.open()

                Popup {
                    id: sortPopup
                    y: sortButton.height + 5
                    x: sortButton.width - width
                    width: 300
                    padding: 12
                    background: Rectangle {
                        color: Theme.secondary
                        border.color: Theme.border
                        radius: Theme.radius
                    }

                    ColumnLayout {
                        width: parent.width
                        spacing: 8

                        Text { text: "Sort By"; font: Theme.fontSmall; color: Theme.mutedFg }

                        GridLayout {
                            columns: 2
                            rowSpacing: 4
                            columnSpacing: 4
                            Repeater {
                                model: root.sortLabels
                                PhotonButton {
                                    text: modelData
                                    variantOutline: root.sortProperty !== index
                                    Layout.fillWidth: true
                                    onClicked: AppState.librarySort = index
                                }
                            }
                        }

                        Text { text: "Direction"; font: Theme.fontSmall; color: Theme.mutedFg }

                        RowLayout {
                            spacing: 4
                            PhotonButton {
                                text: "Ascending"
                                icon.source: "qrc:/Main/assets/icons/arrow-up.svg"
                                icon.color: variantOutline ? Theme.foreground : Theme.primaryFg
                                variantOutline: !root.sortAscending
                                Layout.fillWidth: true
                                onClicked: AppState.librarySortAscending = true
                            }
                            PhotonButton {
                                text: "Descending"
                                icon.source: "qrc:/Main/assets/icons/arrow-down.svg"
                                icon.color: variantOutline ? Theme.foreground : Theme.primaryFg
                                variantOutline: root.sortAscending
                                Layout.fillWidth: true
                                onClicked: AppState.librarySortAscending = false
                            }
                        }
                    }
                }
            }
        }

        // --- Central Grid ---
        GridView {
            id: grid
            width: parent.width
            Layout.fillHeight: true
            Layout.preferredWidth: columns * cellWidth
            Layout.alignment: Qt.AlignHCenter
            // Photos per row: the setting, or as many 440 px cells as fit. Cells
            // keep the 440:400 proportions. Sized from the parent's width (the
            // grid's own width follows preferredWidth).
            // At most as many as leave cells 150 px wide (below 240 px the cards
            // put the name over the photo); phones start at two per row.
            readonly property int maxColumns: Math.max(1, Math.min(10, Math.floor(parent.width / 150)))
            // Phones 3 per row, tablets as many ~180 px squares as fit.
            readonly property int columns: root.phone ? Math.max(3, Math.floor(parent.width / 180)) : AppState.libraryColumns > 0
                                           ? Math.min(AppState.libraryColumns, maxColumns)
                                           : (parent.width < 600 ? 2 : Math.max(1, Math.floor(parent.width / 440)))
            cellWidth: Math.max(1, Math.floor(parent.width / columns))
            cellHeight: root.phone ? cellWidth : Math.round(cellWidth * 400 / 440)
            clip: true
            // Phones: the last row scrolls clear of the home indicator.
            bottomMargin: root.phone && !root.selecting ? window.safeBottom : 0

            // Nothing to show: say why, and how to add photos.
            ColumnLayout {
                parent: grid
                anchors.centerIn: parent
                width: Math.min(360, grid.width - 40)
                visible: grid.count === 0 && !PreviewManager.isProcessing
                spacing: Theme.spacingMd
                Text {
                    Layout.fillWidth: true
                    text: AppState.currentFolder === "" ? "No folder open"
                          : window.currentAlbumId !== "" ? "No photos in this album"
                          : AppState.currentCollection !== "" ? "No photos yet" : "No photos in this folder"
                    font: Theme.fontLarge
                    color: Theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                Text {
                    Layout.fillWidth: true
                    text: window.currentAlbumId !== "" ? "Import photos into this album, or add them from All photos with Add to album."
                          : (Qt.platform.os === "android" || Qt.platform.os === "ios") ? "Import photos from your phone, or open an album from Home."
                                                       : "Open a folder from Home."
                    font: Theme.fontRegular
                    color: Theme.mutedFg
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                PhotonButton {
                    visible: Qt.platform.os === "android" || Qt.platform.os === "ios"
                    Layout.alignment: Qt.AlignHCenter
                    text: "Import Photos"
                    icon.source: "qrc:/Main/assets/icons/image-plus.svg"
                    icon.color: Theme.primaryFg
                    enabled: window.importTotal === 0
                    onClicked: window.importPhotos()
                }
            }

            // Ctrl + wheel: up for bigger photos (fewer per row), down for more.
            WheelHandler {
                target: null
                // Touchpads too (WheelHandler takes only mouse wheels by default).
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                acceptedModifiers: Qt.ControlModifier
                property real accumulated: 0
                onWheel: (event) => {
                    accumulated += event.angleDelta.y
                    while (accumulated >= 120) {
                        accumulated -= 120
                        AppState.libraryColumns = Math.max(1, grid.columns - 1)
                    }
                    while (accumulated <= -120) {
                        accumulated += 120
                        AppState.libraryColumns = Math.min(grid.maxColumns, grid.columns + 1)
                    }
                }
            }
            // ScrollBar.vertical: PhotonScrollBar {}

            // Phone, selecting: swipe sideways from a photo to give every photo
            // passed (in grid order) the opposite of the first one's state, as
            // in iOS Photos; back over a photo restores it, the edges scroll.
            // Vertical swipes still scroll (only the x axis starts the drag).
            // A hold on a photo enters select mode and picks it: dragging on from
            // there picks more (the handler is on outside select mode for this).
            DragHandler {
                id: swipeSelect
                enabled: root.phone
                target: null
                yAxis.enabled: false
                property int anchorIndex: -1
                property bool selectTo: true
                property var before: []
                property string heldPath: ""  // picked by the hold that started this press
                // The finger in the grid's viewport.
                readonly property point viewPos: grid.mapFromItem(null, centroid.scenePosition.x, centroid.scenePosition.y)
                function update() {
                    if (anchorIndex < 0) return
                    const p = grid.contentItem.mapFromItem(null, centroid.scenePosition.x, centroid.scenePosition.y)
                    const index = grid.indexAt(Math.max(0, Math.min(p.x, grid.width - 1)), p.y)
                    if (index < 0) return
                    const lo = Math.min(anchorIndex, index), hi = Math.max(anchorIndex, index)
                    const chosen = new Set(before)
                    for (let i = lo; i <= hi; ++i) {
                        const path = rawFilesModel.get(i).path
                        if (selectTo) chosen.add(path)
                        else chosen.delete(path)
                    }
                    if (chosen.size !== AppState.selectionCount
                            || Array.from(chosen).some(path => !AppState.isSelected(path)))
                        AppState.selectAll(Array.from(chosen))
                }
                onActiveChanged: {
                    if (active) {
                        if (!root.selecting) return
                        const p = grid.contentItem.mapFromItem(null, centroid.scenePressPosition.x, centroid.scenePressPosition.y)
                        anchorIndex = grid.indexAt(p.x, p.y)
                        if (anchorIndex < 0) return
                        before = AppState.selectedImages.slice()
                        const path = rawFilesModel.get(anchorIndex).path
                        selectTo = path === heldPath || !AppState.isSelected(path)
                        update()
                    } else {
                        const used = anchorIndex >= 0
                        anchorIndex = -1
                        before = []
                        heldPath = ""
                        if (used && AppState.selectionCount === 0) root.selecting = false
                    }
                }
                onCentroidChanged: if (active) update()
            }
            interactive: !swipeSelect.active && !root.edgeDragging
            // Swiping near the top or bottom edge scrolls, faster closer to it.
            Timer {
                interval: 16
                repeat: true
                running: swipeSelect.active && swipeSelect.anchorIndex >= 0
                         && (swipeSelect.viewPos.y < 72 || swipeSelect.viewPos.y > grid.height - 72)
                onTriggered: {
                    const y = swipeSelect.viewPos.y
                    const step = y < 72 ? -(72 - Math.max(0, y)) / 4 : (Math.min(grid.height, y) - grid.height + 72) / 4
                    const top = grid.originY - grid.topMargin
                    const bottom = Math.max(top, grid.originY + grid.contentHeight + grid.bottomMargin - grid.height)
                    grid.contentY = Math.max(top, Math.min(bottom, grid.contentY + step))
                    swipeSelect.update()
                }
            }

            model: rawFilesModel

            delegate: Item {
                width: grid.cellWidth; height: grid.cellHeight
                property bool isSelected: AppState.selectedImages.indexOf(model.path) !== -1
                // Small cells: the name over the photo instead of below it.
                readonly property bool compactCard: grid.cellWidth < 240
                property int itemRating: (model && typeof model.rating !== 'undefined') ? model.rating : 0
                // Reloads the thumbnail when its edited preview is rendered again.
                property int thumbRevision: 0
                Connections {
                    target: thumbnailProvider
                    function onThumbnailChanged(path) { if (model && path === model.path) thumbRevision++ }
                }

                // Phone: the photo alone, cropped square; stars and the selection mark on it.
                Item {
                    visible: root.phone
                    anchors.fill: parent
                    anchors.margins: 1
                    // A picked photo steps back a little.
                    scale: root.selecting && isSelected ? 0.92 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.ms(160); easing.type: Theme.easeMove } }
                    Rectangle { anchors.fill: parent; color: Theme.secondary }
                    Image {
                        id: phoneThumb
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectCrop
                        source: root.phone && model && model.path ? "image://thumbnail/" + model.path + "?rev=" + thumbRevision : ""
                        asynchronous: true
                        retainWhileLoading: true
                        cache: false
                        opacity: isSelected ? 0.7 : 1
                    }
                    Rectangle {
                        visible: itemRating > 0
                        anchors.left: parent.left
                        anchors.bottom: parent.bottom
                        anchors.margins: 4
                        width: ratingText.implicitWidth + 10
                        height: 18
                        radius: 9
                        color: Qt.rgba(0, 0, 0, 0.55)
                        Text {
                            id: ratingText
                            anchors.centerIn: parent
                            text: "\u2605 " + itemRating
                            font.pixelSize: 11
                            color: Theme.ratingStar
                        }
                    }
                    Rectangle {
                        // Pops in when selecting starts, one photo after another down the screen.
                        id: pickMark
                        readonly property int order: Math.max(0, Math.min(12, index - grid.indexAt(1, grid.contentY + 1)))
                        visible: opacity > 0
                        opacity: root.selecting ? 1 : 0
                        scale: root.selecting ? 1 : 0.4
                        Behavior on opacity {
                            SequentialAnimation {
                                PauseAnimation { duration: root.selecting ? Theme.ms(18 * pickMark.order) : 0 }
                                NumberAnimation { duration: Theme.ms(140) }
                            }
                        }
                        Behavior on scale {
                            SequentialAnimation {
                                PauseAnimation { duration: root.selecting ? Theme.ms(18 * pickMark.order) : 0 }
                                NumberAnimation { duration: Theme.ms(220); easing.type: Easing.OutBack }
                            }
                        }
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 6
                        width: 22; height: 22; radius: 11
                        color: isSelected ? Theme.accent : Qt.rgba(0, 0, 0, 0.35)
                        border.color: "white"
                        border.width: 1.5
                        PhotonIcon {
                            visible: isSelected
                            anchors.centerIn: parent
                            name: "check"
                            size: 14
                            color: "white"
                        }
                    }
                    TapHandler {
                        onTapped: {
                            if (!model || !model.path) return
                            if (root.selecting) {
                                AppState.toggleSelection(model.path)
                                if (AppState.selectionCount === 0) root.selecting = false
                            } else {
                                AppState.clearSelection()
                                AppState.toggleSelection(model.path)
                                AppState.setCurrentImage(model.path)
                                AppState.setCurrentView(AppState.ViewState.Develop)
                            }
                        }
                        onLongPressed: {
                            if (!model || !model.path) return
                            if (!root.selecting) {
                                AppState.clearSelection()
                                root.selecting = true
                            }
                            if (!isSelected) AppState.toggleSelection(model.path)
                            swipeSelect.heldPath = model.path
                        }
                        // A hold released without a drag: the next swipe starts afresh.
                        onPressedChanged: if (!pressed) Qt.callLater(() => { if (!swipeSelect.active) swipeSelect.heldPath = "" })
                    }
                }

                Card {
                    visible: !root.phone
                    anchors.fill: parent
                    anchors.margins: compactCard ? 4 : 10
                    border.color: isSelected ? Theme.accent : Theme.border
                    border.width: isSelected ? 2 : 1
                    
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 0 // Overriding Card default margins
                        spacing: 0

                        // Thumbnail placeholder
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: Theme.secondary
                            radius: Theme.radius
                            clip: true
                            
                            Image {
                                id: thumbImage
                                anchors.fill: parent
                                anchors.margins: isSelected ? 2 : 4
                                fillMode: Image.PreserveAspectFit
                                source: (model && model.path) ? "image://thumbnail/" + model.path + "?rev=" + thumbRevision : ""
                                asynchronous: true
                                retainWhileLoading: true
                                // The provider caches in memory; QML's own cache would keep a stale
                                // thumbnail for "?rev=0" when the delegate is recreated.
                                cache: false
                                visible: status === Image.Ready || (status === Image.Loading && thumbRevision > 0)
                                
                                // Fallback icon when no thumbnail is available
                                Text {
                                    anchors.centerIn: parent
                                    text: "RAW"
                                    color: Theme.mutedFg
                                    font: Theme.fontSmall
                                    visible: thumbImage.status !== Image.Ready
                                }
                            }

                            // Selection overlay
                            Rectangle {
                                anchors.fill: parent
                                color: Theme.accent
                                opacity: 0.1
                                visible: isSelected
                            }

                            // Small cards: the file name over the bottom of the photo.
                            Rectangle {
                                visible: compactCard
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 24
                                color: Theme.background
                                opacity: 0.8
                                radius: Theme.radius
                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    verticalAlignment: Text.AlignVCenter
                                    text: (model && model.path) ? AppState.photoName(model.path) : ""
                                    color: Theme.foreground
                                    font: Theme.fontSmall
                                    elide: Text.ElideMiddle
                                }
                            }
                        }

                        // Info
                        ColumnLayout {
                            visible: !compactCard
                            Layout.fillWidth: true
                            Layout.preferredHeight: 50
                            Layout.leftMargin: 8
                            Layout.rightMargin: 8
                            Layout.bottomMargin: 8
                            Layout.topMargin: 4
                            spacing: 2

                            Text {
                                text: model ? model.name : ""
                                font: Theme.fontSmall
                                color: isSelected ? Theme.foreground : Theme.mutedFg
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            RowLayout {
                                Text {
                                    text: model ? (model.size / (1024 * 1024)).toFixed(1) + " MB" : ""
                                    font: Theme.fontSmall
                                    color: Theme.mutedFg
                                    Layout.fillWidth: true
                                }
                                // Rating display
                                Row {
                                    spacing: 1
                                    Repeater {
                                        model: 5
                                        PhotonIcon {
                                            name: "star-filled"
                                            size: 10
                                            color: index < itemRating ? Theme.ratingStar : Theme.border
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                MouseArea {
                    enabled: !root.phone
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onDoubleClicked: (mouse) => {
                        if (!model || !model.path) return;
                        if (mouse.button === Qt.LeftButton) {
                            AppState.setCurrentImage(model.path)
                            AppState.setCurrentView(AppState.ViewState.Develop)
                        }
                    }
                    onClicked: (mouse) => {
                        if (!model || !model.path) return;
                        if (mouse.button === Qt.LeftButton) {
                            if (mouse.modifiers & Qt.ControlModifier) {
                                AppState.toggleSelection(model.path)
                            } else if (mouse.modifiers & Qt.ShiftModifier) {
                                AppState.selectRange(model.path, root.getAllPaths())
                            } else {
                                AppState.clearSelection()
                                AppState.toggleSelection(model.path)
                                AppState.setCurrentImage(model.path)
                            }
                        } else if (mouse.button === Qt.RightButton) {
                            if (!isSelected) {
                                AppState.clearSelection()
                                AppState.toggleSelection(model.path)
                                AppState.setCurrentImage(model.path)
                            }
                            root.menuSourcePath = model.path
                            var p = mapToItem(null, mouse.x, mouse.y)
                            thumbnailContextMenu.openAt(p.x, p.y)
                        }
                    }
                }
            }
        }

        // --- Phone: the selection's actions ---
        Rectangle {
            // Slides up from the bottom edge while selecting.
            visible: root.phone && Layout.preferredHeight > 0
            Layout.fillWidth: true
            Layout.preferredHeight: root.selecting ? 60 + window.barInset : 0
            Behavior on Layout.preferredHeight { NumberAnimation { duration: Theme.ms(260); easing.type: Theme.easeMove } }
            clip: true
            color: Theme.background
            Rectangle { width: parent.width; height: 1; color: Theme.border }
            // Its full height from the start: the bar is revealed, not squeezed.
            RowLayout {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: 2
                height: 58
                spacing: 0
                PhoneIconButton {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    showLabel: true; iconName: "star"; label: "Rate"
                    enabled: AppState.selectionCount > 0
                    highlighted: ratePopup.opened
                    onClicked: ratePopup.open()
                }
                PhoneIconButton {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    showLabel: true; iconName: "copy"; label: "Copy edits"
                    enabled: AppState.selectionCount === 1
                    onClicked: window.openCopySettingsDialogForPath(AppState.selectedImages[0])
                }
                PhoneIconButton {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    showLabel: true; iconName: "clipboard-paste"; label: "Paste"
                    enabled: AppState.selectionCount > 0 && Object.keys(window.copiedSettings).length > 0
                    onClicked: window.pasteCopiedSettingsToSelection()
                }
                PhoneIconButton {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    showLabel: true; iconName: "layers"; label: "Merge"
                    enabled: AppState.selectionCount > 1
                    highlighted: mergePopup.opened
                    onClicked: mergePopup.open()
                }
                PhoneIconButton {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    showLabel: true; iconName: "share-2"; label: "Export"
                    enabled: AppState.selectionCount > 0
                    onClicked: exportPopup.open()
                }
                PhoneIconButton {
                    id: moreButton
                    Layout.fillWidth: true; Layout.fillHeight: true
                    showLabel: true; iconName: "ellipsis"; label: "More"
                    enabled: AppState.selectionCount > 0
                    onClicked: {
                        root.menuSourcePath = AppState.selectedImages[0]
                        moreSheet.open()
                    }
                }
            }
        }
    }

    // Phone: the Library order.
    Popup {
        id: phoneSortPopup
        popupType: Popup.Item
        transformOrigin: Popup.Top
        enter: PopupEnter {}
        exit: PopupExit {}
        focus: true  // closes on Back (Android) and Esc
        x: 12
        y: 56
        width: root.width - 24
        padding: 12
        background: Rectangle { radius: Theme.radiusLg; color: Theme.surface; border.color: Theme.border }
        contentItem: ColumnLayout {
            spacing: 4
            Text { text: "Sort by"; font: Theme.fontSmall; color: Theme.mutedFg }
            Repeater {
                model: root.sortLabels
                T.AbstractButton {
                    id: sortRow
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    implicitHeight: Theme.touchTarget
                    readonly property bool current: root.sortProperty === index
                    // The current order again flips its direction.
                    onClicked: {
                        if (current) AppState.librarySortAscending = !AppState.librarySortAscending
                        else AppState.librarySort = index
                    }
                    background: Rectangle { radius: Theme.radius; color: sortRow.pressed ? Theme.highlight : "transparent" }
                    contentItem: RowLayout {
                        spacing: 8
                        Text { Layout.fillWidth: true; leftPadding: 8; text: sortRow.modelData; font: Theme.fontMedium; color: Theme.foreground }
                        PhotonIcon {
                            visible: sortRow.current
                            name: root.sortAscending ? "arrow-up" : "arrow-down"
                            size: 18
                            color: Theme.foreground
                        }
                        Item { Layout.preferredWidth: 6 }
                    }
                }
            }
        }
    }

    // Phone sheets for the selection: stars, merge, export.
    Popup {
        id: ratePopup
        popupType: Popup.Item
        transformOrigin: Popup.Bottom
        enter: PopupEnter {}
        exit: PopupExit {}
        focus: true  // closes on Back (Android) and Esc
        x: 12
        y: root.height - height - 72 - window.barInset  // above the bar, which grows by the inset
        width: root.width - 24
        height: 56
        padding: 4
        background: Rectangle { radius: Theme.radiusLg; color: Theme.surface; border.color: Theme.border }
        FontMetrics { id: digitFont; font: Theme.fontValue }
        TextMetrics { id: digitInk; font: Theme.fontValue; text: "5" }
        contentItem: RowLayout {
            spacing: 0
            Repeater {
                model: 6
                T.AbstractButton {
                    required property int index
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Accessible.name: index === 0 ? "No rating" : index + " stars"
                    onClicked: {
                        AppState.setRatingForSelected(index)
                        ratePopup.close()
                    }
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: 4
                            // The digit's ink centred on the star, not its line box
                            // (the font's ascent and descent differ per platform).
                            Item {
                                visible: index > 0
                                width: digit.implicitWidth
                                height: 18
                                anchors.verticalCenter: parent.verticalCenter
                                Text {
                                    id: digit
                                    text: index
                                    font: Theme.fontValue
                                    color: Theme.foreground
                                    y: parent.height / 2 - (digitFont.ascent + digitInk.tightBoundingRect.y + digitInk.tightBoundingRect.height / 2)
                                }
                            }
                            PhotonIcon {
                                name: index === 0 ? "x" : "star-filled"
                                size: 18
                                color: index === 0 ? Theme.mutedFg : Theme.ratingStar
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                    background: Rectangle { radius: Theme.radius; color: parent.pressed ? Theme.highlight : "transparent" }
                }
            }
        }
    }
    // Phone: what the bottom bar has no room for, as a sheet. Grouped by what
    // it changes; the one destructive action last, apart.
    component SheetRow: T.AbstractButton {
        id: sheetRow
        property string iconName
        property bool destructive: false
        Layout.fillWidth: true
        implicitHeight: 48
        leftPadding: 14
        rightPadding: 14
        onClicked: moreSheet.close()
        background: Rectangle { color: sheetRow.pressed ? Theme.highlight : "transparent" }
        contentItem: RowLayout {
            spacing: 12
            opacity: sheetRow.enabled ? 1 : 0.4
            PhotonIcon {
                name: sheetRow.iconName
                size: 18
                color: sheetRow.destructive ? Theme.destructive : Theme.foreground
            }
            Text {
                Layout.fillWidth: true
                text: sheetRow.text
                font: Theme.fontRegular
                color: sheetRow.destructive ? Theme.destructive : Theme.foreground
                elide: Text.ElideRight
            }
        }
    }
    component SheetGroup: Rectangle {
        default property alias rows: groupColumn.data
        Layout.fillWidth: true
        implicitHeight: groupColumn.implicitHeight
        radius: Theme.radiusLg
        color: Theme.surface
        clip: true
        ColumnLayout {
            id: groupColumn
            width: parent.width
            spacing: 0
        }
    }
    component SheetTile: T.AbstractButton {
        id: tile
        property string iconName
        Layout.fillWidth: true
        implicitHeight: 64
        onClicked: moreSheet.close()
        background: Rectangle { radius: Theme.radiusLg; color: tile.pressed ? Theme.highlight : Theme.surface }
        contentItem: Column {
            spacing: 6
            topPadding: 12
            PhotonIcon { anchors.horizontalCenter: parent.horizontalCenter; name: tile.iconName; size: 20 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: tile.text
                font: Theme.fontSmall
                color: Theme.mutedFg
            }
        }
    }
    Popup {
        id: moreSheet
        popupType: Popup.Item
        transformOrigin: Popup.Bottom
        enter: PopupEnter {}
        exit: PopupExit {}
        focus: true  // closes on Back (Android) and Esc
        modal: true
        dim: true
        y: root.height - height
        width: root.width
        padding: 16
        bottomPadding: 16 + window.safeBottom
        background: Rectangle { color: Theme.background; border.color: Theme.border; radius: Theme.radiusLg }
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: AppState.selectionCount === 1 ? "1 photo" : AppState.selectionCount + " photos"
                font: Theme.fontTitle
                color: Theme.foreground
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                SheetTile { text: "Rotate left"; iconName: "rotate-ccw"; onClicked: window.rotateSelectionLeft() }
                SheetTile { text: "Rotate right"; iconName: "rotate-cw"; onClicked: window.rotateSelectionRight() }
                SheetTile { text: "Flip H"; iconName: "flip-horizontal"; onClicked: window.flipSelectionHorizontal() }
                SheetTile { text: "Flip V"; iconName: "flip-vertical"; onClicked: window.flipSelectionVertical() }
            }
            SheetGroup {
                SheetRow {
                    text: AppState.selectionCount > 1 ? "Bulk edit " + AppState.selectionCount + " photos" : "Bulk edit"
                    iconName: "sliders-horizontal"
                    onClicked: bulkEditDialog.openFor(AppState.selectionCount)
                }
                SheetRow {
                    text: AppState.selectionCount > 1 ? "Create virtual copies" : "Create virtual copy"
                    iconName: "copy"
                    onClicked: window.createVirtualCopiesOfSelection()
                }
                SheetRow {
                    visible: thumbnailContextMenu.canRemoveCopy
                    text: "Remove virtual copy"
                    iconName: "trash"
                    onClicked: AppState.removeVirtualCopies(AppState.selectedImages)
                }
            }
            SheetGroup {
                visible: window.mobileLibrary
                SheetRow { text: "Add to album"; iconName: "plus"; onClicked: thumbnailContextMenu.addToAlbumRequested() }
                SheetRow {
                    visible: window.currentAlbumId !== ""
                    text: "Move to album"
                    iconName: "folder"
                    onClicked: thumbnailContextMenu.moveToAlbumRequested()
                }
                SheetRow {
                    visible: window.currentAlbumId !== ""
                    text: "Remove from this album"
                    iconName: "x"
                    onClicked: thumbnailContextMenu.removeFromAlbumRequested()
                }
            }
            SheetGroup {
                visible: thumbnailContextMenu.canRemoveFromLibrary
                SheetRow {
                    text: "Remove from library"
                    iconName: "trash"
                    destructive: true
                    onClicked: thumbnailContextMenu.removeFromLibraryRequested()
                }
            }
        }
    }
    Popup {
        id: mergePopup
        popupType: Popup.Item
        transformOrigin: Popup.Bottom
        enter: PopupEnter {}
        exit: PopupExit {}
        focus: true  // closes on Back (Android) and Esc
        x: 12
        y: root.height - height - 72 - window.barInset  // above the bar, which grows by the inset
        width: root.width - 24
        padding: 12
        background: Rectangle { radius: Theme.radiusLg; color: Theme.surface; border.color: Theme.border }
        contentItem: ColumnLayout {
            spacing: 8
            Text { text: "Merge " + AppState.selectionCount + " photos"; font: Theme.fontTitle; color: Theme.foreground }
            PhotonButton {
                Layout.fillWidth: true
                text: "HDR"
                icon.source: "qrc:/Main/assets/icons/hdr.svg"
                icon.color: Theme.primaryFg
                onClicked: { mergePopup.close(); hdrDialog.open() }
            }
            PhotonButton {
                Layout.fillWidth: true
                text: "Panorama"
                variantOutline: true
                icon.source: "qrc:/Main/assets/icons/panorama.svg"
                icon.color: Theme.foreground
                onClicked: { mergePopup.close(); panoramaDialog.open() }
            }
        }
    }
    Popup {
        id: exportPopup
        popupType: Popup.Item
        transformOrigin: Popup.Bottom
        enter: PopupEnter {}
        exit: PopupExit {}
        focus: true  // closes on Back (Android) and Esc
        y: root.height - height
        width: root.width
        height: Math.round(root.height * 0.7)
        padding: 0
        background: Rectangle { color: Theme.background; border.color: Theme.border }
        contentItem: ExportPanel {}
    }
}
