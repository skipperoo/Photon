import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as T
import QtQuick.Dialogs
import Main 1.0
import "../components"

// The whole app UI: App.qml hosts it in the desktop window, RemoteSession
// in its offscreen window while a browser is connected.
Rectangle {
    id: window
    color: Theme.background

    property bool showTopbar: true
    // Photos being imported (Android): done of total, 0 when idle.
    property int importDone: 0
    property int importTotal: 0
    // Phones and tablets: photos are imported into the app's library.
    readonly property bool mobileLibrary: Qt.platform.os === "android" || Qt.platform.os === "ios"
    // The library album open in the Library ("" otherwise): imports go there too.
    readonly property string currentAlbumId: AppState.currentCollection.startsWith("album:")
                                             ? AppState.currentCollection.substring(6) : ""
    property string importAlbumId: ""
    // Into `albumId` too ("": only the day's folder; left out: the open album).
    function importPhotos(albumId) {
        importAlbumId = albumId === undefined ? currentAlbumId : albumId
        Qt.platform.os === "ios" ? importSourcePopup.open() : importDialog.open()
    }
    // What the Library lists: a collection (the whole library, an album) or
    // the current folder; scans report it as their key.
    function scanKey() { return AppState.currentCollection !== "" ? AppState.currentCollection : AppState.currentFolder }
    function scanLibrary(scanner) {
        const shotDates = window.sortProperty === 3
        if (AppState.currentCollection !== "")
            scanner.scanCollectionAsync(AppState.currentCollection, AppState.collectionFolders(),
                                        AppState.collectionPhotos(), shotDates)
        else
            scanner.scanAsync(AppState.currentFolder, shotDates)
    }
    function libraryTitle() {
        if (AppState.currentCollection === "library") return "All photos"
        if (currentAlbumId !== "") return AppState.albumName(currentAlbumId)
        return albumTitle(AppState.currentFolder)
    }
    // Library order (sortProperty): name, import (or file) date, rating, shot date.
    function comparePhotos(a, b) {
        const dir = window.sortAscending ? 1 : -1
        const byTime = (x, y) => x < y ? -dir : x > y ? dir : a.name.localeCompare(b.name)  // virtual copies after their photo
        switch (window.sortProperty) {
            case 0: return dir * a.name.localeCompare(b.name)
            case 1: return byTime(a.imported || a.modified, b.imported || b.modified)
            case 2: return dir * ((a.rating || 0) - (b.rating || 0)) || a.name.localeCompare(b.name)
            case 3: return byTime(a.shot || a.modified, b.shot || b.modified)
        }
        return 0
    }
    property bool altKeyPressed: KeyTracker.altPressed

    // Layout by width, in logical pixels (the same for a desktop window and a
    // streamed device), on the common breakpoints (Tailwind sm 640 / lg 1024 /
    // xl 1280, close to Material 3's window size classes): compact below 640
    // (phones), medium below 1024 (tablets in portrait, small windows), wide
    // from 1024. A short landscape window (a phone on its side) keeps the side
    // panels: a bottom sheet would leave no height for the photo.
    readonly property string sizeClass: width >= 1024 ? "wide" : width >= 640 ? "medium" : "compact"
    // Phones and tablets take the phone UI at any size and orientation.
    readonly property bool narrowLayout: mobileLibrary || (sizeClass !== "wide" && !(sizeClass === "medium" && height < 520))
    readonly property bool compactLayout: sizeClass === "compact"
    // Phones and tablets (and any window as narrow): the phone UI, with a top
    // bar, an albums home, bottom sheets and a row of tools.
    readonly property bool phoneLayout: compactLayout || mobileLibrary
    // The phone UI in landscape: the portrait strips move to the right edge,
    // the sheet beside the photo and the tools in a column, their controls
    // parallel to the short side (vertical rulers and faders).
    readonly property bool sideSheet: phoneLayout && width > height
    readonly property int sideSheetWidth: Math.round(Math.max(300, Math.min(420, width * 0.36)))
    // The home indicator's strip (iOS; 0 elsewhere and in remote sessions):
    // phone bars at the bottom extend under it and pad their content by it,
    // the other layouts stay above it.
    readonly property real safeBottom: SafeArea.margins.bottom
    // Bottom bars sit down into the home-indicator inset (as iOS tab bars do),
    // keeping a small gap above the indicator.
    readonly property real barInset: Math.max(0, safeBottom - 20)
    // An album's title: imported albums are named by date (yyyy-MM-dd).
    function albumTitle(folder) {
        const name = folder.substring(folder.lastIndexOf("/") + 1)
        const d = Date.fromLocaleString(Qt.locale("C"), name, "yyyy-MM-dd")
        return isNaN(d.getTime()) ? name : d.toLocaleDateString(Qt.locale(), "d MMMM yyyy")
    }
    // Develop's viewport toolbar without the zoom slider and file name: a phone,
    // or side panels beside a viewport under ~770 px.
    readonly property bool tightToolbar: compactLayout || (!narrowLayout && width < 1100)
    // Develop: the panels hidden for a full view of the photo (Tab, or the
    // toolbar button).
    property bool focusMode: false
    // The filmstrip, shown and hidden from the toolbar; starts shown only on
    // wide screens at least 900 px tall (until the button is used).
    property bool filmstripShown: width >= 1024 && height >= 900
    // Vertical layouts: the histogram over the photo (the panels leave it out).
    property bool histogramOverlay: true
    // Narrow: the panel sheet's share of the Develop area's height.
    property real sheetFraction: 1 / 3
    // Phone sheets (lists): their own default, taller than the narrow layout's.
    property real phoneSheetFraction: 0.45

    function toggleFocusMode() {
        window.focusMode = !window.focusMode
        if (window.focusMode)
            toaster.show("Panels hidden. Tab or the toolbar button shows them again.", "info", 2500)
    }
    property bool showOriginal: false
    property int compareMode: 0 // 0 = off, 1 = split wipe, 2 = side-by-side
    property real splitPos: 0.5

    function toggleCompareMode(mode) {
        window.showOriginal = false
        window.compareMode = window.compareMode === mode ? 0 : mode
    }

    function toggleCompareOriginal() {
        window.showOriginal = !window.showOriginal
        if (window.showOriginal)
            window.compareMode = 0
    }

    // Sort settings shared between library and filmstrip
    // 0: Name, 1: Date (imported), 2: Rating, 3: Shot date; kept in the settings.
    readonly property int sortProperty: AppState.librarySort
    readonly property bool sortAscending: AppState.librarySortAscending
    property int ratingFilter: 0
    property int ratingOperator: 2
    readonly property var ratingOperatorLabels: ["=", ">", "≥", "<", "≤"]
    property int filmstripRestoreGeneration: 0
    property var copiedSettings: ({})
    property string contextMenuSourcePath: ""
    PhotonToastManager { id: toaster }
    // photon://preset/<id> links from the community presets site.
    PresetOfferDialog { id: presetOffer }
    Connections {
        target: PresetInstaller
        function onOffered(name, author, description, settingCount) { presetOffer.offer(name, author, description, settingCount) }
        function onInstalled(name) { toaster.show(name + " is in your presets, in the Community folder", "info") }
        function onFailed(message) { toaster.show(message, "error") }
    }
    // File scanner for finding RAW files in the current folder
    FileScanner {
        id: fileScanner
        onScanFinished: (folder, files) => {
            if (folder !== window.scanKey()) return
            window.applyFiles(files)
            // Develop opened before the list arrived: pick its photo now.
            if (AppState.currentView === AppState.ViewState.Develop) window.ensureDevelopPhoto()
        }
    }

    // Reset mask preview when Alt is released
    Connections {
        target: KeyTracker
        function onAltPressedChanged() {
            if (!KeyTracker.altPressed && rawViewport)
                rawViewport.showSharpenMask = false;
        }
    }
    Connections {
      target: Panorama
      function onStitchCompleted(result) {
        toaster.show(result.message, result.success || result.cancelled ? "info" : "error")
      }
    }
    Connections {
      target: HdrMerge
      function onMergeCompleted(result) {
        toaster.show(result.message, result.success ? "info" : "error")
      }
    }
    Connections {
      target: AppState
      function onCacheCleared(result) {
        toaster.show(result.message, result.success ? "info" : "error")
      }
      function onErrorReported(message) {
        toaster.show(message, "error", 8000)
      }
    }
    Connections {
      target: ExportManager
      function onExportFinished(successCount, failedCount, firstError) {
        var total = ExportManager.totalCount
        var noun = function(n) { return n === 1 ? "photo" : "photos" }
        if (failedCount > 0)
          toaster.show(failedCount + " of " + total + " " + noun(total) + " could not be exported. " + firstError, "error", 10000)
        else if (successCount < total)
          toaster.show("Export cancelled: " + successCount + " of " + total + " " + noun(total) + " exported", "info")
        else
          toaster.show("Exported " + successCount + " " + noun(successCount), "info")
      }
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

    // HDR merge busy indicator (covers the whole window while merging).
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 140
        z: 1001
        visible: HdrMerge.busy
        width: busyRow.implicitWidth + 28
        height: 40
        radius: Theme.radiusLg
        color: Qt.rgba(0, 0, 0, 0.72)

        RowLayout {
            id: busyRow
            anchors.centerIn: parent
            spacing: 8

            Rectangle {
                width: 16
                height: 16
                color: "transparent"

                Canvas {
                    anchors.fill: parent
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        ctx.lineWidth = 2
                        ctx.strokeStyle = "white"
                        ctx.beginPath()
                        ctx.arc(8, 8, 6, 0, Math.PI / 2)
                        ctx.stroke()
                    }
                }
                RotationAnimation on rotation {
                    from: 0; to: 360; duration: 1000
                    loops: Animation.Infinite
                    running: HdrMerge.busy
                }
            }

            Text {
                text: "Merging HDR..."
                color: "white"
                font: Theme.fontRegular
            }
        }
    }

    // Auto-scan: keep the filmstrip in sync when files are added/removed in the
    // current folder (refreshFiles() is diff-based and preserves scroll).
    Timer {
        interval: AppState.scanIntervalSeconds * 1000
        repeat: true
        running: AppState.currentFolder !== ""
        onTriggered: window.refreshFiles()
    }

    // List model to hold the RAW files
    ListModel {
        id: rawFilesModel
    }

    SettingsSelectionDialog {
        id: copySettingsDialog
        dialogTitle: "Copy Settings"
        dialogDescription: "Choose which settings to copy."
        confirmButtonText: "Copy"
        onSelectionAccepted: (filteredSettings, selectedKeys) => {
            window.copiedSettings = filteredSettings
        }
    }

    BulkEditDialog {
        id: bulkEditDialog
        onApplyRequested: (settings) => window.applySettingsToSelection(settings)
    }

    PhotoContextMenu {
        id: developContextMenu
        selectionCount: AppState.selectionCount
        canCopy: AppState.selectionCount == 1
        canPaste: Object.keys(window.copiedSettings).length > 0
        filterOperator: window.ratingOperator
        filterRating: window.ratingFilter
        operatorLabels: window.ratingOperatorLabels
        onCopyRequested: {
            var sourcePath = window.contextMenuSourcePath || AppState.currentImage
            if (sourcePath)
                window.openCopySettingsDialogForPath(sourcePath)
        }
        onPasteRequested: window.pasteCopiedSettingsToSelection()
        onBulkEditRequested: bulkEditDialog.openFor(AppState.selectionCount)
        onRatingRequested: (rating) => AppState.setRatingForSelected(rating)
        onFilterOperatorCycleRequested: window.ratingOperator = (window.ratingOperator + 1) % 5
        onFilterRatingRequested: (rating) => window.ratingFilter = rating
        onRotateRightRequested: window.rotateSelectionRight()
        onRotateLeftRequested: window.rotateSelectionLeft()
        onFlipHorizontalRequested: window.flipSelectionHorizontal()
        onFlipVerticalRequested: window.flipSelectionVertical()
        onCreatePanoramaRequested: panoramaDialog.open()
        onCreateHdrMergeRequested: hdrDialog.open()
        canRemoveCopy: window.selectionHasVirtualCopy()
        onCreateVirtualCopyRequested: window.createVirtualCopiesOfSelection()
        onRemoveVirtualCopyRequested: AppState.removeVirtualCopies(AppState.selectedImages)
    }

    // Refresh the file list: the folder is listed off the UI thread (network
    // mounts), applyFiles() runs with the result.
    function refreshFiles() {
        window.scanLibrary(fileScanner)
    }

    function applyFiles(files) {
        var previousFilmstripX = filmstripList ? filmstripList.contentX : 0
        if (!files) {
            rawFilesModel.clear();
            return;
        }

        // Filter to mirror Library view behavior
        var filtered = [];
        for (var i = 0; i < files.length; i++) {
            var file = files[i];
            var r = file.rating || 0;
            // The selected operator always applies; the default (>= 0) keeps
            // every photo, and "> 0" now correctly shows only rated photos.
            var match = true;
            switch (window.ratingOperator) {
                case 0: match = (r === window.ratingFilter); break;
                case 1: match = (r > window.ratingFilter); break;
                case 2: match = (r >= window.ratingFilter); break;
                case 3: match = (r < window.ratingFilter); break;
                case 4: match = (r <= window.ratingFilter); break;
            }

            if (match) filtered.push(file);
        }

        // Sort to match library view order
        filtered.sort(window.comparePhotos);

        // Fast path: keep model (and filmstrip scroll) stable when ordering doesn't change.
        var sameOrder = rawFilesModel.count === filtered.length;
        if (sameOrder) {
            for (var k = 0; k < filtered.length; k++) {
                if (rawFilesModel.get(k).path !== filtered[k].path) {
                    sameOrder = false;
                    break;
                }
            }
        }
        if (sameOrder) {
            for (var m = 0; m < filtered.length; m++) {
                var current = rawFilesModel.get(m);
                var updated = filtered[m];
                var updatedRating = updated.rating || 0;
                if (current.name !== updated.name) rawFilesModel.setProperty(m, "name", updated.name);
                if (current.size !== updated.size) rawFilesModel.setProperty(m, "size", updated.size);
                if (current.modified !== updated.modified) rawFilesModel.setProperty(m, "modified", updated.modified);
                if (current.rating !== updatedRating) rawFilesModel.setProperty(m, "rating", updatedRating);
            }
            return;
        }

        var restoreGeneration = ++window.filmstripRestoreGeneration;
        // Develop: when the open photo leaves the list (rated out of the
        // filter), the next listed photo takes its place, else the previous.
        var currentPath = AppState.currentImage;
        var listed = new Set(filtered.map(f => f.path));
        var replacement = "";
        if (AppState.currentView === AppState.ViewState.Develop && currentPath && !listed.has(currentPath)) {
            var oldPaths = getAllPaths();
            var oldIndex = oldPaths.indexOf(currentPath);
            if (oldIndex !== -1) {
                for (var n = oldIndex + 1; n < oldPaths.length && !replacement; n++)
                    if (listed.has(oldPaths[n])) replacement = oldPaths[n];
                for (var p = oldIndex - 1; p >= 0 && !replacement; p--)
                    if (listed.has(oldPaths[p])) replacement = oldPaths[p];
            }
        }
        rawFilesModel.clear();

        for (var j = 0; j < filtered.length; j++) {
            var file = filtered[j];
            rawFilesModel.append({
                "path": file.path,
                "name": file.name,
                "size": file.size,
                "modified": file.modified,
                "rating": file.rating || 0,
                "copyIndex": file.copyIndex || 0
            });
            
            // Pre-generate thumbnails
            thumbnailProvider.generateThumbnailAsync(file.path);
        }

        if (replacement) {
            AppState.clearSelection();
            AppState.toggleSelection(replacement);
            AppState.setCurrentImage(replacement);
            var replacementIndex = filtered.findIndex(f => f.path === replacement);
            if (filmstripList) {
                filmstripList.positionViewAtIndex(replacementIndex, ListView.Contain);
                Qt.callLater(function() {
                    if (restoreGeneration === window.filmstripRestoreGeneration)
                        filmstripList.positionViewAtIndex(replacementIndex, ListView.Contain);
                });
            }
        } else if (filmstripList) {
            Qt.callLater(function() {
                if (restoreGeneration !== window.filmstripRestoreGeneration)
                    return;
                var maxContentX = Math.max(0, filmstripList.contentWidth - filmstripList.width);
                filmstripList.contentX = Math.max(0, Math.min(previousFilmstripX, maxContentX));

                // Apply once more on the next cycle to override delayed ListView relayouts.
                Qt.callLater(function() {
                    if (restoreGeneration !== window.filmstripRestoreGeneration)
                        return;
                    var maxContentX2 = Math.max(0, filmstripList.contentWidth - filmstripList.width);
                    filmstripList.contentX = Math.max(0, Math.min(previousFilmstripX, maxContentX2));
                });
            });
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

    function openCopySettingsDialogForPath(path) {
        if (!path) return

        var settings = ({})
        if (rawViewport && path === AppState.currentImage &&
                AppState.currentView === AppState.ViewState.Develop) {
            settings = rawViewport.currentSettings()
        } else {
            settings = AppState.loadSettingsForImage(path)
        }

        if (!settings || Object.keys(settings).length === 0) return
        copySettingsDialog.openForSettings(settings)
    }

    // Virtual copies of the selected photos; the new copies become the
    // selection (and the open photo, in Develop, for a single one).
    function createVirtualCopiesOfSelection() {
        var sources = AppState.selectedImages.slice()
        if (sources.length === 0 && AppState.currentImage)
            sources = [AppState.currentImage]
        var created = []
        for (var i = 0; i < sources.length; i++) {
            var id = AppState.createVirtualCopy(sources[i])
            if (id) created.push(id)
        }
        if (created.length === 0) return
        AppState.clearSelection()
        for (var j = 0; j < created.length; j++)
            AppState.toggleSelection(created[j])
        if (AppState.currentView === AppState.ViewState.Develop && created.length === 1)
            AppState.currentImage = created[0]
    }

    function selectionHasVirtualCopy() {
        var selected = AppState.selectedImages
        for (var i = 0; i < selected.length; i++)
            if (AppState.isVirtualCopy(selected[i])) return true
        return false
    }

    function pasteCopiedSettingsToSelection() {
        window.applySettingsToSelection(window.copiedSettings)
    }

    // Writes `settings` over the same keys of every selected photo. The photo
    // loaded in the viewport (also while the Library shows) goes through the
    // viewport: written behind it, its next commit would save the old values back.
    function applySettingsToSelection(settings) {
        if (!settings || Object.keys(settings).length === 0)
            return
        if (AppState.selectionCount <= 0)
            return

        var currentPath = AppState.currentImage
        var currentSelected = AppState.selectedImages.indexOf(currentPath) !== -1
        if (currentSelected && rawViewport && rawViewport.source === currentPath) {
            rawViewport.applySettings(settings)
            AppState.applySettingsForSelected(settings, currentPath)
        } else {
            AppState.applySettingsForSelected(settings, "")
        }
    }

    function rotateSelectionRight() {
        var currentPath = AppState.currentImage
        var currentSelected = AppState.selectedImages.indexOf(currentPath) !== -1
        if (currentSelected && rawViewport && rawViewport.source === currentPath) {
            rawViewport.orientationSteps = (rawViewport.orientationSteps + 1) % 4
            rawViewport.commitEdit()
            AppState.rotateSelectedRight(currentPath)
        } else {
            AppState.rotateSelectedRight("")
        }
    }

    function rotateSelectionLeft() {
        var currentPath = AppState.currentImage
        var currentSelected = AppState.selectedImages.indexOf(currentPath) !== -1
        if (currentSelected && rawViewport && rawViewport.source === currentPath) {
            rawViewport.orientationSteps = (rawViewport.orientationSteps + 3) % 4
            rawViewport.commitEdit()
            AppState.rotateSelectedLeft(currentPath)
        } else {
            AppState.rotateSelectedLeft("")
        }
    }

    function flipSelectionHorizontal() {
        var currentPath = AppState.currentImage
        var currentSelected = AppState.selectedImages.indexOf(currentPath) !== -1
        if (currentSelected && rawViewport && rawViewport.source === currentPath) {
            rawViewport.flipHorizontal = !rawViewport.flipHorizontal
            rawViewport.commitEdit()
            AppState.flipSelectedHorizontal(currentPath)
        } else {
            AppState.flipSelectedHorizontal("")
        }
    }

    function flipSelectionVertical() {
        var currentPath = AppState.currentImage
        var currentSelected = AppState.selectedImages.indexOf(currentPath) !== -1
        if (currentSelected && rawViewport && rawViewport.source === currentPath) {
            rawViewport.flipVertical = !rawViewport.flipVertical
            rawViewport.commitEdit()
            AppState.flipSelectedVertical(currentPath)
        } else {
            AppState.flipSelectedVertical("")
        }
    }

    function navigateFilmstrip(offset) {
        if (rawFilesModel.count === 0) return;
        var currentPath = AppState.currentImage;
        var idx = -1;
        for (var i = 0; i < rawFilesModel.count; i++) {
            if (rawFilesModel.get(i).path === currentPath) {
                idx = i;
                break;
            }
        }
        
        var nextIdx = idx + offset;
        if (nextIdx >= 0 && nextIdx < rawFilesModel.count) {
            var nextPath = rawFilesModel.get(nextIdx).path;
            AppState.clearSelection();
            AppState.toggleSelection(nextPath);
            AppState.setCurrentImage(nextPath);
            
            // Ensure the ListView scrolls to show the selected item
            filmstripList.positionViewAtIndex(nextIdx, ListView.Beginning);
        }
    }

    // Develop always shows a photo: with nothing selected (or a current image
    // from another folder), select the current image if it is listed, else the
    // first photo.
    function ensureDevelopPhoto() {
        if (rawFilesModel.count === 0) return;
        var currentPath = AppState.currentImage;
        if (currentPath && AppState.selectionCount > 0) return;
        var idx = 0;
        for (var i = 0; i < rawFilesModel.count; i++) {
            if (rawFilesModel.get(i).path === currentPath) {
                idx = i;
                break;
            }
        }
        var path = rawFilesModel.get(idx).path;
        AppState.clearSelection();
        AppState.toggleSelection(path);
        AppState.setCurrentImage(path);
        if (filmstripList) filmstripList.positionViewAtIndex(idx, ListView.Beginning);
    }

    // Refresh files when the folder changes or rating is updated
    Connections {
        target: AppState
        function onCurrentFolderChanged() {
            refreshFiles();
        }
        function onCurrentCollectionChanged() {
            refreshFiles();
        }
        // An album open in the Library lost or gained photos.
        function onAlbumsChanged() {
            if (window.currentAlbumId !== "") refreshFiles();
        }
        function onCurrentViewChanged() {
            if (rawViewport) rawViewport.pickingWhiteBalance = false
            // Strictly hide topbar in Develop view
            if (AppState.currentView === AppState.ViewState.Develop) {
                window.showTopbar = false
                window.ensureDevelopPhoto()
            } else {
                window.showTopbar = true
            }
        }
        function onRatingUpdated() {
            refreshFiles();
        }
        function onEditsUpdated() {
            refreshFiles();
        }
    }

    // Photos uploaded from the remote device appear at once.
    Connections {
        target: RemoteSession
        function onPhotoUploaded(path) { window.refreshFiles() }
    }

    // A new instance (desktop reload, remote session) opens on the current folder.
    Component.onCompleted: if (AppState.currentFolder !== "") refreshFiles()

    onSortPropertyChanged: refreshFiles()
    onSortAscendingChanged: refreshFiles()
    onRatingFilterChanged: refreshFiles()
    onRatingOperatorChanged: refreshFiles()

    // Global keyboard shortcuts for rating and navigation
    Item {
        Shortcut { sequence: "0"; context: Qt.WindowShortcut; onActivated: AppState.setRatingForSelected(0) }
        Shortcut { sequence: "1"; context: Qt.WindowShortcut; onActivated: AppState.setRatingForSelected(1) }
        Shortcut { sequence: "2"; context: Qt.WindowShortcut; onActivated: AppState.setRatingForSelected(2) }
        Shortcut { sequence: "3"; context: Qt.WindowShortcut; onActivated: AppState.setRatingForSelected(3) }
        Shortcut { sequence: "4"; context: Qt.WindowShortcut; onActivated: AppState.setRatingForSelected(4) }
        Shortcut { sequence: "5"; context: Qt.WindowShortcut; onActivated: AppState.setRatingForSelected(5) }
        
        Shortcut { sequence: "Left"; context: Qt.WindowShortcut; onActivated: window.navigateFilmstrip(-1) }
        Shortcut { sequence: "Right"; context: Qt.WindowShortcut; onActivated: window.navigateFilmstrip(1) }
        Shortcut { sequence: "\\"; context: Qt.WindowShortcut; onActivated: window.toggleCompareOriginal() }
        Shortcut { sequence: "B"; context: Qt.WindowShortcut; onActivated: window.toggleCompareOriginal() }
        Shortcut { sequence: "Y"; context: Qt.WindowShortcut; onActivated: window.toggleCompareMode(2) }
        Shortcut { sequence: "Shift+Y"; context: Qt.WindowShortcut; onActivated: window.toggleCompareMode(1) }

        // Develop: Tab hides / shows the panels. While typing in a field, Tab
        // keeps moving to the next field.
        Shortcut {
            sequence: "Tab"; context: Qt.WindowShortcut
            onActivated: {
                const item = window.Window.activeFocusItem
                if (AppState.currentView !== AppState.ViewState.Develop || (item && item.cursorPosition !== undefined)) {
                    const next = item.nextItemInFocusChain(true)
                    if (next) next.forceActiveFocus(Qt.TabFocusReason)
                    return
                }
                window.toggleFocusMode()
            }
        }

        // Android: photos are copied into Photon's own storage first (one album
        // per day), then opened like any folder.
        FileDialog {
            id: importDialog
            title: "Import photos"
            fileMode: FileDialog.OpenFiles
            onAccepted: {
                window.importDone = 0
                window.importTotal = selectedFiles.length
                AppState.importPhotos(selectedFiles, window.importAlbumId)
            }
        }
        // iOS: photos come from the Photos library or from Files.
        T.Popup {
            id: importSourcePopup
            popupType: T.Popup.Item
            modal: true
            parent: T.Overlay.overlay
            width: Math.min(parent.width - 2 * Theme.spacingLg, 420)
            x: (parent.width - width) / 2
            y: parent.height - height - Theme.spacingLg
            padding: Theme.spacingLg
            background: Rectangle {
                color: Theme.secondary
                border.color: Theme.border
                radius: Theme.radius
            }

            ColumnLayout {
                width: parent.width
                spacing: Theme.spacingMd

                Text { text: "Import photos from"; color: Theme.mutedFg; font: Theme.fontSmall }
                PhotonButton {
                    Layout.fillWidth: true
                    text: "Photo library"
                    icon.source: "qrc:/Main/assets/icons/image-plus.svg"
                    icon.color: Theme.primaryFg
                    onClicked: {
                        importSourcePopup.close()
                        AppState.importFromPhotoLibrary(window.importAlbumId)
                    }
                }
                PhotonButton {
                    Layout.fillWidth: true
                    text: "Files"
                    variantOutline: true
                    icon.source: "qrc:/Main/assets/icons/folder.svg"
                    icon.color: Theme.foreground
                    onClicked: {
                        importSourcePopup.close()
                        importDialog.open()
                    }
                }
                PhotonButton {
                    Layout.fillWidth: true
                    text: "Cancel"
                    variantOutline: true
                    onClicked: importSourcePopup.close()
                }
            }
        }
        Connections {
            target: AppState
            function onImportProgress(done, total) {
                window.importDone = done
                window.importTotal = total
            }
            function onImportFinished(folder, imported, failed) {
                window.importTotal = 0
                if (failed > 0) toaster.show(failed + " photo(s) could not be imported", "error")
                if (imported === 0) return
                // Imported into an album: that album, else the day's folder.
                if (window.importAlbumId !== "") AppState.openCollection("album:" + window.importAlbumId)
                else AppState.setCurrentFolder(folder)
                AppState.setCurrentView(AppState.ViewState.Library)
            }
        }

        // Android back: leave the current tool, then go up one view
        // (Develop → Library → Welcome); on Welcome it falls through and Android
        // closes the app.
        Shortcut {
            sequence: "Back"; context: Qt.WindowShortcut
            enabled: AppState.currentView !== AppState.ViewState.Welcome
            onActivated: {
                const develop = AppState.currentView === AppState.ViewState.Develop
                if (develop && rawViewport && rawViewport.pickingWhiteBalance) rawViewport.pickingWhiteBalance = false
                else if (develop && developLayout.activeSidebar === 2) cropPanel.cancel()
                else if (develop && developLayout.masksActive) developLayout.activeSidebar = 1
                else if (libraryView.selecting && AppState.currentView === AppState.ViewState.Library) {
                    libraryView.selecting = false
                    AppState.clearSelection()
                }
                else if (AppState.currentView === AppState.ViewState.Settings && AppState.currentFolder !== "")
                    AppState.setCurrentView(AppState.ViewState.Library)
                else AppState.setCurrentView(develop ? AppState.ViewState.Library : AppState.ViewState.Welcome)
            }
        }
        // Crop panel: ESC to discard, Enter to apply
        Shortcut {
            sequence: "Escape"; context: Qt.WindowShortcut; enabled: developLayout.activeSidebar === 2
            onActivated: cropPanel.cancel()  // back to the Edit panel (cropDiscarded)
        }
        // White-balance picker: Esc leaves pipette mode.
        Shortcut {
            sequence: "Escape"; context: Qt.WindowShortcut
            enabled: rawViewport ? rawViewport.pickingWhiteBalance : false
            onActivated: rawViewport.pickingWhiteBalance = false
        }
        // Brush masks
        Shortcut {
            sequence: "K"; context: Qt.WindowShortcut
            enabled: AppState.currentView === AppState.ViewState.Develop
            onActivated: developLayout.masksActive ? developLayout.activeSidebar = 1 : developLayout.openMasks()
        }
        Shortcut {
            sequence: "Escape"; context: Qt.WindowShortcut; enabled: developLayout.masksActive
            onActivated: developLayout.activeSidebar = 1
        }
        Shortcut {
            sequence: "O"; context: Qt.WindowShortcut; enabled: developLayout.masksActive
            onActivated: developLayout.maskBrush.overlay = !developLayout.maskBrush.overlay
        }
        Shortcut {
            sequence: "]"; context: Qt.WindowShortcut; enabled: developLayout.masksActive
            onActivated: developLayout.maskBrush.size = Math.min(100, developLayout.maskBrush.size + 5)
        }
        Shortcut {
            sequence: "["; context: Qt.WindowShortcut; enabled: developLayout.masksActive
            onActivated: developLayout.maskBrush.size = Math.max(1, developLayout.maskBrush.size - 5)
        }
        Shortcut {
            sequences: ["Shift+]", "}"]; context: Qt.WindowShortcut; enabled: developLayout.masksActive
            onActivated: developLayout.maskBrush.feather = Math.min(100, developLayout.maskBrush.feather + 10)
        }
        Shortcut {
            sequences: ["Shift+[", "{"]; context: Qt.WindowShortcut; enabled: developLayout.masksActive
            onActivated: developLayout.maskBrush.feather = Math.max(0, developLayout.maskBrush.feather - 10)
        }
        Shortcut {
            sequences: [StandardKey.Delete, "Backspace"]; context: Qt.WindowShortcut
            enabled: developLayout.masksActive && rawViewport.selectedMask >= 0
            onActivated: {
                const item = window.Window.activeFocusItem
                if (item && item.cursorPosition !== undefined) return  // typing a name
                rawViewport.deleteMask(rawViewport.selectedMask)
            }
        }

        // Undo / redo. In brush mode Ctrl+Z removes the selected mask's strokes,
        // newest first (then the global history once it has none).
        Shortcut {
            sequence: StandardKey.Undo; context: Qt.WindowShortcut
            enabled: AppState.currentView === AppState.ViewState.Develop
            onActivated: {
                const item = window.Window.activeFocusItem
                if (item && item.cursorPosition !== undefined) { item.undo(); return }
                if (developLayout.masksActive && rawViewport.removeLastMaskStroke(rawViewport.selectedMask)) return
                rawViewport.undo()
            }
        }
        Shortcut {
            sequence: StandardKey.Redo; context: Qt.WindowShortcut
            enabled: AppState.currentView === AppState.ViewState.Develop
            onActivated: {
                const item = window.Window.activeFocusItem
                if (item && item.cursorPosition !== undefined) { item.redo(); return }
                rawViewport.redo()
            }
        }

        // Spot removal
        Shortcut {
            sequence: "H"; context: Qt.WindowShortcut
            enabled: AppState.currentView === AppState.ViewState.Develop
            onActivated: developLayout.retouchActive ? developLayout.activeSidebar = 1 : developLayout.openRetouch()
        }
        Shortcut {
            sequence: "Escape"; context: Qt.WindowShortcut; enabled: developLayout.retouchActive
            onActivated: rawViewport.selectedSpot >= 0 ? rawViewport.selectedSpot = -1 : developLayout.activeSidebar = 1
        }
        Shortcut {
            sequence: "V"; context: Qt.WindowShortcut; enabled: developLayout.retouchActive
            onActivated: developLayout.spotTool.visualize = !developLayout.spotTool.visualize
        }
        Shortcut {
            sequence: "/"; context: Qt.WindowShortcut
            enabled: developLayout.retouchActive && rawViewport.selectedSpot >= 0
            onActivated: rawViewport.nextSpotSource(rawViewport.selectedSpot)
        }
        Shortcut {
            sequence: "]"; context: Qt.WindowShortcut; enabled: developLayout.retouchActive
            onActivated: developLayout.spotTool.size = Math.min(100, developLayout.spotTool.size + 5)
        }
        Shortcut {
            sequence: "["; context: Qt.WindowShortcut; enabled: developLayout.retouchActive
            onActivated: developLayout.spotTool.size = Math.max(1, developLayout.spotTool.size - 5)
        }
        Shortcut {
            sequences: [StandardKey.Delete, "Backspace"]; context: Qt.WindowShortcut
            enabled: developLayout.retouchActive && rawViewport.selectedSpot >= 0
            onActivated: rawViewport.removeSpot(rawViewport.selectedSpot)
        }

        Shortcut {
            sequence: "Return"; context: Qt.WindowShortcut; enabled: developLayout.activeSidebar === 2
            onActivated: {
                console.info("[CropApply] Enter cropRect=(" + rawViewport.cropRect.x.toFixed(4) + "," +
                             rawViewport.cropRect.y.toFixed(4) + "," + rawViewport.cropRect.width.toFixed(4) + "," +
                             rawViewport.cropRect.height.toFixed(4) + ") straighten=" +
                             rawViewport.straightenAngle.toFixed(3) + " steps=" + rawViewport.orientationSteps +
                             " flipH=" + rawViewport.flipHorizontal + " flipV=" + rawViewport.flipVertical +
                             " zoom=" + rawViewport.zoom.toFixed(3) + " pan=(" +
                             rawViewport.pan.x.toFixed(2) + "," + rawViewport.pan.y.toFixed(2) + ")" +
                             " display=(" + cropOverlay.displayRect.x.toFixed(2) + "," +
                             cropOverlay.displayRect.y.toFixed(2) + "," +
                             cropOverlay.displayRect.width.toFixed(2) + "," +
                             cropOverlay.displayRect.height.toFixed(2) + ")");
                cropPanel.confirm()  // back to the Edit panel (cropConfirmed)
            }
        }
    }

    // --- Main Layout ---
    Item {
        anchors.fill: parent

        MouseArea {
            id: topbarHoverArea
            anchors.top: parent.top
            x: viewportContainer.mapToItem(parent, 0, 0).x
            width: viewportContainer.width
            height: 100
            hoverEnabled: true
            enabled: false 
            onEntered: window.showTopbar = true
            onExited: {
                if (!topbarMouseArea.containsMouse) {
                    window.showTopbar = false
                }
            }
            z: 1000 
        }

        // --- Content Area ---
        // One view at a time; on phones the change between two of them is animated
        // (both stay visible meanwhile): the album pushes over the albums home and
        // pops back, a photo grows from its thumbnail into Develop and shrinks back.
        Item {
            id: mainStack
            anchors.fill: parent
            anchors.bottomMargin: window.phoneLayout ? 0 : window.safeBottom
            readonly property int currentIndex: {
                switch (AppState.currentView) {
                    case AppState.ViewState.Welcome: return window.phoneLayout || window.mobileLibrary ? 4 : 0
                    case AppState.ViewState.Library: return 1
                    case AppState.ViewState.Develop: return 2
                    case AppState.ViewState.Settings: return 3
                    default: return 0
                }
            }
            // The view being left during a transition (-1: none), and how: 1 push,
            // 2 pop, 3 open a photo, 4 back from Develop. progress runs 0 to 1.
            property int leavingIndex: -1
            property int transitionKind: 0
            property real progress: 1
            property int lastIndex: currentIndex
            // iOS: the swipe from the left edge of an album back to the albums home,
            // following the finger (0 to 1; -1: none). It ends without the pop animation.
            property real edgeBack: -1
            property bool edgeBackDone: false
            onCurrentIndexChanged: {
                const from = lastIndex
                lastIndex = currentIndex
                viewAnimation.stop()
                photoCover.hide()
                const kind = !window.phoneLayout || !Theme.motion || edgeBackDone ? 0
                           : from === 4 && currentIndex === 1 ? 1
                           : from === 1 && currentIndex === 4 ? 2
                           : from === 1 && currentIndex === 2 ? 3
                           : from === 2 && currentIndex === 1 ? 4 : 0
                leavingIndex = kind ? from : -1
                transitionKind = kind
                if (kind === 0) return
                if (kind === 3) photoCover.flyIn()
                else if (kind === 4) photoCover.flyOut()
                progress = 0
                viewAnimation.restart()
            }
            NumberAnimation {
                id: viewAnimation
                target: mainStack
                property: "progress"
                from: 0
                to: 1
                duration: Theme.ms(mainStack.transitionKind >= 3 ? 300 : 320)
                easing.type: Theme.easeMove
                onFinished: {
                    mainStack.leavingIndex = -1
                    mainStack.transitionKind = 0
                    photoCover.landed()
                }
            }
            function shows(i) { return currentIndex === i || leavingIndex === i || (edgeBack >= 0 && i === 4) }
            // The moving view is on top: the one coming in (push, open) or going (pop, back).
            function viewZ(i) {
                if (edgeBack >= 0) return i === 1 ? 2 : 0
                if (transitionKind === 1 || transitionKind === 3) return i === currentIndex ? 2 : 0
                if (transitionKind === 2 || transitionKind === 4) return i === leavingIndex ? 2 : 0
                return 0
            }
            // Push: the new view comes in from the right, the old one moves back a little.
            function viewX(i) {
                if (edgeBack >= 0) return i === 1 ? width * edgeBack : i === 4 ? -0.3 * width * (1 - edgeBack) : 0
                if (transitionKind === 1) return i === currentIndex ? width * (1 - progress) : -0.3 * width * progress
                if (transitionKind === 2) return i === leavingIndex ? width * progress : -0.3 * width * (1 - progress)
                return 0
            }
            // Develop fades in over the album while the photo flies (and out on the way back).
            function viewOpacity(i) {
                if (transitionKind === 3 && i === currentIndex) return Math.min(1, progress / 0.7)
                if (transitionKind === 4 && i === leavingIndex) return Math.max(0, 1 - progress / 0.7)
                return 1
            }
            // The view underneath a push or pop dims.
            Rectangle {
                anchors.fill: parent
                z: 1
                color: Theme.scrim
                visible: mainStack.edgeBack >= 0 || mainStack.transitionKind === 1 || mainStack.transitionKind === 2
                opacity: mainStack.edgeBack >= 0 ? 0.5 * (1 - mainStack.edgeBack)
                         : 0.5 * (mainStack.transitionKind === 1 ? mainStack.progress : 1 - mainStack.progress)
            }
            // The left edge of an album (iOS): drag it right to go back, as in the system's apps.
            Item {
                z: 10
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 20
                DragHandler {
                    id: edgeSwipe
                    enabled: Qt.platform.os === "ios" && window.phoneLayout && mainStack.currentIndex === 1
                             && !libraryView.selecting && mainStack.transitionKind === 0 && !edgeSettle.running
                    target: null
                    yAxis.enabled: false
                    grabPermissions: PointerHandler.CanTakeOverFromAnything
                    onActiveChanged: {
                        if (active) {
                            mainStack.edgeBack = 0
                            return
                        }
                        // Past a third of the way, or flicked: back; else it springs back.
                        const done = mainStack.edgeBack > 0.33 || centroid.velocity.x > 600
                        edgeSettle.to = done ? 1 : 0
                        edgeSettle.duration = Theme.ms(Math.round(260 * (done ? 1 - mainStack.edgeBack : mainStack.edgeBack)) + 60)
                        edgeSettle.restart()
                    }
                    onTranslationChanged: if (active) mainStack.edgeBack = Math.max(0, Math.min(1, translation.x / mainStack.width))
                }
            }
            NumberAnimation {
                id: edgeSettle
                target: mainStack
                property: "edgeBack"
                easing.type: Theme.easeMove
                onFinished: {
                    if (to === 1) {
                        mainStack.edgeBackDone = true
                        AppState.setCurrentView(AppState.ViewState.Welcome)
                        mainStack.edgeBackDone = false
                    }
                    mainStack.edgeBack = -1
                }
            }

            // 0: Welcome View
            WelcomeView {
                anchors.fill: parent
                visible: mainStack.shows(0)
                onContinueSessionRequested: {
                  let result = AppState.continueSession()
                  if (result.isSet && !result.exists)
                    toaster.show("Cannot find last session folder!", "error")
                  else if (result.isSet && result.exists)
                    toaster.show("Restored last session!", "info", 1500)
                      
                }
                onSettingsRequested: {
                    AppState.setCurrentView(AppState.ViewState.Settings)
                }
                hasLastSession: AppState.hasLastSession
            }

            // 1: Library View
            LibraryView {
                id: libraryView
                anchors.fill: parent
                visible: mainStack.shows(1)
                z: mainStack.viewZ(1)
                opacity: mainStack.viewOpacity(1)
                transform: Translate { x: mainStack.viewX(1) }
                viewTopPadding: window.showTopbar ? 80 : 20
                edgeDragging: edgeSwipe.active
            }

            // 2: Develop View Layout
            ColumnLayout {
                id: developLayout
                anchors.fill: parent
                visible: mainStack.shows(2)
                z: mainStack.viewZ(2)
                opacity: mainStack.viewOpacity(2)
                transform: Translate { x: mainStack.viewX(2) }
                spacing: 0
                
                property int activeSidebar: 1 // 0: Metadata, 1: Edit, 2: Crop, 3: Lens, 4: Presets, 5: Export, 6: History, 7: Masks, 8: Spot removal
                property bool adjustingCropZoom: false

                // Brush masks: the brush (shared by the panel and the overlay)
                // and when the selected mask's overlay tints the photo.
                readonly property bool masksActive: activeSidebar === 7
                property QtObject maskBrush: QtObject {
                    property real size: 30
                    property real feather: 50
                    property real flow: 100
                    property bool erase: false
                    property bool overlay: false
                    property int pickComponent: -1  // range part waiting for a click
                    property int objectComponent: -1  // Object part taking clicks
                    property bool objectExclude: false  // clicks mark what is not the object
                }
                readonly property bool maskOverlayVisible: masksActive && (rawViewport.maskPainting || maskBrush.overlay)
                // Spot removal: the tool shared by the Retouch panel and the overlay.
                readonly property bool retouchActive: activeSidebar === 8
                property QtObject spotTool: QtObject {
                    property real size: 25
                    property real feather: 50
                    property real opacity: 100
                    property string mode: "heal"
                    property bool visualize: false
                }
                // Denoise waits while spots are edited (each edit re-bakes)
                // and runs once on leaving the tool.
                onRetouchActiveChanged: {
                    rawViewport.setDenoiseDeferred(retouchActive)
                    if (!retouchActive) {
                        rawViewport.selectedSpot = -1
                        interactionDenoiseTimer.restart()
                    }
                }
                onMasksActiveChanged: rawViewport.setMaskOverlay(masksActive)

                // Switch the panel (rail, phone tool row): leaving crop discards it,
                // entering it resets the view.
                function openTool(index) {
                    if (activeSidebar === 2 && index !== 2) {
                        cropPanel.discardCrop();
                        rawViewport.exitCropMode();
                    }
                    if (index === 2 && activeSidebar !== 2) {
                        rawViewport.zoom = 1.0;
                        rawViewport.pan = Qt.point(0, 0);
                        cropPanel.saveEntryState();
                        rawViewport.enterCropMode();
                        console.info("[CropApply] Entering crop mode with zoom reset/pan reset");
                        Qt.callLater(() => developLayout.fitCropViewport());
                    }
                    activeSidebar = index;
                    phoneSheetOpen = true;
                }
                // Phone: the sheet closes when its tool is tapped again.
                property bool phoneSheetOpen: true
                // It slides open and shut (0 shut, 1 open), and eases to a new tool's
                // height (not while the grabber drags it).
                property real phoneSheetReveal: phoneSheetOpen ? 1 : 0
                Behavior on phoneSheetReveal {
                    enabled: window.phoneLayout
                    NumberAnimation { duration: Theme.ms(280); easing.type: Theme.easeMove }
                }
                property real phoneSheetShownHeight: phoneSheetHeight
                Behavior on phoneSheetShownHeight {
                    enabled: window.phoneLayout && !sheetDrag.pressed
                    NumberAnimation { duration: Theme.ms(280); easing.type: Theme.easeMove }
                }
                // The ruler and Crop have a fixed height; the other sheets follow the
                // grabber (Export keeps room for its button).
                readonly property bool phoneRulerSheet: activeSidebar === 1 && phoneAdjust.item && !phoneAdjust.item.showList
                readonly property bool phoneSheetResizable: phoneSheetOpen && !phoneRulerSheet && activeSidebar !== 2
                readonly property int phoneSheetHeight: phoneRulerSheet ? phoneAdjust.item.preferredHeight
                    : activeSidebar === 2 ? Math.round(window.height * 0.36)
                    : Math.round(window.height * Math.max(window.phoneSheetFraction, activeSidebar === 5 ? 0.55 : 0))
                // Phone: the name of the open photo and its place in the album.
                readonly property int currentPhotoIndex: {
                    for (let i = 0; i < rawFilesModel.count; ++i)
                        if (rawFilesModel.get(i).path === AppState.currentImage) return i
                    return -1
                }

                function openMasks() {
                    if (activeSidebar === 2) {
                        cropPanel.discardCrop()
                        rawViewport.exitCropMode()
                    }
                    activeSidebar = 7
                }
                function openRetouch() {
                    if (activeSidebar === 2) {
                        cropPanel.discardCrop()
                        rawViewport.exitCropMode()
                    }
                    activeSidebar = 8
                }

                function fitCropViewport() {
                    if (activeSidebar !== 2 || !cropOverlay.active) return;
                    if (rawViewport.width <= 0 || rawViewport.height <= 0) return;
                    var dr = cropOverlay.displayRect;
                    if (dr.width <= 0 || dr.height <= 0) return;

                    var factor = Math.max(dr.width / rawViewport.width, dr.height / rawViewport.height);
                    if (factor <= 0.0) return;
                    var target = Math.min(1.0, Math.max(0.1, rawViewport.zoom / factor));
                    if (Math.abs(target - rawViewport.zoom) < 0.004) return;

                    adjustingCropZoom = true;
                    rawViewport.zoom = target;
                    adjustingCropZoom = false;
                    console.info("[CropApply] fit crop zoom factor=" + factor.toFixed(4) +
                                 " targetZoom=" + target.toFixed(4) +
                                 " display=(" + dr.x.toFixed(2) + "," + dr.y.toFixed(2) + "," +
                                 dr.width.toFixed(2) + "," + dr.height.toFixed(2) + ")");
                }

                // Phone: back, the photo's name (tap: info and history), undo, redo,
                // hold to compare, more. Crop has Cancel and Done instead.
                Rectangle {
                    id: phoneTopBar
                    visible: window.phoneLayout
                    readonly property bool cropping: developLayout.activeSidebar === 2
                    Layout.fillWidth: true
                    Layout.preferredHeight: 52
                    color: Theme.background
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 4
                        spacing: 0
                        PhoneIconButton {
                            iconName: phoneTopBar.cropping ? "x" : "chevron-left"
                            label: phoneTopBar.cropping ? "Cancel crop" : "Back to the album"
                            onClicked: phoneTopBar.cropping ? cropPanel.cancel() : AppState.setCurrentView(AppState.ViewState.Library)
                        }
                        T.AbstractButton {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            enabled: !phoneTopBar.cropping
                            Accessible.name: "Photo info and history"
                            onClicked: developLayout.openTool(developLayout.activeSidebar === 0 || developLayout.activeSidebar === 6 ? 1 : 0)
                            contentItem: Column {
                                spacing: 1
                                topPadding: phoneTopBar.cropping ? 15 : 7
                                Text {
                                    width: parent.width
                                    text: phoneTopBar.cropping ? "Crop" : AppState.photoName(AppState.currentImage)
                                    font: Theme.fontMedium
                                    color: Theme.foreground
                                    elide: Text.ElideMiddle
                                    horizontalAlignment: phoneTopBar.cropping ? Text.AlignHCenter : Text.AlignLeft
                                }
                                // Work in progress first (an AI denoise takes a minute on a phone).
                                Text {
                                    visible: !phoneTopBar.cropping && text !== ""
                                    text: rawViewport.isLoading ? "Loading\u2026"
                                          : rawViewport.aiDenoiseRunning ? "Denoising " + Math.round(rawViewport.aiDenoiseProgress * 100) + "%"
                                          : rawViewport.isDenoising ? "Denoising\u2026"
                                          : developLayout.currentPhotoIndex >= 0 ? (developLayout.currentPhotoIndex + 1) + " of " + rawFilesModel.count : ""
                                    font: Theme.fontSmall
                                    color: rawViewport.aiDenoiseRunning || rawViewport.isDenoising ? Theme.accent : Theme.mutedFg
                                }
                            }
                            background: null
                        }
                        PhoneIconButton {
                            visible: !phoneTopBar.cropping
                            iconName: "undo"; label: "Undo"
                            enabled: rawViewport.canUndo
                            onClicked: rawViewport.undo()
                        }
                        PhoneIconButton {
                            visible: !phoneTopBar.cropping
                            iconName: "redo"; label: "Redo"
                            enabled: rawViewport.canRedo
                            onClicked: rawViewport.redo()
                        }
                        // Undoable (adds a Reset step), so no confirmation.
                        PhoneIconButton {
                            visible: !phoneTopBar.cropping
                            iconName: "rotate-ccw"; label: "Reset the photo"
                            enabled: !rawViewport.isDefault
                            onClicked: rawViewport.resetToOriginal()
                        }
                        PhoneIconButton {
                            visible: !phoneTopBar.cropping
                            // Shows what is on screen: the edit (eye) or the original (crossed out).
                            iconName: window.showOriginal ? "eye-off" : "eye"
                            // A toggle (holding the photo is the momentary before / after).
                            label: window.showOriginal ? "Show the edit" : "Show the original"
                            highlighted: window.showOriginal
                            onClicked: window.showOriginal = !window.showOriginal
                        }
                        PhoneIconButton {
                            visible: !phoneTopBar.cropping
                            iconName: "ellipsis-vertical"; label: "More"
                            onClicked: {
                                // Under the dots, right-aligned with them.
                                window.contextMenuSourcePath = AppState.currentImage
                                const p = mapToItem(null, width, height)
                                developContextMenu.openAt(Math.max(8, p.x - developContextMenu.width), p.y)
                            }
                        }
                        PhoneIconButton {
                            visible: phoneTopBar.cropping
                            iconName: "check"; label: "Apply crop"
                            tint: Theme.accent
                            onClicked: cropPanel.confirm()
                        }
                    }
                }

                // Wide: photo | panel | rail. Narrow: photo, sheet grabber, the
                // rail as a row of tabs, the panel as a sheet (a third of the
                // height, drag to resize). Focus mode hides panel and rail.
                GridLayout {
                    id: developGrid
                    columns: window.sideSheet ? 3 : window.narrowLayout ? 1 : 3
                    rowSpacing: 0
                    columnSpacing: 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // The Viewport
                    Rectangle {
                        id: viewportContainer
                        Layout.row: 0
                        Layout.column: 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        color: Theme.background
                        clip: true

                        // Phone: the photo follows a sideways drag, the next one beside it
                        // (its thumbnail), and settles on whichever the drag leaves in view.
                        property bool swiping: false
                        property real swipeX: 0
                        readonly property int swipeGap: 16
                        function neighborPath(step) {
                            const i = developLayout.currentPhotoIndex + step
                            return developLayout.currentPhotoIndex >= 0 && i >= 0 && i < rawFilesModel.count ? rawFilesModel.get(i).path : ""
                        }
                        // step: 1 next, -1 previous, 0 back to this photo.
                        function settleSwipe(step) {
                            const path = step ? neighborPath(step) : ""
                            swipeSettle.step = path !== "" ? step : 0
                            swipeSettle.to = path !== "" ? -step * (rawViewport.width + swipeGap) : 0
                            swipeSettle.restart()
                        }
                        NumberAnimation {
                            id: swipeSettle
                            property int step: 0
                            target: viewportContainer
                            property: "swipeX"
                            duration: Theme.ms(220)
                            easing.type: Theme.easeMove
                            onFinished: {
                                if (step === 0) return
                                const path = viewportContainer.neighborPath(step)
                                window.navigateFilmstrip(step)
                                viewportContainer.swipeX = 0
                                photoCover.cover(path)
                            }
                        }
                        Image {
                            readonly property int step: viewportContainer.swipeX < 0 ? 1 : -1
                            x: rawViewport.x + viewportContainer.swipeX + step * (rawViewport.width + viewportContainer.swipeGap)
                            y: rawViewport.y
                            width: rawViewport.width
                            height: rawViewport.height
                            readonly property string path: viewportContainer.swiping || viewportContainer.swipeX !== 0 ? viewportContainer.neighborPath(step) : ""
                            visible: viewportContainer.swipeX !== 0 && path !== ""
                            source: path !== "" ? "image://thumbnail/" + path : ""
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            cache: false
                        }

                        RawViewport {
                            id: rawViewport
                            onLoadFailed: (error) => toaster.show("This photo cannot be opened. " + error, "error", 5000)
                            // Blur passes sample viewport captures: 1 / blurUnitSize (UV) is
                            // one image pixel at any zoom, so the preview's local-contrast
                            // radii match the export (ImageDeveloper, image pixels).
                            property size blurUnitSize: Qt.size(
                                width * Math.max(sourceWidth, 1) / Math.max(imageRect.width, 1),
                                height * Math.max(sourceHeight, 1) / Math.max(imageRect.height, 1))
                            anchors.fill: parent
                            anchors.margins: 2
                            anchors.bottomMargin: window.phoneLayout ? 2 : 38
                            source: AppState.currentImage
                            visible: true
                        }

                        // Timer to trigger denoise after interaction stops
                        Timer {
                            id: interactionDenoiseTimer
                            interval: 500 // Wait 500ms after last interaction
                            repeat: false
                            onTriggered: {
                                // The crop panel shows the unbaked image; a
                                // denoise started there would go stale on apply.
                                if (developLayout.activeSidebar !== 2 && rawViewport.denoiseEnabled && rawViewport.denoiseAmount > 0) {
                                    rawViewport.startAsyncDenoise(AppState.previewDenoiseFull, rawViewport.zoom, rawViewport.visibleImageRect());
                                }
                            }
                        }

                        // Timer to delay double-click zoom (allows detecting if user wants to pan instead)
                        Timer {
                            id: doubleClickZoomTimer
                            interval: 250
                            repeat: false
                            property real targetZoom: 1.0
                            onTriggered: {
                                rawViewport.zoom = targetZoom
                                interactionDenoiseTimer.restart()
                            }
                        }

                        // Edge-aware tone mask (16-bit a/b packed in R/G bytes,
                        // left half a, right half b): local tone mapping for the
                        // Highlights/Shadows/Whites/Blacks bands.
                        Image {
                            id: toneMaskImage
                            source: "image://tonemask/" + rawViewport.toneMaskVersion
                            visible: false
                            width: Math.max(3, rawViewport.toneMaskSize.width)
                            height: Math.max(1, rawViewport.toneMaskSize.height)
                            cache: false
                            smooth: false
                        }

                        Image {
                            id: toneLutImage
                            source: "image://tonelut/" + rawViewport.toneLutVersion
                            visible: false
                            width: 256; height: 1024
                            cache: false
                            smooth: false
                        }

                        // Brush masks: the local delta field for the shaders, the
                        // whole frame (level 0) and the visible part at screen
                        // resolution (level 1). Texture providers only (no size).
                        MaskTexture { id: maskBaseTexture; viewport: rawViewport; level: 0 }
                        MaskTexture { id: maskDetailTexture; viewport: rawViewport; level: 1 }

                        // Clipped transform container for visual rotation/flip
                        // (What shows the photo: the viewport itself only feeds these passes.)
                        Item {
                            id: shaderClip
                            anchors.fill: rawViewport
                            clip: true
                            // Phone: follows a sideways swipe; hidden under the moving thumbnail
                            // (photoCover) until it fades, so the photo never shows twice.
                            transform: Translate { x: viewportContainer.swipeX }
                            visible: !photoCover.hidesPhoto

                            ShaderEffect {
                                id: photon001LogPass
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: rawViewport
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property real exposure: rawViewport.exposure + rawViewport.baseExposure
                                property real temperature: rawViewport.isBitmapSource ? rawViewport.temperature : 0.0
                                property real tint: rawViewport.tint
                                property vector3d wbGain: rawViewport.whiteBalanceGains
                                property vector4d imageRect: Qt.vector4d(rawViewport.imageRect.x, rawViewport.imageRect.y, rawViewport.imageRect.width, rawViewport.imageRect.height)
                                property size viewportSize: Qt.size(rawViewport.width, rawViewport.height)
                                // Brush masks (MaskTexture): local slider deltas per pixel.
                                property variant maskBase: maskBaseTexture
                                property variant maskDetail: maskDetailTexture
                                property real maskActive: maskBaseTexture.active ? 1.0 : 0.0
                                property real maskDetailActive: maskDetailTexture.active ? 1.0 : 0.0
                                property real maskPlanes: maskBaseTexture.planes
                                property real maskDetailPlanes: maskDetailTexture.planes
                                property size maskGridSize: maskBaseTexture.gridSize
                                property size maskDetailGridSize: maskDetailTexture.gridSize
                                property vector4d maskBaseRoi: maskBaseTexture.roi
                                property vector4d maskDetailRoi: maskDetailTexture.roi
                                property vector4d maskSlotsA: maskBaseTexture.slotsA
                                property vector4d maskSlotsB: maskBaseTexture.slotsB
                                property vector4d maskDetailSlotsA: maskDetailTexture.slotsA
                                property vector4d maskDetailSlotsB: maskDetailTexture.slotsB
                                property vector4d maskSlotsC: maskBaseTexture.slotsC
                                property vector4d maskSlotsD: maskBaseTexture.slotsD
                                property vector4d maskDetailSlotsC: maskDetailTexture.slotsC
                                property vector4d maskDetailSlotsD: maskDetailTexture.slotsD
                                fragmentShader: "qrc:/Main/shaders/Photon001Log.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001GaussianSmallH
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: photon001LogPass
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(1.0, 0.0)
                                fragmentShader: "qrc:/Main/shaders/Photon001GaussianSmall.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001GaussianSmallV
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: photon001GaussianSmallH
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(0.0, 1.0)
                                fragmentShader: "qrc:/Main/shaders/Photon001GaussianSmall.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001GaussianBigH
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: photon001LogPass
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(1.0, 0.0)
                                fragmentShader: "qrc:/Main/shaders/Photon001GaussianBig.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001GaussianBigV
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: photon001GaussianBigH
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(0.0, 1.0)
                                fragmentShader: "qrc:/Main/shaders/Photon001GaussianBig.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001ColorFineH
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: rawViewport
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(1.0, 0.0)
                                property real coarse: 0.0
                                property real inputIsLinear: 0.0
                                fragmentShader: "qrc:/Main/shaders/Photon001ColorGaussian.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001ColorFineV
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: photon001ColorFineH
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(0.0, 1.0)
                                property real coarse: 0.0
                                property real inputIsLinear: 1.0
                                fragmentShader: "qrc:/Main/shaders/Photon001ColorGaussian.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001ColorCoarseH
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: rawViewport
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(1.0, 0.0)
                                property real coarse: 1.0
                                property real inputIsLinear: 0.0
                                fragmentShader: "qrc:/Main/shaders/Photon001ColorGaussian.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001ColorCoarseV
                                anchors.fill: parent
                                visible: false
                                property variant source: ShaderEffectSource {
                                    sourceItem: photon001ColorCoarseH
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property size sourceSize: rawViewport.blurUnitSize
                                property vector2d axis: Qt.vector2d(0.0, 1.0)
                                property real coarse: 1.0
                                property real inputIsLinear: 1.0
                                fragmentShader: "qrc:/Main/shaders/Photon001ColorGaussian.frag.qsb"
                            }

                            ShaderEffect {
                                id: photon001DeltaPass
                                anchors.fill: parent
                                visible: false
                                property variant logSource: ShaderEffectSource {
                                    sourceItem: photon001LogPass
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property variant gaussSmall: ShaderEffectSource {
                                    sourceItem: photon001GaussianSmallV
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property variant gaussBig: ShaderEffectSource {
                                    sourceItem: photon001GaussianBigV
                                    format: ShaderEffectSource.RGBA16F
                                    hideSource: true
                                    live: true
                                }
                                property real highlights: rawViewport.highlights
                                property real shadows: rawViewport.shadows
                                property real whites: rawViewport.whites
                                property real blacks: rawViewport.blacks
                                property real clarity: rawViewport.clarity
                                property real sceneWhite: rawViewport.sceneWhite
                                property real exposure: rawViewport.exposure + rawViewport.baseExposure
                                property real sceneDetailScale: rawViewport.sceneDetailScale
                                property real sceneHighlightPin: rawViewport.sceneHighlightPin
                                property real sceneCompression: rawViewport.sceneCompression
                                property real toneBandScale: rawViewport.toneBandScale
                                property variant toneMask: ShaderEffectSource {
                                    sourceItem: toneMaskImage
                                    textureSize: Qt.size(toneMaskImage.width, toneMaskImage.height)
                                    live: true
                                    hideSource: true
                                }
                                property vector4d imageRect: Qt.vector4d(rawViewport.imageRect.x, rawViewport.imageRect.y, rawViewport.imageRect.width, rawViewport.imageRect.height)
                                property size viewportSize: Qt.size(rawViewport.width, rawViewport.height)
                                property size maskSize: Qt.size(toneMaskImage.width / 3, toneMaskImage.height)
                                property vector4d maskRoi: Qt.vector4d(rawViewport.toneMaskRoi.x, rawViewport.toneMaskRoi.y, rawViewport.toneMaskRoi.width, rawViewport.toneMaskRoi.height)
                                // Brush masks (MaskTexture): local slider deltas per pixel.
                                property variant maskBase: maskBaseTexture
                                property variant maskDetail: maskDetailTexture
                                property real maskActive: maskBaseTexture.active ? 1.0 : 0.0
                                property real maskDetailActive: maskDetailTexture.active ? 1.0 : 0.0
                                property real maskPlanes: maskBaseTexture.planes
                                property real maskDetailPlanes: maskDetailTexture.planes
                                property size maskGridSize: maskBaseTexture.gridSize
                                property size maskDetailGridSize: maskDetailTexture.gridSize
                                property vector4d maskBaseRoi: maskBaseTexture.roi
                                property vector4d maskDetailRoi: maskDetailTexture.roi
                                property vector4d maskSlotsA: maskBaseTexture.slotsA
                                property vector4d maskSlotsB: maskBaseTexture.slotsB
                                property vector4d maskDetailSlotsA: maskDetailTexture.slotsA
                                property vector4d maskDetailSlotsB: maskDetailTexture.slotsB
                                property vector4d maskSlotsC: maskBaseTexture.slotsC
                                property vector4d maskSlotsD: maskBaseTexture.slotsD
                                property vector4d maskDetailSlotsC: maskDetailTexture.slotsC
                                property vector4d maskDetailSlotsD: maskDetailTexture.slotsD
                                fragmentShader: "qrc:/Main/shaders/Photon001Delta.frag.qsb"
                            }

                            ShaderEffect {
                                id: shaderFx
                                anchors.fill: parent

                                // Visual transforms: neutral when geometry is baked into pixels
                                transform: [
                                    Scale {
                                        origin.x: shaderFx.width / 2
                                        origin.y: shaderFx.height / 2
                                        xScale: (!rawViewport.geometryBaked && rawViewport.flipHorizontal) ? -1 : 1
                                        yScale: (!rawViewport.geometryBaked && rawViewport.flipVertical) ? -1 : 1
                                    },
                                    Rotation {
                                        origin.x: shaderFx.width / 2
                                        origin.y: shaderFx.height / 2
                                        angle: rawViewport.geometryBaked ? 0 : (rawViewport.orientationSteps * 90 + rawViewport.straightenAngle)
                                    }
                                ]

                            property variant source: ShaderEffectSource { 
                                sourceItem: rawViewport
                                    format: ShaderEffectSource.RGBA16F
                                hideSource: true
                                live: true
                            }
                            property variant toneLUT: ShaderEffectSource {
                                sourceItem: toneLutImage
                                textureSize: Qt.size(256, 1024)
                                live: true
                                hideSource: true
                            }
                            property variant photon001Delta: ShaderEffectSource {
                                sourceItem: photon001DeltaPass
                                format: ShaderEffectSource.RGBA16F
                                live: true
                                hideSource: true
                            }
                            property variant colorBlurFine: ShaderEffectSource {
                                sourceItem: photon001ColorFineV
                                format: ShaderEffectSource.RGBA16F
                                live: true
                                hideSource: true
                            }
                            property variant colorBlurCoarse: ShaderEffectSource {
                                sourceItem: photon001ColorCoarseV
                                format: ShaderEffectSource.RGBA16F
                                live: true
                                hideSource: true
                            }
                            property real toneCurveActive: rawViewport.toneCurveActive ? 1.0 : 0.0
                            property real showOriginal: window.showOriginal ? 1.0 : 0.0
                            property real baseExposure: rawViewport.baseExposure
                            property real compareMode: window.compareMode
                            property real splitPos: window.splitPos
                            property real lensActive: rawViewport.lensShader.active ? 1.0 : 0.0
                            property vector2d lensCenter: Qt.vector2d(rawViewport.lensShader.centerX || 0, rawViewport.lensShader.centerY || 0)
                            property real lensHalfShort: rawViewport.lensShader.halfShort || 0
                            property real lensHalfDiag: rawViewport.lensShader.halfDiag || 0
                            property real lensZoom: rawViewport.lensShader.zoom || 1
                            property real lensAmountDist: rawViewport.lensShader.amountDist || 0
                            property real lensAmountCa: rawViewport.lensShader.amountCa || 0
                            property real lensAmountVig: rawViewport.lensShader.amountVig || 0
                            property real lensDistModel: rawViewport.lensShader.distModel || 0
                            property real lensDistK0: rawViewport.lensShader.distK0 || 0
                            property real lensDistK1: rawViewport.lensShader.distK1 || 0
                            property real lensDistK2: rawViewport.lensShader.distK2 || 0
                            property real lensTcaModel: rawViewport.lensShader.tcaModel || 0
                            property real lensTcaVR: rawViewport.lensShader.tcaVR || 1
                            property real lensTcaCR: rawViewport.lensShader.tcaCR || 0
                            property real lensTcaBR: rawViewport.lensShader.tcaBR || 0
                            property real lensTcaVB: rawViewport.lensShader.tcaVB || 1
                            property real lensTcaCB: rawViewport.lensShader.tcaCB || 0
                            property real lensTcaBB: rawViewport.lensShader.tcaBB || 0
                            property real lensVigActive: rawViewport.lensShader.vigActive ? 1.0 : 0.0
                            property real lensVigK0: rawViewport.lensShader.vigK0 || 0
                            property real lensVigK1: rawViewport.lensShader.vigK1 || 0
                            property real lensVigK2: rawViewport.lensShader.vigK2 || 0
                            property real exposure: rawViewport.exposure + rawViewport.baseExposure
                            property real contrast: rawViewport.contrast
                            property real highlights: rawViewport.highlights
                            property real shadows: rawViewport.shadows
                            property real whites: rawViewport.whites
                            property real sceneWhite: rawViewport.sceneWhite
                            property real blacks: rawViewport.blacks
                            property real adaptation: rawViewport.adaptation
                            property real vibrance: rawViewport.vibrance
                            property real saturation: rawViewport.saturation
                            property real temperature: rawViewport.isBitmapSource ? rawViewport.temperature : 0.0
                            property real tint: rawViewport.tint
                            property vector3d wbGain: rawViewport.whiteBalanceGains
                            property vector3d calibRowR: rawViewport.calibRowR
                            property vector3d calibRowG: rawViewport.calibRowG
                            property vector3d calibRowB: rawViewport.calibRowB
                            property real calibShadowsTint: rawViewport.calibShadowsTint / 100.0
                            property real profileIndex: rawViewport.profileIndex
                            property real bwMixRed: rawViewport.bwMixRed
                            property real bwMixOrange: rawViewport.bwMixOrange
                            property real bwMixYellow: rawViewport.bwMixYellow
                            property real bwMixGreen: rawViewport.bwMixGreen
                            property real bwMixAqua: rawViewport.bwMixAqua
                            property real bwMixBlue: rawViewport.bwMixBlue
                            property real bwMixPurple: rawViewport.bwMixPurple
                            property real bwMixMagenta: rawViewport.bwMixMagenta
                            property real grainAmount: rawViewport.grainAmount
                            property real grainSize: rawViewport.grainSize
                            property real grainRoughness: rawViewport.grainRoughness
                            property real vignetteAmount: rawViewport.vignetteAmount
                            property real vignetteMidpoint: rawViewport.vignetteMidpoint
                            property real vignetteRoundness: rawViewport.vignetteRoundness
                            property real vignetteFeather: rawViewport.vignetteFeather
                            property vector4d imageRect: Qt.vector4d(rawViewport.imageRect.x, rawViewport.imageRect.y, rawViewport.imageRect.width, rawViewport.imageRect.height)
                            property size viewportSize: Qt.size(rawViewport.width, rawViewport.height)
                            property color backgroundColor: Theme.background
                            property real clarity: rawViewport.clarity
                            property real dehaze: rawViewport.dehaze
                            property real structure: rawViewport.structure
                            property real centre: rawViewport.centre
                            property real sharpness: rawViewport.sharpness
                            property real sharpenMask: rawViewport.sharpenMask
                            property real maskFeather: rawViewport.maskFeather
                            property real focusDetect: rawViewport.focusDetect
                            property real showSharpenMask: rawViewport.showSharpenMask ? 1.0 : 0.0
                            property size sourceSize: Qt.size(rawViewport.sourceWidth, rawViewport.sourceHeight)
                            property real isPreview: rawViewport.showingPreview ? 1.0 : 0.0
                            property int orientation: rawViewport.orientation

                            // HSL Panel
                            property real hslRedHue: rawViewport.hslRedHue
                            property real hslRedSaturation: rawViewport.hslRedSaturation
                            property real hslRedLuminance: rawViewport.hslRedLuminance
                            property real hslOrangeHue: rawViewport.hslOrangeHue
                            property real hslOrangeSaturation: rawViewport.hslOrangeSaturation
                            property real hslOrangeLuminance: rawViewport.hslOrangeLuminance
                            property real hslYellowHue: rawViewport.hslYellowHue
                            property real hslYellowSaturation: rawViewport.hslYellowSaturation
                            property real hslYellowLuminance: rawViewport.hslYellowLuminance
                            property real hslGreenHue: rawViewport.hslGreenHue
                            property real hslGreenSaturation: rawViewport.hslGreenSaturation
                            property real hslGreenLuminance: rawViewport.hslGreenLuminance
                            property real hslAquaHue: rawViewport.hslAquaHue
                            property real hslAquaSaturation: rawViewport.hslAquaSaturation
                            property real hslAquaLuminance: rawViewport.hslAquaLuminance
                            property real hslBlueHue: rawViewport.hslBlueHue
                            property real hslBlueSaturation: rawViewport.hslBlueSaturation
                            property real hslBlueLuminance: rawViewport.hslBlueLuminance
                            property real hslPurpleHue: rawViewport.hslPurpleHue
                            property real hslPurpleSaturation: rawViewport.hslPurpleSaturation
                            property real hslPurpleLuminance: rawViewport.hslPurpleLuminance
                            property real hslMagentaHue: rawViewport.hslMagentaHue
                            property real hslMagentaSaturation: rawViewport.hslMagentaSaturation
                            property real hslMagentaLuminance: rawViewport.hslMagentaLuminance
                            
                            // Color Grading
                            property real cgShadowsHue: rawViewport.cgShadowsHue
                            property real cgShadowsSaturation: rawViewport.cgShadowsSaturation
                            property real cgShadowsLuminance: rawViewport.cgShadowsLuminance
                            property real cgMidtonesHue: rawViewport.cgMidtonesHue
                            property real cgMidtonesSaturation: rawViewport.cgMidtonesSaturation
                            property real cgMidtonesLuminance: rawViewport.cgMidtonesLuminance
                            property real cgHighlightsHue: rawViewport.cgHighlightsHue
                            property real cgHighlightsSaturation: rawViewport.cgHighlightsSaturation
                            property real cgHighlightsLuminance: rawViewport.cgHighlightsLuminance
                            property real cgBalance: rawViewport.cgBalance
                            property real cgBlending: rawViewport.cgBlending
                            
                            // Brush masks (MaskTexture): local slider deltas per pixel.
                            property variant maskBase: maskBaseTexture
                            property variant maskDetail: maskDetailTexture
                            property real maskActive: maskBaseTexture.active ? 1.0 : 0.0
                            property real maskDetailActive: maskDetailTexture.active ? 1.0 : 0.0
                            property real maskPlanes: maskBaseTexture.planes
                            property real maskDetailPlanes: maskDetailTexture.planes
                            property size maskGridSize: maskBaseTexture.gridSize
                            property size maskDetailGridSize: maskDetailTexture.gridSize
                            property vector4d maskBaseRoi: maskBaseTexture.roi
                            property vector4d maskDetailRoi: maskDetailTexture.roi
                            property vector4d maskSlotsA: maskBaseTexture.slotsA
                            property vector4d maskSlotsB: maskBaseTexture.slotsB
                            property vector4d maskDetailSlotsA: maskDetailTexture.slotsA
                            property vector4d maskDetailSlotsB: maskDetailTexture.slotsB
                            property vector4d maskSlotsC: maskBaseTexture.slotsC
                            property vector4d maskSlotsD: maskBaseTexture.slotsD
                            property vector4d maskDetailSlotsC: maskDetailTexture.slotsC
                            property vector4d maskDetailSlotsD: maskDetailTexture.slotsD
                            property real maskOverlay: developLayout.maskOverlayVisible ? 1.0 : 0.0
                            property color maskOverlayColor: Theme.maskOverlay
                            property real visualizeSpots: developLayout.retouchActive && developLayout.spotTool.visualize ? 1.0 : 0.0
                            fragmentShader: "qrc:/Main/shaders/RawViewport.frag.qsb"
                            }
                        } // shaderClip

                        // --- Before/After compare overlay ---
                        Item {
                            anchors.fill: rawViewport
                            z: 50

                            Rectangle {
                                id: splitDivider
                                visible: window.compareMode === 1
                                x: Math.round(window.splitPos * parent.width) - 1
                                width: 2
                                height: parent.height
                                color: "white"
                                opacity: 0.85

                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 14
                                    height: 34
                                    radius: 7
                                    color: Qt.rgba(0, 0, 0, 0.55)
                                    border.color: "white"
                                    border.width: 1
                                }
                            }

                            MouseArea {
                                id: splitDragArea
                                visible: window.compareMode === 1
                                x: splitDivider.x - 10
                                width: 22
                                height: parent.height
                                cursorShape: Qt.SplitHCursor
                                preventStealing: true
                                onPositionChanged: function(mouse) {
                                    if (!pressed)
                                        return
                                    var px = x + mouse.x
                                    window.splitPos = Math.max(0.02, Math.min(0.98, px / parent.width))
                                }
                                onDoubleClicked: window.splitPos = 0.5
                            }

                            Rectangle {
                                visible: window.compareMode === 2
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.margins: 12
                                width: 62
                                height: 24
                                radius: 12
                                color: Qt.rgba(0, 0, 0, 0.6)
                                Text { anchors.centerIn: parent; text: "Before"; color: "white"; font: Theme.fontSmall }
                            }

                            Rectangle {
                                visible: window.compareMode === 2
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 12
                                width: 54
                                height: 24
                                radius: 12
                                color: Qt.rgba(0, 0, 0, 0.6)
                                Text { anchors.centerIn: parent; text: "After"; color: "white"; font: Theme.fontSmall }
                            }
                        }

                        // Crop overlay (axis-aligned, outside transform group)
                        CropOverlay {
                            id: cropOverlay
                            anchors.fill: rawViewport
                            viewport: rawViewport
                            active: developLayout.activeSidebar === 2
                            straightenToolActive: cropPanel.straightenToolActive
                            onStraightenFinished: {
                                cropPanel.straightenToolActive = false;
                                rawViewport.commitEdit();
                            }
                        }
                        Connections {
                            target: cropOverlay
                            function onDisplayRectChanged() {
                                if (developLayout.activeSidebar !== 2) return;
                                if (developLayout.adjustingCropZoom) return;
                                Qt.callLater(() => developLayout.fitCropViewport());
                            }
                        }
                        Connections {
                            target: rawViewport
                            function onStraightenAngleChanged() {
                                if (developLayout.activeSidebar !== 2) return;
                                Qt.callLater(() => developLayout.fitCropViewport());
                            }
                            function onOrientationStepsChanged() {
                                if (developLayout.activeSidebar !== 2) return;
                                Qt.callLater(() => developLayout.fitCropViewport());
                            }
                            function onFlipHorizontalChanged() {
                                if (developLayout.activeSidebar !== 2) return;
                                Qt.callLater(() => developLayout.fitCropViewport());
                            }
                            function onFlipVerticalChanged() {
                                if (developLayout.activeSidebar !== 2) return;
                                Qt.callLater(() => developLayout.fitCropViewport());
                            }
                        }

                        // Pipette mode belongs to the Edit panel and the plain view:
                        // other panels, another photo or a compare mode end it.
                        Connections {
                            target: rawViewport
                            function onPickingWhiteBalanceChanged() {
                                rawViewport.setPipetteCursor(interactionArea, rawViewport.pickingWhiteBalance)
                                if (!rawViewport.pickingWhiteBalance) return
                                window.showOriginal = false
                                window.compareMode = 0
                                wbLoupe.moveTo(interactionArea.mouseX, interactionArea.mouseY)
                            }
                            function onDisplayedColorSampled(color, hex) {
                                if (hex !== "") {  // "" = not readable this time: keep the last
                                    wbLoupe.sampleColor = color
                                    wbLoupe.sampleHex = hex
                                }
                                wbLoupe.samplePending = false
                                if (wbLoupe.resamplePending) {
                                    wbLoupe.resamplePending = false
                                    wbLoupe.requestSample()
                                }
                            }
                        }
                        Connections {
                            target: developLayout
                            function onActiveSidebarChanged() {
                                if (developLayout.activeSidebar !== 1) rawViewport.pickingWhiteBalance = false
                            }
                        }
                        Connections {
                            target: AppState
                            function onCurrentImageChanged() { rawViewport.pickingWhiteBalance = false }
                        }
                        Connections {
                            target: window
                            function onCompareModeChanged() { if (window.compareMode !== 0) rawViewport.pickingWhiteBalance = false }
                            function onShowOriginalChanged() { if (window.showOriginal) rawViewport.pickingWhiteBalance = false }
                        }

                        // Interaction Layer
                        MouseArea {
                            id: interactionArea
                            anchors.fill: rawViewport
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            scrollGestureEnabled: false
                            // Phones: the pinch must be able to take the first finger over.
                            preventStealing: !window.phoneLayout
                            
                            property point lastPos
                            property point startPos
                            property real pressTime: 0
                            property bool isDragging: false
                            // Phone, Adjust: holding the photo shows the original until released.
                            property bool holdingOriginal: false
                            pressAndHoldInterval: 700
                            onPressAndHold: {
                                // Not while the eye button shows the original (the release would end it).
                                if (window.phoneLayout && developLayout.activeSidebar === 1 && !isDragging
                                        && !rawViewport.pickingWhiteBalance && !window.showOriginal) {
                                    holdingOriginal = true
                                    window.showOriginal = true
                                }
                            }
                            // A pinch took the finger over: no swipe, no hold.
                            onCanceled: {
                                if (viewportContainer.swiping) {
                                    viewportContainer.swiping = false
                                    viewportContainer.settleSwipe(0)
                                }
                                if (holdingOriginal) { holdingOriginal = false; window.showOriginal = false }
                                isDragging = false
                                rawViewport.isPanning = false
                            }

                            // Touch: two fingers zoom and move the photo. Handlers see the
                            // touches before the MouseArea and only take two of them.
                            PinchHandler {
                                target: null
                                enabled: developLayout.activeSidebar !== 2
                                grabPermissions: PointerHandler.CanTakeOverFromAnything
                                property real startZoom: 1
                                property point lastCentroid
                                onActiveChanged: {
                                    if (active) {
                                        startZoom = rawViewport.zoom
                                        lastCentroid = centroid.position
                                        doubleClickZoomTimer.stop()
                                    } else {
                                        interactionDenoiseTimer.restart()
                                    }
                                }
                                onActiveScaleChanged: if (active) rawViewport.zoom = Math.max(0.1, Math.min(10.0, startZoom * activeScale))
                                onCentroidChanged: {
                                    if (!active) return
                                    const c = centroid.position
                                    if (rawViewport.zoom > 1.0)
                                        rawViewport.pan = Qt.point(rawViewport.pan.x + c.x - lastCentroid.x, rawViewport.pan.y + c.y - lastCentroid.y)
                                    lastCentroid = c
                                }
                            }
                            
                            onWheel: (wheel) => {
                                if (developLayout.activeSidebar === 2) {
                                    wheel.accepted = true;
                                    return;
                                }
                                wheel.accepted = true;
                                
                                var delta = wheel.angleDelta.y;
                                if (delta === 0) delta = wheel.pixelDelta.y * 5; // Scale pixelDelta appropriately
                                
                                // Apply smooth zoom factor
                                if (delta !== 0) {
                                    // Use a smaller base for touchpad precision if needed
                                    var factor = Math.pow(1.001, delta)
                                    rawViewport.zoom = Math.max(0.1, Math.min(10.0, rawViewport.zoom * factor))
                                    interactionDenoiseTimer.restart();
                                }
                            }
                            
                            onPressed: (mouse) => {
                                if (mouse.button === Qt.RightButton || rawViewport.pickingWhiteBalance)
                                    return;
                                lastPos = Qt.point(mouse.x, mouse.y)
                                startPos = Qt.point(mouse.x, mouse.y)
                                pressTime = Date.now()
                                isDragging = false
                            }
                            
                            onReleased: (mouse) => {
                                if (holdingOriginal) {
                                    holdingOriginal = false
                                    window.showOriginal = false
                                }
                                // Picking: the release sets the white point (also after a press-and-move,
                                // where no click comes: the area handles press-and-hold), then the pick ends.
                                if (rawViewport.pickingWhiteBalance) {
                                    if (mouse.button === Qt.LeftButton && containsMouse
                                            && rawViewport.applyWhiteBalanceAt(mouse.x, mouse.y, wbLoupe.sampleSize))
                                        rawViewport.pickingWhiteBalance = false
                                    return;
                                }
                                if (mouse.button !== Qt.LeftButton)
                                    return;
                                if (rawViewport.isPanning) {
                                    rawViewport.isPanning = false;
                                }
                                
                                if (isDragging) {
                                    interactionDenoiseTimer.restart();
                                    // Phone: a sideways swipe on the whole photo opens the next one:
                                    // past a quarter of the width, or a quick flick.
                                    const dx = mouse.x - startPos.x, dy = mouse.y - startPos.y
                                    const flick = Math.abs(dx) > 30 && Date.now() - pressTime < 250
                                    if (viewportContainer.swiping) {
                                        viewportContainer.swiping = false
                                        viewportContainer.settleSwipe(Math.abs(dx) > width / 4 || flick ? (dx < 0 ? 1 : -1) : 0)
                                    } else if (window.phoneLayout && rawViewport.zoom <= 1.0 && developLayout.activeSidebar !== 2
                                            && Math.abs(dx) > 80 && Math.abs(dx) > 2 * Math.abs(dy))
                                        window.navigateFilmstrip(dx < 0 ? 1 : -1)
                                }
                                isDragging = false;
                            }

                            onClicked: (mouse) => {
                                if (mouse.button !== Qt.RightButton || !AppState.currentImage)
                                    return;
                                if (AppState.selectedImages.indexOf(AppState.currentImage) === -1) {
                                    AppState.clearSelection()
                                    AppState.toggleSelection(AppState.currentImage)
                                }
                                window.contextMenuSourcePath = AppState.currentImage
                                var p = mapToItem(null, mouse.x, mouse.y)
                                developContextMenu.openAt(p.x, p.y)
                            }
                            
                            onDoubleClicked: (mouse) => {
                                if (developLayout.activeSidebar === 2 || rawViewport.pickingWhiteBalance) return;
                                // Cycle: 1.0 -> 2.0 -> 4.0 -> 1.0
                                // Delay zoom to allow detecting if user wants to pan instead
                                if (rawViewport.zoom < 1.0) doubleClickZoomTimer.targetZoom = 1.0;
                                else if (rawViewport.zoom < 2.0) doubleClickZoomTimer.targetZoom = 2.0;
                                else if (rawViewport.zoom < 4.0) doubleClickZoomTimer.targetZoom = 4.0;
                                else doubleClickZoomTimer.targetZoom = 1.0;
                                
                                doubleClickZoomTimer.restart()
                            }
                            
                            onPositionChanged: (mouse) => {
                                if (rawViewport.pickingWhiteBalance) {
                                    // No dragging in pipette mode: the loupe follows the cursor.
                                    wbLoupe.moveTo(mouse.x, mouse.y)
                                    return;
                                }
                                if (developLayout.activeSidebar === 2) return;
                                if (!(pressedButtons & Qt.LeftButton)) return;
                                if (pressed) {
                                    var dx = mouse.x - startPos.x;
                                    var dy = mouse.y - startPos.y;
                                    var dist = Math.sqrt(dx*dx + dy*dy);
                                    
                                    // Cancel double-click zoom if user starts moving (they want to pan)
                                    if (dist > 5) {
                                        doubleClickZoomTimer.stop()
                                    }
                                    
                                    if (dist > 10 && !isDragging) { // 10px threshold
                                        isDragging = true;
                                        if (rawViewport.zoom > 1.0) {
                                            rawViewport.isPanning = true;
                                        }
                                        // Phone: a mostly sideways drag carries the photo along.
                                        viewportContainer.swiping = window.phoneLayout && Theme.motion && rawViewport.zoom <= 1.0
                                            && developLayout.activeSidebar !== 2 && Math.abs(dx) > Math.abs(dy)
                                    }
                                    if (viewportContainer.swiping) {
                                        // No photo that way: it gives a little (a third of the drag).
                                        viewportContainer.swipeX = viewportContainer.neighborPath(dx < 0 ? 1 : -1) !== "" ? dx : dx / 3
                                    }

                                    if (isDragging && rawViewport.zoom > 1.0) {
                                        var delta = Qt.point(mouse.x - lastPos.x, mouse.y - lastPos.y)
                                        rawViewport.pan = Qt.point(rawViewport.pan.x + delta.x, rawViewport.pan.y + delta.y)
                                        lastPos = Qt.point(mouse.x, mouse.y)
                                    }
                                }
                            }
                        }

                        // Brush masks: painting and the brush cursor (Masks tab).
                        MaskOverlay {
                            anchors.fill: rawViewport
                            viewport: rawViewport
                            brush: developLayout.maskBrush
                            active: developLayout.masksActive && !window.showOriginal && window.compareMode === 0
                            spaceHeld: KeyTracker.spacePressed
                            altHeld: window.altKeyPressed
                        }
                        SpotOverlay {
                            anchors.fill: rawViewport
                            viewport: rawViewport
                            tool: developLayout.spotTool
                            active: developLayout.retouchActive && !window.showOriginal && window.compareMode === 0
                            spaceHeld: KeyTracker.spacePressed
                        }
                        MaskHandles {
                            anchors.fill: rawViewport
                            viewport: rawViewport
                            brush: developLayout.maskBrush
                            active: developLayout.masksActive && !window.showOriginal && window.compareMode === 0
                        }

                        Image {
                            id: previewImage
                            anchors.fill: rawViewport
                            anchors.margins: 2
                            source: rawViewport.previewPath ? "file://" + rawViewport.previewPath : ""
                            fillMode: Image.PreserveAspectFit
                            visible: rawViewport.isLoading && status === Image.Ready && !photoCover.hidesPhoto
                            z: 1
                            transform: Translate { x: viewportContainer.swipeX }  // with the photo it stands for
                            
                            opacity: visible ? 1.0 : 0.0
                            Behavior on opacity { NumberAnimation { duration: 250 } }
                        }

                        // White-balance picker loupe: what a click would set, and the
                        // rendered 10 x 10 pixels under the cursor with their dominant
                        // (median) colour. A square kept inside the viewport.
                        Item {
                            id: wbLoupe
                            readonly property int boxSize: 200
                            readonly property int gap: 18          // from the cursor
                            readonly property real sampleSize: 10  // viewport pixels
                            // Plain reals, not a point: the AOT-compiled functions
                            // crashed reading a point's x/y.
                            property real cursorX: 0
                            property real cursorY: 0
                            property var pick: ({ valid: false })
                            property color sampleColor: "transparent"
                            property string sampleHex: ""
                            property bool samplePending: false
                            property bool resamplePending: false

                            function moveTo(x, y) {
                                cursorX = x
                                cursorY = y
                                refresh()
                            }
                            function refresh() {
                                const p = rawViewport.whiteBalanceAt(cursorX, cursorY, sampleSize)
                                // Busy engine (a bake): keep the last values.
                                if (p.valid || !p.busy) pick = p
                                requestSample()
                            }
                            function requestSample() {
                                if (!visible) return
                                if (samplePending) { resamplePending = true; return }
                                samplePending = true
                                rawViewport.sampleDisplayedColor(loupeSource, cursorX, cursorY)
                            }
                            function signed(v) { return (v > 0 ? "+" : "") + Math.round(v) }

                            visible: rawViewport.pickingWhiteBalance && interactionArea.containsMouse && pick.valid === true
                            width: boxSize
                            height: boxSize
                            z: 20
                            // Below-right of the cursor; flipped to the other side near an
                            // edge; never outside the viewport.
                            x: rawViewport.x + Math.max(0, Math.min(rawViewport.width - width,
                                   cursorX + gap + width <= rawViewport.width ? cursorX + gap : cursorX - gap - width))
                            // Phones: above the finger, which would cover it.
                            y: rawViewport.y + Math.max(0, Math.min(rawViewport.height - height,
                                   window.phoneLayout ? (cursorY - 3 * gap - height >= 0 ? cursorY - 3 * gap - height : cursorY + 3 * gap)
                                   : cursorY + gap + height <= rawViewport.height ? cursorY + gap : cursorY - gap - height))
                            onVisibleChanged: if (visible) requestSample()

                            Rectangle {
                                anchors.fill: parent
                                radius: Theme.radiusLg
                                color: Theme.card
                                border.width: 1
                                border.color: Theme.border
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: Theme.spacingMd
                                spacing: Theme.spacingXs

                                // The rendered pixels under the cursor, magnified.
                                Item {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 110
                                    Layout.preferredHeight: 110
                                    ShaderEffectSource {
                                        id: loupeSource
                                        anchors.fill: parent
                                        sourceItem: shaderFx
                                        sourceRect: Qt.rect(wbLoupe.cursorX - wbLoupe.sampleSize / 2,
                                                            wbLoupe.cursorY - wbLoupe.sampleSize / 2,
                                                            wbLoupe.sampleSize, wbLoupe.sampleSize)
                                        textureSize: Qt.size(wbLoupe.sampleSize, wbLoupe.sampleSize)
                                        smooth: false
                                        hideSource: false
                                        live: wbLoupe.visible
                                    }
                                    Repeater {
                                        model: 9
                                        Rectangle {
                                            x: (index + 1) * 11
                                            width: 1
                                            height: 110
                                            color: Theme.background
                                            opacity: 0.35
                                        }
                                    }
                                    Repeater {
                                        model: 9
                                        Rectangle {
                                            y: (index + 1) * 11
                                            width: 110
                                            height: 1
                                            color: Theme.background
                                            opacity: 0.35
                                        }
                                    }
                                    Rectangle {
                                        anchors.fill: parent
                                        color: "transparent"
                                        border.width: 1
                                        border.color: Theme.border
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: Theme.spacingXs
                                    spacing: Theme.spacingSm
                                    Rectangle {
                                        Layout.preferredWidth: 14
                                        Layout.preferredHeight: 14
                                        radius: Theme.radiusSm / 2
                                        color: wbLoupe.sampleColor
                                        border.width: 1
                                        border.color: Theme.border
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: wbLoupe.sampleHex
                                        font.family: "monospace"
                                        font.pixelSize: Theme.fontSmall.pixelSize
                                        color: Theme.foreground
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    readonly property var p: wbLoupe.pick
                                    text: !p.valid ? "" : p.kelvinMode
                                          ? "Temperature  " + Math.round(p.fromKelvin) + " \u2192 " + Math.round(p.temperatureKelvin) + " K"
                                          : "Temperature  " + wbLoupe.signed(p.fromTemperature) + " \u2192 " + wbLoupe.signed(p.temperature)
                                    font: Theme.fontSmall
                                    color: p.clamped ? Theme.destructive : Theme.foreground
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    readonly property var p: wbLoupe.pick
                                    text: !p.valid ? "" : "Tint  " + wbLoupe.signed(p.fromTint) + " \u2192 " + wbLoupe.signed(p.tint)
                                    font: Theme.fontSmall
                                    color: p.clamped ? Theme.destructive : Theme.foreground
                                    elide: Text.ElideRight
                                }
                                Item { Layout.fillHeight: true }
                            }
                        }

                        // Before/After floating indicator
                        Rectangle {
                            id: beforeAfterToast
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 60
                            z: 10
                            width: toastText.implicitWidth + 24
                            height: toastText.implicitHeight + 12
                            radius: Theme.radius
                            color: Qt.rgba(0, 0, 0, 0.7)
                            opacity: 0
                            visible: opacity > 0

                            Text {
                                id: toastText
                                anchors.centerIn: parent
                                text: window.showOriginal ? "Before" : (window.compareMode === 1 ? "Split View" : (window.compareMode === 2 ? "Side by Side" : "After"))
                                color: "white"
                                font: Theme.fontMedium
                            }

                            OpacityAnimator on opacity { id: toastFadeIn; from: 0; to: 1; duration: 150; running: false }
                            OpacityAnimator on opacity { id: toastFadeOut; from: 1; to: 0; duration: 400; running: false }
                            Timer { id: toastHideTimer; interval: 800; onTriggered: toastFadeOut.start() }

                            Connections {
                                target: window
                                function onShowOriginalChanged() {
                                    toastFadeOut.stop();
                                    toastFadeIn.start();
                                    toastHideTimer.restart();
                                }
                                function onCompareModeChanged() {
                                    toastFadeOut.stop();
                                    toastFadeIn.start();
                                    toastHideTimer.restart();
                                }
                            }
                        }

                        // Vertical layouts (photo above the sheet): the histogram in the
                        // photo's top right corner (the panels leave it out there);
                        // hidden from the toolbar.
                        Rectangle {
                            visible: window.narrowLayout && window.histogramOverlay && !window.phoneLayout
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: 8
                            width: Math.min(168, parent.width * 0.45)
                            height: width * 0.55
                            z: 15
                            radius: 6
                            color: Theme.background
                            opacity: 0.85
                            border.color: Theme.border
                            Histogram {
                                anchors.fill: parent
                                anchors.margins: 4
                                histogramRed: rawViewport.histogramRed
                                histogramGreen: rawViewport.histogramGreen
                                histogramBlue: rawViewport.histogramBlue
                                histogramLuma: rawViewport.histogramLuma
                            }
                        }

                        // Bottom Toolbar (the phone has its top bar instead)
                        Rectangle {
                            visible: !window.phoneLayout
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: 36
                            color: Theme.background
                            opacity: 0.8
                            border.color: Theme.border
                            border.width: 0
                            
                            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.border }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: window.compactLayout ? 10 : 20
                                anchors.rightMargin: window.compactLayout ? 10 : 20
                                spacing: window.compactLayout ? 8 : 12

                                T.Button {
                                    visible: !window.tightToolbar  // phones: no room for the zoom slider
                                    icon.source: "qrc:/Main/assets/icons/search.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: Theme.mutedFg
                                    implicitWidth: 20
                                    implicitHeight: 20
                                    flat: true
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                PhotonSlider {
                                    id: zoomSlider
                                    visible: !window.tightToolbar
                                    Layout.preferredWidth: 200
                                    enabled: developLayout.activeSidebar !== 2
                                    opacity: enabled ? 1.0 : 0.5
                                    from: 0.1
                                    to: 10.0
                                    value: rawViewport.zoom
                                    defaultValue: 1.0
                                    onMoved: {
                                        rawViewport.zoom = value
                                        interactionDenoiseTimer.restart()
                                    }
                                    onDoubleClicked: {
                                        rawViewport.zoom = 1.0
                                        interactionDenoiseTimer.restart()
                                    }
                                }                                
                                EditableValueLabel {
                                    value: rawViewport.zoom * 100
                                    from: 10
                                    to: 1000
                                    suffix: "%"
                                    color: Theme.foreground
                                    font: Theme.fontSmall
                                    Layout.preferredWidth: 40
                                    onValueEdited: (v) => {
                                        rawViewport.zoom = v / 100
                                        interactionDenoiseTimer.restart()
                                    }
                                }
                                
                                Rectangle { width: 1; height: 20; color: Theme.border; Layout.leftMargin: 8; Layout.rightMargin: 8 }
                                T.Button {
                                    id: undoBtn
                                    icon.source: "qrc:/Main/assets/icons/undo.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: rawViewport.undo()
                                    flat: true
                                    enabled: rawViewport.canUndo
                                    opacity: enabled ? 1.0 : 0.3
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Undo"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                T.Button {
                                    id: redoBtn
                                    icon.source: "qrc:/Main/assets/icons/redo.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: rawViewport.redo()
                                    flat: true
                                    enabled: rawViewport.canRedo
                                    opacity: enabled ? 1.0 : 0.3
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Redo"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                T.Button {
                                    id: restoreBtn
                                    icon.source: "qrc:/Main/assets/icons/rotate-ccw.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: rawViewport.resetToOriginal()
                                    flat: true
                                    enabled: !rawViewport.isDefault
                                    opacity: enabled ? 1.0 : 0.3
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Restore to Original"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                T.Button {
                                    id: beforeAfterBtn
                                    icon.source: "qrc:/Main/assets/icons/eye.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: window.showOriginal ? Theme.accent : Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: window.toggleCompareOriginal()
                                    flat: true
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Before/After (B or \\)"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                T.Button {
                                    id: compareBtn
                                    icon.source: "qrc:/Main/assets/icons/compare.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: window.compareMode === 2 ? Theme.accent : Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: window.toggleCompareMode(2)
                                    flat: true
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Side by Side (Y)"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                T.Button {
                                    id: splitCompareBtn
                                    icon.source: "qrc:/Main/assets/icons/split.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: window.compareMode === 1 ? Theme.accent : Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: window.toggleCompareMode(1)
                                    flat: true
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Before/After Split (Shift+Y)"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                Item { Layout.fillWidth: true }

                                // Vertical layouts: the histogram over the photo.
                                T.Button {
                                    visible: window.narrowLayout
                                    icon.source: "qrc:/Main/assets/icons/histogram.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: window.histogramOverlay ? Theme.accent : Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: window.histogramOverlay = !window.histogramOverlay
                                    flat: true
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: window.histogramOverlay ? "Hide histogram" : "Show histogram"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                // The filmstrip.
                                T.Button {
                                    icon.source: "qrc:/Main/assets/icons/film.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: window.filmstripShown ? Theme.accent : Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: window.filmstripShown = !window.filmstripShown
                                    flat: true
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: window.filmstripShown ? "Hide filmstrip" : "Show filmstrip"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                // Focus mode: the panels hidden (Tab).
                                T.Button {
                                    icon.source: "qrc:/Main/assets/icons/maximize.svg"
                                    icon.width: 16
                                    icon.height: 16
                                    icon.color: window.focusMode ? Theme.accent : Theme.foreground
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    onClicked: window.toggleFocusMode()
                                    flat: true
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: window.focusMode ? "Show panels (Tab)" : "Hide panels (Tab)"
                                    display: T.AbstractButton.IconOnly
                                    padding: 0
                                    background: null
                                }

                                Text {
                                    visible: !window.tightToolbar
                                    text: AppState.currentImage !== "" ? AppState.photoName(AppState.currentImage) : "No file loaded"
                                    color: Theme.mutedFg
                                    font: Theme.fontSmall
                                    elide: Text.ElideMiddle
                                    Layout.maximumWidth: 260
                                }
                            }
                        }
                    }

                    // Narrow: drag to resize the sheet (double-click: a third).
                    Rectangle {
                        Layout.row: 1
                        Layout.column: 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: window.phoneLayout ? 24 : 18
                        visible: window.narrowLayout && !window.sideSheet && !window.focusMode && (!window.phoneLayout || developLayout.phoneSheetResizable)
                        color: Theme.background
                        Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.border }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 36; height: 4; radius: 2
                            color: sheetDrag.pressed ? Theme.foreground : Theme.mutedFg
                        }
                        MouseArea {
                            id: sheetDrag
                            anchors.fill: parent
                            cursorShape: Qt.SizeVerCursor
                            preventStealing: true
                            onPositionChanged: (mouse) => {
                                if (!pressed) return
                                if (window.phoneLayout) {
                                    // Phone: the sheet's top follows the finger, above the tool row.
                                    const bottom = toolCell.mapToItem(window, 0, toolCell.height).y
                                    const top = mapToItem(window, 0, mouse.y).y + height / 2
                                    window.phoneSheetFraction = Math.max(0.2, Math.min(0.75, (bottom - top) / window.height))
                                    return
                                }
                                // The sheet's top follows the finger (the tabs sit between the
                                // grabber and the sheet).
                                const y = mapToItem(window, 0, mouse.y).y
                                const sheetTop = y + height / 2 + 48
                                window.sheetFraction = Math.max(0.2, Math.min(0.7, (window.height - sheetTop) / window.height))
                            }
                            onDoubleClicked: if (window.phoneLayout) window.phoneSheetFraction = 0.45; else window.sheetFraction = 1 / 3
                        }
                    }

                            // The panels: a side column (wide) or the sheet (narrow). On phones the
                            // cell slides open and shut while the panels keep their size (no squeezing).
                            Item {
                                id: toolCell
                                readonly property real reveal: window.phoneLayout ? developLayout.phoneSheetReveal : 1
                                Layout.row: window.sideSheet ? 0 : window.narrowLayout ? 3 : 0
                                Layout.column: window.sideSheet || !window.narrowLayout ? 1 : 0
                                Layout.preferredWidth: window.sideSheet ? Math.round(window.sideSheetWidth * reveal)
                                                     : window.narrowLayout ? -1 : (window.width >= 1280 ? 320 : 280)
                                Layout.fillWidth: window.narrowLayout && !window.sideSheet
                                // A share of the window (Develop fills it), not of a layout: a size
                                // taken from the enclosing layout makes it rearrange recursively.
                                Layout.preferredHeight: window.sideSheet ? -1
                                                      : window.phoneLayout ? Math.round(developLayout.phoneSheetShownHeight * reveal)
                                                      : window.narrowLayout ? Math.round(window.height * window.sheetFraction) : -1
                                Layout.fillHeight: window.sideSheet || !window.narrowLayout
                                // Side sheet: its content stays above the home indicator, and
                                // under the Info / History switch (same cell, at the top).
                                Layout.bottomMargin: window.sideSheet ? window.safeBottom : 0
                                Layout.topMargin: window.sideSheet && infoHistorySwitch.visible ? 48 : 0
                                visible: !window.focusMode && (!window.phoneLayout || reveal > 0)
                                clip: true

                                StackLayout {
                                    id: toolStack
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    width: window.sideSheet ? window.sideSheetWidth : parent.width
                                    height: window.phoneLayout && !window.sideSheet ? developLayout.phoneSheetShownHeight : parent.height
                                    currentIndex: developLayout.activeSidebar
                                    // Phone: a new tool's panel fades in and rises a little.
                                    transform: Translate { id: toolStackShift }
                                    ParallelAnimation {
                                        id: toolSwitchAnimation
                                        NumberAnimation { target: toolStack; property: "opacity"; from: 0; to: 1; duration: Theme.ms(180) }
                                        NumberAnimation { target: toolStackShift; property: "y"; from: 8; to: 0; duration: Theme.ms(220); easing.type: Theme.easeMove }
                                    }
                                    onCurrentIndexChanged: if (window.phoneLayout && Theme.motion && developLayout.phoneSheetOpen) toolSwitchAnimation.restart()

                                    // 0: Metadata
                                    MetadataPanel {
                                        viewport: rawViewport
                                        viewTopPadding: 10
                                    }

                                    // 1: Edit (Current Development Tools); the ruler sheet on phones
                                    Loader {
                                        id: phoneAdjust
                                        sourceComponent: window.phoneLayout ? phoneAdjustComponent : developComponent
                                        Component {
                                            id: developComponent
                                            DevelopView {
                                                viewport: rawViewport
                                                viewTopPadding: 10
                                                maskAltPressed: window.altKeyPressed
                                                compact: window.narrowLayout
                                            }
                                        }
                                        Component {
                                            id: phoneAdjustComponent
                                            PhoneAdjustPanel { viewport: rawViewport; side: window.sideSheet }
                                        }
                                    }

                                    // 2: Crop
                                    CropPanel {
                                        id: cropPanel
                                        viewport: rawViewport
                                        viewTopPadding: 10
                                        onCropConfirmed: developLayout.activeSidebar = 1
                                        onCropDiscarded: developLayout.activeSidebar = 1
                                    }

                                    // 3: Lens
                                    LensPanel {
                                        viewport: rawViewport
                                        viewTopPadding: 10
                                    }

                                    // 4: Presets
                                    PresetPanel {
                                        viewport: rawViewport
                                        viewTopPadding: 10
                                        compact: window.narrowLayout
                                        onNotify: (message, type) => toaster.show(message, type)
                                    }

                                    // 5: Export
                                    ExportPanel {
                                        Layout.fillHeight: true
                                    }

                                    // 6: History
                                    HistoryPanel {
                                        viewport: rawViewport
                                        viewTopPadding: 10
                                    }

                                    // 7: Masks
                                    MasksPanel {
                                        viewport: rawViewport
                                        viewTopPadding: 10
                                        brush: developLayout.maskBrush
                                    }

                                    // 8: Spot removal
                                    RetouchPanel {
                                        viewport: rawViewport
                                        viewTopPadding: 10
                                        tool: developLayout.spotTool
                                    }
                                }
                            }

                            // The section switcher: a 48 px rail (wide) or a row of
                            // tabs that scrolls sideways when it does not fit (narrow).
                            Rectangle {
                                Layout.row: window.narrowLayout ? 2 : 0
                                Layout.column: window.narrowLayout ? 0 : 2
                                Layout.preferredWidth: window.narrowLayout ? -1 : 48
                                Layout.fillWidth: window.narrowLayout
                                Layout.preferredHeight: window.narrowLayout ? 48 : -1
                                Layout.fillHeight: !window.narrowLayout
                                visible: !window.focusMode && !window.phoneLayout
                                color: Theme.background

                                Rectangle {
                                    width: window.narrowLayout ? parent.width : 1
                                    height: window.narrowLayout ? 1 : parent.height
                                    color: Theme.border
                                    z: 1
                                }

                                Flickable {
                                    id: railFlick
                                    anchors.fill: parent
                                    anchors.topMargin: window.narrowLayout ? 0 : 10
                                    clip: true
                                    // Scrolls when the tools do not fit: sideways (narrow), or
                                    // down the rail on short windows (phones in landscape).
                                    interactive: window.narrowLayout ? contentWidth > width : contentHeight > height
                                    flickableDirection: window.narrowLayout ? Flickable.HorizontalFlick : Flickable.VerticalFlick
                                    contentWidth: railGrid.width
                                    contentHeight: railGrid.height

                                GridLayout {
                                    id: railGrid
                                    flow: window.narrowLayout ? GridLayout.LeftToRight : GridLayout.TopToBottom
                                    rows: window.narrowLayout ? 1 : 32
                                    columns: window.narrowLayout ? 32 : 1
                                    rowSpacing: 0
                                    columnSpacing: 0
                                    width: window.narrowLayout ? Math.max(railFlick.width, implicitWidth) : railFlick.width
                                    height: window.narrowLayout ? railFlick.height : Math.max(railFlick.height, implicitHeight)

                                    // Mode Buttons
                                    property var modes: [
                                        { icon: "info", index: 0, tooltip: "Metadata" },
                                        { icon: "gear", index: 1, tooltip: "Edit" },
                                        { icon: "crop", index: 2, tooltip: "Crop" },
                                        { icon: "brush", index: 7, tooltip: "Masks (K)" },
                                        { icon: "bandage", index: 8, tooltip: "Spot removal (H)" },
                                        { icon: "telescope", index: 3, tooltip: "Lens" },
                                        { icon: "bookmark", index: 4, tooltip: "Presets" },
                                        { icon: "download", index: 5, tooltip: "Export" },
                                        { icon: "history", index: 6, tooltip: "History" }
                                    ]

                                    Repeater {
                                        model: railGrid.modes
                                        T.Button {
                                            Layout.preferredWidth: 48
                                            Layout.preferredHeight: 48
                                            flat: true
                                            onClicked: developLayout.openTool(modelData.index)
                                            
                                            icon.source: "qrc:/Main/assets/icons/" + modelData.icon + ".svg"
                                            icon.color: Theme.foreground
                                            icon.width: 20
                                            icon.height: 20
                                            display: T.AbstractButton.IconOnly

                                            background: Rectangle {
                                                color: (developLayout.activeSidebar === modelData.index) ? Theme.secondary : "transparent"
                                                Rectangle {
                                                    x: window.narrowLayout ? (parent.width - width) / 2 : parent.width - width
                                                    y: window.narrowLayout ? parent.height - height : (parent.height - height) / 2
                                                    width: window.narrowLayout ? 24 : 2
                                                    height: window.narrowLayout ? 2 : 24
                                                    color: Theme.accent
                                                    visible: developLayout.activeSidebar === modelData.index
                                                }
                                            }
                                            
                                            T.ToolTip.visible: hovered
                                            T.ToolTip.text: modelData.tooltip
                                        }
                                    }

                                    Item {
                                        Layout.fillHeight: !window.narrowLayout
                                        Layout.fillWidth: window.narrowLayout
                                    }

                                    // Upload photos from the remote device into the open folder.
                                    T.Button {
                                        visible: RemoteSession.active
                                        Layout.preferredWidth: 48
                                        Layout.preferredHeight: 48
                                        flat: true
                                        onClicked: RemoteSession.showUpload()
                                        icon.source: "qrc:/Main/assets/icons/upload.svg"
                                        icon.color: Theme.foreground
                                        icon.width: 20
                                        icon.height: 20
                                        display: T.AbstractButton.IconOnly
                                        T.ToolTip.visible: hovered
                                        T.ToolTip.text: "Upload photos"
                                    }

                                    // The project's Export folder, in the remote device's browser.
                                    T.Button {
                                        visible: RemoteSession.active
                                        Layout.preferredWidth: 48
                                        Layout.preferredHeight: 48
                                        flat: true
                                        onClicked: RemoteSession.showExports()
                                        icon.source: "qrc:/Main/assets/icons/folder.svg"
                                        icon.color: Theme.foreground
                                        icon.width: 20
                                        icon.height: 20
                                        display: T.AbstractButton.IconOnly
                                        T.ToolTip.visible: hovered
                                        T.ToolTip.text: "Exports"
                                    }

                                    // Global Navigation
                                    T.Button {
                                        Layout.preferredWidth: 48
                                        Layout.preferredHeight: 48
                                        flat: true
                                        onClicked: AppState.setCurrentView(AppState.ViewState.Library)
                                        icon.source: "qrc:/Main/assets/icons/library.svg"
                                        icon.color: Theme.foreground
                                        icon.width: 20
                                        icon.height: 20
                                        display: T.AbstractButton.IconOnly
                                        T.ToolTip.visible: hovered
                                        T.ToolTip.text: "Back to Library"
                                    }

                                    T.Button {
                                        Layout.preferredWidth: 48
                                        Layout.preferredHeight: 48
                                        flat: true
                                        onClicked: AppState.setCurrentView(AppState.ViewState.Settings)
                                        icon.source: "qrc:/Main/assets/icons/settings.svg"
                                        icon.color: Theme.foreground
                                        icon.width: 20
                                        icon.height: 20
                                        display: T.AbstractButton.IconOnly
                                        T.ToolTip.visible: hovered
                                        T.ToolTip.text: "Settings"
                                    }
                                }
                                }
                            }

                            // Phone: Info and History share one sheet, switched here.
                            RowLayout {
                                id: infoHistorySwitch
                                visible: window.phoneLayout && developLayout.phoneSheetOpen
                                         && (developLayout.activeSidebar === 0 || developLayout.activeSidebar === 6)
                                Layout.row: window.sideSheet ? 0 : 2
                                Layout.column: window.sideSheet ? 1 : 0
                                Layout.preferredWidth: window.sideSheet ? window.sideSheetWidth : -1
                                Layout.alignment: Qt.AlignTop
                                Layout.fillWidth: !window.sideSheet
                                Layout.fillHeight: false  // its buttons fill it; the row stays 48
                                Layout.preferredHeight: 48
                                spacing: 0
                                Repeater {
                                    model: [{ label: "Info", index: 0 }, { label: "History", index: 6 }]
                                    T.AbstractButton {
                                        required property var modelData
                                        readonly property bool current: developLayout.activeSidebar === modelData.index
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 1  // equal halves
                                        Layout.fillHeight: true
                                        onClicked: developLayout.activeSidebar = modelData.index
                                        contentItem: Text {
                                            text: parent.modelData.label
                                            font: parent.current ? Theme.fontMedium : Theme.fontRegular
                                            color: parent.current ? Theme.foreground : Theme.mutedFg
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                        background: Rectangle {
                                            color: Theme.surface
                                            Rectangle {
                                                visible: parent.parent.current
                                                anchors.bottom: parent.bottom
                                                width: parent.width; height: 2
                                                color: Theme.accent
                                            }
                                        }
                                    }
                                }
                            }

                            // Phone: the tools, with labels; tapping the open one closes
                            // its sheet. Crop hides them (it has Cancel and Done).
                            Rectangle {
                                // Side sheet: a column at the right edge, the labels upright.
                                visible: window.phoneLayout && developLayout.activeSidebar !== 2
                                Layout.row: window.sideSheet ? 0 : 4
                                Layout.column: window.sideSheet ? 2 : 0
                                Layout.fillWidth: !window.sideSheet
                                Layout.fillHeight: window.sideSheet
                                Layout.preferredWidth: window.sideSheet ? 76 : -1
                                Layout.preferredHeight: window.sideSheet ? -1 : 60 + window.barInset
                                color: Theme.background
                                Rectangle { width: window.sideSheet ? 1 : parent.width; height: window.sideSheet ? parent.height : 1; color: Theme.border }
                                GridLayout {
                                    anchors.fill: parent
                                    anchors.topMargin: window.sideSheet ? 0 : 2
                                    anchors.leftMargin: window.sideSheet ? 2 : 0
                                    anchors.bottomMargin: window.sideSheet ? window.safeBottom : window.barInset
                                    columns: window.sideSheet ? 1 : 6
                                    rowSpacing: 0
                                    columnSpacing: 0
                                    Repeater {
                                        model: [
                                            { icon: "sliders-horizontal", label: "Adjust", index: 1 },
                                            { icon: "crop", label: "Crop", index: 2 },
                                            { icon: "layers", label: "Masks", index: 7 },
                                            { icon: "bandage", label: "Heal", index: 8 },
                                            { icon: "sparkles", label: "Presets", index: 4 },
                                            { icon: "share-2", label: "Export", index: 5 }
                                        ]
                                        PhoneIconButton {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            showLabel: true
                                            iconName: modelData.icon
                                            label: modelData.label
                                            highlighted: developLayout.phoneSheetOpen && developLayout.activeSidebar === modelData.index
                                            onClicked: {
                                                if (highlighted) developLayout.phoneSheetOpen = false
                                                else developLayout.openTool(modelData.index)
                                            }
                                        }
                                    }
                                }
                            }
                }

                // Filmstrip
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 120
                    // Not in the phone UI (phones and tablets): no button there, photos are swiped.
                    visible: !window.focusMode && window.filmstripShown && !window.phoneLayout
                    color: Theme.background
                    border.color: Theme.border
                    border.width: 0
                    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.border }

                    ListView {
                        id: filmstripList
                        anchors.fill: parent
                        orientation: ListView.Horizontal
                        property real thumbWidth: 150
                        property real thumbSpacing: 10
                        spacing: thumbSpacing
                        model: rawFilesModel
                        T.ScrollBar.horizontal: PhotonScrollBar { orientation: Qt.Horizontal }

                        // Mouse wheel scrolls the filmstrip horizontally.
                        // Delegates have a fixed size, so the exact content
                        // width is derived from the current model count (never
                        // stale after an auto-refresh). The content starts at
                        // originX, not 0, once items were removed.
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.NoButton // Pass clicks to delegates
                            onWheel: (wheel) => {
                                var delta = wheel.angleDelta.y + wheel.angleDelta.x;
                                if (delta !== 0) {
                                    var count = filmstripList.count;
                                    var contentW = count > 0
                                        ? count * (filmstripList.thumbWidth + filmstripList.thumbSpacing)
                                          - filmstripList.thumbSpacing
                                        : 0;
                                    var minX = filmstripList.originX;
                                    var maxX = minX + Math.max(0, contentW - filmstripList.width);
                                    filmstripList.contentX =
                                        Math.max(minX, Math.min(maxX, filmstripList.contentX - delta));
                                    wheel.accepted = true;
                                } else {
                                    wheel.accepted = false;
                                }
                            }
                        }

                        delegate: Rectangle {
                            width: filmstripList.thumbWidth
                            height: 100
                            anchors.verticalCenter: parent.verticalCenter
                            color: Theme.secondary
                            radius: Theme.radiusSm
                            
                            property bool isSelected: (model && model.path) ? AppState.selectedImages.indexOf(model.path) !== -1 : false
                            property int itemRating: (model && typeof model.rating !== 'undefined') ? model.rating : 0
                            // Reloads the thumbnail when its edited preview is rendered again.
                            property int thumbRevision: 0
                            Connections {
                                target: thumbnailProvider
                                function onThumbnailChanged(path) { if (model && path === model.path) thumbRevision++ }
                            }

                            border.color: AppState.currentImage === (model ? model.path : "") ? Theme.primary : (isSelected ? Theme.accent : "transparent")
                            border.width: (AppState.currentImage === (model ? model.path : "") || isSelected) ? 2 : 0
                            
                            Image {
                                id: filmstripThumbnail
                                anchors.fill: parent
                                anchors.margins: 4
                                fillMode: Image.PreserveAspectFit
                                source: (model && model.path) ? ("image://thumbnail/" + model.path + "?rev=" + thumbRevision) : ""
                                asynchronous: true
                                retainWhileLoading: true
                                // The provider caches in memory; QML's own cache would keep a stale
                                // thumbnail for "?rev=0" when the delegate is recreated.
                                cache: false
                                visible: status === Image.Ready || (status === Image.Loading && thumbRevision > 0)
                                
                                Text {
                                    anchors.centerIn: parent
                                    text: "RAW"
                                    color: Theme.mutedFg
                                    font: Theme.fontSmall
                                    visible: filmstripThumbnail.status !== Image.Ready
                                }
                            }

                            // Selection overlay
                            Rectangle {
                                anchors.fill: parent
                                color: Theme.accent
                                opacity: 0.1
                                visible: isSelected
                            }

                            // Rating dots
                            Rectangle {
                                anchors.bottom: parent.bottom
                                anchors.left: parent.left
                                anchors.topMargin: 2
                                anchors.bottomMargin: 4
                                anchors.leftMargin: 2
                                radius: 5
                                color: Theme.foreground
                            
                                Row {
                                    spacing: 1
                                    Repeater {
                                        model: itemRating
                                        PhotonIcon {
                                            name: "star-filled"
                                            size: 8
                                            color: Theme.accent
                                        }
                                    }
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: (mouse) => {
                                    if (!model || !model.path) return;
                                    if (mouse.button === Qt.LeftButton) {
                                        if (mouse.modifiers & Qt.ControlModifier) {
                                            AppState.toggleSelection(model.path)
                                        } else if (mouse.modifiers & Qt.ShiftModifier) {
                                            AppState.selectRange(model.path, window.getAllPaths())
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
                                        window.contextMenuSourcePath = model.path
                                        var p = mapToItem(null, mouse.x, mouse.y)
                                        developContextMenu.popup()
                                    }
                                }
                            }
                        }
                        leftMargin: 20
                        rightMargin: 20
                    }
                }
            }

            // 3: Settings View
            SettingView {
                anchors.fill: parent
                visible: mainStack.shows(3)
                z: mainStack.viewZ(3)
                opacity: mainStack.viewOpacity(3)
                transform: Translate { x: mainStack.viewX(3) }
                viewTopPadding: window.phoneLayout ? 40 : window.showTopbar ? 80 : 20
            }

            // 4: Phone home (albums), in place of Welcome
            PhoneAlbumsView {
                anchors.fill: parent
                visible: mainStack.shows(4)
                z: mainStack.viewZ(4)
                opacity: mainStack.viewOpacity(4)
                transform: Translate { x: mainStack.viewX(4) }
            }

            // The photo's thumbnail standing in for it while it moves: from its square
            // in the album into Develop and back, and onto the next photo after a swipe.
            // It stays over the photo until Develop has drawn it (isLoading ends).
            Image {
                id: photoCover
                z: 3
                visible: false
                fillMode: Image.PreserveAspectCrop
                cache: false
                property rect fromRect
                property rect toRect
                // Follows the view transition while it runs.
                property bool flying: false
                readonly property real t: flying ? mainStack.progress : 1
                property bool waitForPhoto: false
                readonly property bool hidesPhoto: visible && waitForPhoto && !coverFade.running
                // Moves with a swipe that starts while it still covers the photo.
                transform: Translate { x: photoCover.flying ? 0 : viewportContainer.swipeX }
                x: fromRect.x + (toRect.x - fromRect.x) * t
                y: fromRect.y + (toRect.y - fromRect.y) * t
                width: fromRect.width + (toRect.width - fromRect.width) * t
                height: fromRect.height + (toRect.height - fromRect.height) * t

                // Where Develop draws the photo: the thumbnail's shape fitted in the viewport.
                function photoRect() {
                    const a = implicitHeight > 0 ? implicitWidth / implicitHeight : 1.5
                    const w = rawViewport.width, h = rawViewport.height
                    void developLayout.width  // the viewport moves with the layout too
                    let fw = w, fh = w / a
                    if (fh > h) { fh = h; fw = h * a }
                    return rawViewport.mapToItem(mainStack, (w - fw) / 2, (h - fh) / 2, fw, fh)
                }
                function show(path) {
                    coverFade.stop()
                    coverTimeout.stop()
                    source = "image://thumbnail/" + path
                    opacity = 1
                    visible = true
                }
                function flyIn() {
                    const from = libraryView.thumbRect(AppState.currentImage, mainStack, false)
                    if (!from) return
                    show(AppState.currentImage)
                    fromRect = from
                    // Followed: Develop may only now be laid out (the first photo opened).
                    toRect = Qt.binding(() => photoRect())
                    waitForPhoto = true
                    flying = true
                }
                function flyOut() {
                    const path = AppState.currentImage
                    const to = libraryView.thumbRect(path, mainStack, true)
                    if (!to) return
                    show(path)
                    fromRect = photoRect()
                    toRect = to
                    waitForPhoto = false
                    flying = true
                }
                // Swipe: the next photo's thumbnail where Develop will draw it.
                function cover(path) {
                    show(path)
                    fromRect = toRect = photoRect()
                    waitForPhoto = true
                    landed()
                }
                function landed() {
                    flying = false
                    if (!visible) return
                    if (!waitForPhoto) hide()
                    else if (!rawViewport.isLoading) reveal()
                    else coverTimeout.restart()
                }
                function reveal() {
                    coverTimeout.stop()
                    coverFade.restart()
                }
                function hide() {
                    coverFade.stop()
                    coverTimeout.stop()
                    visible = false
                    flying = false
                    waitForPhoto = false
                    source = ""
                }
                Connections {
                    target: rawViewport
                    enabled: photoCover.visible && photoCover.waitForPhoto && !photoCover.flying
                    function onIsLoadingChanged() { if (!rawViewport.isLoading) photoCover.reveal() }
                }
                // A photo that takes long to open: Develop shows its own progress.
                Timer { id: coverTimeout; interval: 1500; onTriggered: photoCover.reveal() }
                NumberAnimation {
                    id: coverFade
                    target: photoCover
                    property: "opacity"
                    to: 0
                    duration: Theme.ms(150)
                    onFinished: photoCover.hide()
                }
            }
        }

        // Phone: Settings' top bar (the floating bar is not used on phones).
        RowLayout {
            visible: window.phoneLayout && AppState.currentView === AppState.ViewState.Settings
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 4
            height: 52
            z: 1001
            PhoneIconButton {
                iconName: "chevron-left"
                label: "Back"
                onClicked: AppState.setCurrentView(AppState.currentFolder !== "" ? AppState.ViewState.Library : AppState.ViewState.Welcome)
            }
            Text { Layout.fillWidth: true; text: "Settings"; font: Theme.fontTitle; color: Theme.foreground }
        }

        // --- Floating Top Bar ---
        Rectangle {
            id: topbar
            width: parent.width - 32
            height: 64
            anchors.top: parent.top
            anchors.topMargin: window.showTopbar ? 16 : -height - 20
            anchors.horizontalCenter: parent.horizontalCenter
            color: Theme.background // Semi-transparent background
            radius: Theme.radiusLg
            border.color: Theme.border
            border.width: 1
            visible: AppState.currentView !== AppState.ViewState.Welcome && AppState.currentView !== AppState.ViewState.Develop
                     && !window.phoneLayout
            z: 1001

            // Hide topbar when mouse leaves it in Develop view
            MouseArea {
                id: topbarMouseArea
                anchors.fill: parent
                hoverEnabled: true
                onExited: {
                    if (AppState.currentView === AppState.ViewState.Develop && !topbarHoverArea.containsMouse) {
                        window.showTopbar = false
                    }
                }
                // Allow events to pass through to buttons
                propagateComposedEvents: true
                onPressed: (mouse) => mouse.accepted = false
                onReleased: (mouse) => mouse.accepted = false
                onClicked: (mouse) => mouse.accepted = false
            }

            // Add a subtle drop shadow
            layer.enabled: true
            
            Behavior on anchors.topMargin {
                NumberAnimation { duration: 300; easing.type: Easing.OutQuint }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 12
                spacing: 20

                // Logo and Name
                RowLayout {
                    spacing: 12
                    Rectangle {
                        width: 32; height: 32; radius: 6
                        // color: Theme.foreground
                        Image {
                            source: "qrc:/Main/assets/icons/photon.png"
                            anchors.fill: parent
                        }
                        // Text { anchors.centerIn: parent; text: "P"; color: Theme.background; font.bold: true }
                    }
                    Text {
                        visible: !window.compactLayout
                        text: "PHOTON"
                        font.pixelSize: 18
                        font.bold: true
                        font.letterSpacing: 1
                        color: Theme.foreground
                    }
                }

                Item { Layout.fillWidth: true }

                // Navigation Controls
                RowLayout {
                    spacing: window.compactLayout ? 2 : 4

                    // Home button to return to Welcome view
                    PhotonButton {
                        text: "Home"
                        icon.source: "qrc:/Main/assets/icons/home.svg"
                        icon.color: Theme.foreground
                        icon.width: 18; icon.height: 18
                        variantOutline: true
                        onClicked: AppState.setCurrentView(AppState.ViewState.Welcome)
                        Layout.preferredWidth: window.compactLayout ? 40 : window.narrowLayout ? 44 : Math.max(120, implicitWidth)
                        display: window.narrowLayout ? T.AbstractButton.IconOnly : T.AbstractButton.TextBesideIcon
                        T.ToolTip.visible: window.narrowLayout && hovered
                        T.ToolTip.text: text
                    }
                    
                    PhotonButton {
                        text: "Library"
                        icon.source: "qrc:/Main/assets/icons/library.svg"
                        icon.color: AppState.currentView === AppState.ViewState.Library ? Theme.background : Theme.foreground
                        icon.width: 18; icon.height: 18
                        Layout.preferredWidth: window.compactLayout ? 40 : window.narrowLayout ? 44 : Math.max(120, implicitWidth)
                        display: window.narrowLayout ? T.AbstractButton.IconOnly : T.AbstractButton.TextBesideIcon
                        T.ToolTip.visible: window.narrowLayout && hovered
                        T.ToolTip.text: text
                        onClicked: AppState.setCurrentView(AppState.ViewState.Library)
                        variantOutline: AppState.currentView !== AppState.ViewState.Library
                        
                        Rectangle {
                            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width * 0.4; height: 2; color: Theme.accent
                            visible: AppState.currentView === AppState.ViewState.Library
                        }
                    }

                    PhotonButton {
                        text: "Develop"
                        icon.source: "qrc:/Main/assets/icons/tube.svg"
                        icon.color: Theme.foreground
                        icon.width: 18; icon.height: 18
                        Layout.preferredWidth: window.compactLayout ? 40 : window.narrowLayout ? 44 : Math.max(120, implicitWidth)
                        display: window.narrowLayout ? T.AbstractButton.IconOnly : T.AbstractButton.TextBesideIcon
                        T.ToolTip.visible: window.narrowLayout && hovered
                        T.ToolTip.text: text
                        onClicked: AppState.setCurrentView(AppState.ViewState.Develop)
                        variantOutline: AppState.currentView !== AppState.ViewState.Develop

                        Rectangle {
                            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width * 0.4; height: 2; color: Theme.accent
                            visible: AppState.currentView === AppState.ViewState.Develop
                        }
                    }

                    // Upload photos from the remote device into the open folder.
                    PhotonButton {
                        visible: RemoteSession.active
                        text: "Upload"
                        icon.source: "qrc:/Main/assets/icons/upload.svg"
                        icon.color: Theme.foreground
                        icon.width: 18; icon.height: 18
                        Layout.preferredWidth: window.compactLayout ? 40 : window.narrowLayout ? 44 : Math.max(120, implicitWidth)
                        display: window.narrowLayout ? T.AbstractButton.IconOnly : T.AbstractButton.TextBesideIcon
                        T.ToolTip.visible: window.narrowLayout && hovered
                        T.ToolTip.text: text
                        variantOutline: true
                        onClicked: RemoteSession.showUpload()
                    }

                    // The project's Export folder, in the remote device's browser.
                    PhotonButton {
                        visible: RemoteSession.active
                        text: "Exports"
                        icon.source: "qrc:/Main/assets/icons/folder.svg"
                        icon.color: Theme.foreground
                        icon.width: 18; icon.height: 18
                        Layout.preferredWidth: window.compactLayout ? 40 : window.narrowLayout ? 44 : Math.max(120, implicitWidth)
                        display: window.narrowLayout ? T.AbstractButton.IconOnly : T.AbstractButton.TextBesideIcon
                        T.ToolTip.visible: window.narrowLayout && hovered
                        T.ToolTip.text: text
                        variantOutline: true
                        onClicked: RemoteSession.showExports()
                    }

                    PhotonButton {
                        text: "Settings"
                        icon.source: "qrc:/Main/assets/icons/settings.svg"
                        icon.color: AppState.currentView === AppState.ViewState.Settings ? Theme.background : Theme.foreground
                        icon.width: 18; icon.height: 18
                        Layout.preferredWidth: window.compactLayout ? 40 : window.narrowLayout ? 44 : Math.max(120, implicitWidth)
                        display: window.narrowLayout ? T.AbstractButton.IconOnly : T.AbstractButton.TextBesideIcon
                        T.ToolTip.visible: window.narrowLayout && hovered
                        T.ToolTip.text: text
                        onClicked: AppState.setCurrentView(AppState.ViewState.Settings)
                        variantOutline: AppState.currentView !== AppState.ViewState.Settings

                        Rectangle {
                            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width * 0.4; height: 2; color: Theme.accent
                            visible: AppState.currentView === AppState.ViewState.Settings
                        }
                    }
                }
            }
        }

    }
}
