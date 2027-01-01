import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs
import Main

Control {
    id: root

    // The edit video is made for one photo at a time (previewed in a dialog).
    readonly property bool videoSupported: ExportManager.videoExportAvailable()
    readonly property bool videoAvailable: videoSupported && AppState.selectionCount === 1
    readonly property bool video: formatCombo.currentText === "Edit video (MP4)"
    readonly property bool mobile: Qt.platform.os === "android" || Qt.platform.os === "ios"
    readonly property string galleryName: Qt.platform.os === "ios" ? "Photos" : "Gallery"
    // The album exported from (none for All photos): the other destination.
    readonly property string albumName: AppState.currentCollection === "library" ? "" : window.libraryTitle()

    onVideoAvailableChanged: {
        if (!videoAvailable && formatCombo.currentIndex > 1)
            formatCombo.currentIndex = 0
    }

    EditVideoDialog {
        id: videoDialog
    }
    
    background: Rectangle {
        color: Theme.background
        // Phones: the sheet is the frame.
        border.color: Theme.border
        border.width: window.phoneLayout ? 0 : 1
        radius: window.phoneLayout ? 0 : Theme.radius
    }

FolderDialog {

    // Drawn inside the UI when non-native (a remote session), not as a desktop window.

    popupType: Popup.Item
    id: folderDialog
    title: "Select Export Folder"
    currentFolder: AppState.currentFolder
    onAccepted: {
      folderInput.text = folderDialog.selectedFolder
    }
  }

  // A remote session: our picker, which can also create a folder.
  FolderPicker {
    id: folderPicker
    title: folderDialog.title
    currentFolder: AppState.currentFolder
    onAccepted: folderInput.text = folderPicker.selectedFolder
  }

    // Scrolls when the panel is taller than the screen (phones); otherwise the
    // buttons stay at the bottom as before.
    Flickable {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: Math.max(height, panel.implicitHeight + 40)
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: PhotonScrollBar {}

        ColumnLayout {
            id: panel
            x: 20
            y: 20
            width: scroll.width - 40
            height: scroll.contentHeight - 40
            spacing: 25

            Text {
                text: "Export Selected (" + AppState.selectionCount + " images)"
                font: Theme.fontLarge
                color: Theme.foreground
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 15

                // One setting per line, each filling the panel width, so showing or
                // hiding a setting never moves or resizes the others.
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 15
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Text { text: "Format"; color: Theme.mutedFg; font: Theme.fontSmall }
                        PhotonComboBox {
                            id: formatCombo
                            model: root.videoAvailable ? ["JPG", "TIFF", "Edit video (MP4)"] : ["JPG", "TIFF"]
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: root.videoSupported && AppState.selectionCount > 1
                            text: "Select a single photo to export an edit video."
                            color: Theme.mutedFg
                            font: Theme.fontSmall
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        visible: !root.video
                        Text { text: "Color space"; color: Theme.mutedFg; font: Theme.fontSmall }
                        PhotonComboBox {
                            id: colorSpaceCombo
                            model: ["sRGB", "Adobe RGB"]
                            Layout.fillWidth: true
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        visible: formatCombo.currentText === "TIFF"
                        Text { text: "Bit depth"; color: Theme.mutedFg; font: Theme.fontSmall }
                        PhotonComboBox {
                            id: bitDepthCombo
                            model: ["8-bit", "16-bit"]
                            Layout.fillWidth: true
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        visible: formatCombo.currentText === "JPG"
                        Text { text: "Quality"; color: Theme.mutedFg; font: Theme.fontSmall }
                        RowLayout {
                            Layout.fillWidth: true
                            PhotonSlider {
                                id: qualitySlider
                                from: 10; to: 100; value: 90
                                Layout.fillWidth: true
                            }
                            EditableValueLabel {
                                value: qualitySlider.value
                                from: 10
                                to: 100
                                Layout.preferredWidth: 30
                                horizontalAlignment: Text.AlignRight
                                onValueEdited: (v) => qualitySlider.value = v
                            }
                        }
                    }
                }

                // Output Folder - Dedicated Section
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    
                    Text { text: root.mobile ? "Save to" : "Output Folder"; color: Theme.mutedFg; font: Theme.fontSmall }

                    // Android / iOS: the gallery (Photos), in the Photon album or,
                    // grouped, one named after the album exported from (made when missing).
                    Text {
                        visible: root.mobile
                        Layout.fillWidth: true
                        text: root.galleryName + ", " + (groupCheck.checked ? "album \u201c" + root.albumName + "\u201d" : "Photon album")
                        color: Theme.foreground
                        font: Theme.fontRegular
                        wrapMode: Text.WordWrap
                    }
                    PhotonCheckbox {
                        id: groupCheck
                        visible: root.mobile && !root.video && root.albumName !== ""
                        text: "Group in an album"
                        onVisibleChanged: if (!visible) checked = false
                    }

                    RowLayout {
                        visible: Qt.platform.os !== "android" && Qt.platform.os !== "ios"
                        Layout.fillWidth: true
                        spacing: 10
                        PhotonInput {
                            id: folderInput
                            text: AppState.currentFolder + "/Export"
                            Layout.fillWidth: true
                        }
                        PhotonButton {
                            Layout.preferredWidth: 40
                            Layout.preferredHeight: 40
                            variantOutline: true
                            onClicked: RemoteSession.active ? folderPicker.open() : folderDialog.open()
                            
                            icon.source: "qrc:/Main/assets/icons/folder.svg"
                            icon.color: Theme.foreground
                            icon.width: 20
                            icon.height: 20
                            display: AbstractButton.IconOnly
                        }
                    }
                }
            }
            Item { Layout.fillHeight: true }
            // Progress Area: the photo being exported (name, step, its own bar),
            // then the whole export.
            ColumnLayout {
                Layout.fillWidth: true
                visible: ExportManager.isExporting
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    visible: ExportManager.currentName !== ""
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: ExportManager.currentName
                        color: Theme.foreground
                        font: Theme.fontSmall
                        elide: Text.ElideMiddle
                    }
                    Text {
                        text: ExportManager.currentStage + "  " + Math.round(ExportManager.itemProgress * 100) + "%"
                        color: Theme.mutedFg
                        font: Theme.fontSmall
                    }
                }

                // Track and fill drawn here (a style's ProgressBar sized them apart).
                Rectangle {
                    visible: ExportManager.currentName !== ""
                    Layout.fillWidth: true
                    implicitHeight: 3
                    color: Theme.secondary
                    radius: 1.5
                    Rectangle {
                        width: parent.width * ExportManager.itemProgress
                        height: parent.height
                        color: Theme.mutedFg
                        radius: parent.radius
                    }
                }

                RowLayout {
                    Layout.topMargin: 4
                    Text {
                        text: "Exporting..."
                        color: Theme.foreground
                        font: Theme.fontSmall
                    }
                    Rectangle {
                        width: 14; height: 14; color: "transparent"
                        radius: 7
                        Canvas {
                            anchors.fill: parent
                            onPaint: {
                                var ctx = getContext("2d");
                                ctx.reset();
                                ctx.lineWidth = 1.5;
                                ctx.strokeStyle = Theme.foreground;
                                ctx.beginPath();
                                ctx.arc(7, 7, 6, 0, Math.PI / 2);
                                ctx.stroke();
                            }
                        }
                        RotationAnimation on rotation {
                            from: 0; to: 360; duration: 1000; loops: Animation.Infinite; running: parent.parent ? parent.parent.visible : false
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: ExportManager.doneCount + " / " + ExportManager.totalCount
                        color: Theme.mutedFg
                        font: Theme.fontSmall
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 4
                    color: Theme.secondary
                    radius: 2
                    Rectangle {
                        width: parent.width * ExportManager.progress
                        height: parent.height
                        color: Theme.accent
                        radius: parent.radius
                    }
                }
            }

            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 10

                PhotonButton {
                    text: "Cancel"
                    variantOutline: true
                    enabled: ExportManager.isExporting
                    onClicked: ExportManager.cancelExport()
                }

                PhotonButton {
                    text: "Start Export"
                    enabled: !ExportManager.isExporting && AppState.selectionCount > 0
                    onClicked: {
                        if (root.video) {
                            // Preview and options first; the dialog starts the export.
                            videoDialog.photoPath = AppState.selectedImages[0]
                            videoDialog.outputFolder = folderInput.text
                            videoDialog.open()
                        } else
                            ExportManager.startExport(AppState.selectedImages, folderInput.text, formatCombo.currentText, Math.round(qualitySlider.value), bitDepthCombo.currentIndex === 1 ? 16 : 8, colorSpaceCombo.currentIndex === 1 ? "adobergb" : "srgb",
                                                       groupCheck.checked ? root.albumName : "")
                    }
                }
            }
        }
    }
}
