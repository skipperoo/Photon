import QtQuick
import QtQuick.Controls as T
import QtQuick.Layouts
import Main

// Panorama: a reduced-resolution preview first, then the full stitch with its
// progress; both can be cancelled.
T.Dialog {
    id: root
    popupType: T.Popup.Item
    // In window coordinates (x / y below), wherever it is declared.
    parent: T.Overlay.overlay
    anchors.centerIn: fullScreen ? undefined : T.Overlay.overlay
    modal: true
    // Esc / outside clicks cannot close it while a stitch runs (Cancel stops it).
    closePolicy: Panorama.busy ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape
    padding: 0
    // Phones (overlay under 640 px): the whole screen.
    readonly property bool fullScreen: T.Overlay.overlay ? T.Overlay.overlay.width < 640 : false
    width: fullScreen ? T.Overlay.overlay.width : Math.min(1000, T.Overlay.overlay ? T.Overlay.overlay.width - 40 : 1000)
    // Full screen keeps out of the status bar and the home indicator (iOS
    // draws edge to edge; the margins are 0 elsewhere).
    readonly property var safe: T.Overlay.overlay ? T.Overlay.overlay.SafeArea.margins : null
    x: 0
    y: fullScreen && safe ? safe.top : 0
    height: fullScreen ? T.Overlay.overlay.height - (safe ? safe.top + safe.bottom : 0) : Math.min(660, T.Overlay.overlay ? T.Overlay.overlay.height - 60 : 660)

    property int photoCount: 0
    property string previewSource: ""
    property int previewRevision: 0
    property string errorMessage: ""
    // Create pressed while the preview was stitching: start once it stopped.
    property bool createPending: false

    function refreshPreview() {
        if (root.photoCount < 2 || Panorama.busy) return
        root.errorMessage = ""
        Panorama.previewAsync(AppState.selectedImages, exposureCheck.checked, 1024)
    }

    function create() {
        root.errorMessage = ""
        if (Panorama.previewBusy) {
            root.createPending = true
            Panorama.cancel()
            return
        }
        Panorama.stitchAsync(AppState.selectedImages, exposureCheck.checked)
    }

    onOpened: {
        root.previewSource = ""
        root.createPending = false
        refreshPreview()
    }
    onClosed: if (Panorama.previewBusy) Panorama.cancel()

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
            Layout.margins: 12
            spacing: 2

            Text {
                text: "Panorama"
                color: Theme.foreground
                font: Theme.fontLarge
            }

            Text {
                text: "Stitch " + root.photoCount + " photos into one 16-bit linear DNG. The preview stitches at reduced resolution."
                color: Theme.mutedFg
                font: Theme.fontSmall
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.border
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 12
            columns: root.fullScreen ? 1 : 2
            columnSpacing: 12
            rowSpacing: 12

            // Preview
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 160
                color: Theme.secondary
                radius: Theme.radius
                clip: true

                Image {
                    anchors.fill: parent
                    anchors.margins: 4
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                    source: root.previewSource
                    visible: root.previewSource !== "" && status === Image.Ready
                }

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    visible: root.previewSource === "" && !Panorama.previewBusy && root.errorMessage === ""
                    text: "Press \"Show Preview\" to check the stitch."
                    color: Theme.mutedFg
                    font: Theme.fontSmall
                }

                RowLayout {
                    anchors.centerIn: parent
                    spacing: 8
                    visible: Panorama.previewBusy

                    Item {
                        implicitWidth: 16
                        implicitHeight: 16
                        Canvas {
                            anchors.fill: parent
                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.reset()
                                ctx.lineWidth = 2
                                ctx.strokeStyle = Theme.foreground
                                ctx.beginPath()
                                ctx.arc(8, 8, 6, 0, Math.PI / 2)
                                ctx.stroke()
                            }
                        }
                        RotationAnimation on rotation {
                            from: 0; to: 360; duration: 1000
                            loops: Animation.Infinite
                            running: Panorama.previewBusy
                        }
                    }

                    Text {
                        text: "Stitching preview…"
                        color: Theme.foreground
                        font: Theme.fontSmall
                    }
                }

                // The preview's step and progress, under the spinner.
                ColumnLayout {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.verticalCenter
                    anchors.topMargin: 20
                    width: Math.min(280, parent.width - 40)
                    visible: Panorama.previewBusy
                    spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: Panorama.stage
                            color: Theme.mutedFg
                            font: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                        Text {
                            text: Math.round(Panorama.progress * 100) + "%"
                            color: Theme.mutedFg
                            font: Theme.fontSmall
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 4
                        radius: 2
                        color: Theme.background
                        Rectangle {
                            width: parent.width * Panorama.progress
                            height: parent.height
                            radius: parent.radius
                            color: Theme.accent
                        }
                    }
                }

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 8
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    visible: root.errorMessage !== ""
                    text: root.errorMessage
                    color: Theme.destructive
                    font: Theme.fontSmall
                }
            }

            // Options, progress and buttons
            ColumnLayout {
                Layout.fillWidth: root.fullScreen
                Layout.preferredWidth: root.fullScreen ? -1 : Math.round(root.width / 3) - 16
                Layout.fillHeight: !root.fullScreen
                spacing: 12

                PhotonCheckbox {
                    id: exposureCheck
                    text: "Even out exposure"
                    checked: false
                    enabled: !Panorama.busy
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                    text: "Create writes <name>.pano.dng next to the first selected photo."
                }

                // The matching relies on it: neighbours first, then the
                // overlaps the rough alignment predicts.
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                    text: "Photos are expected in shooting order, each overlapping the next one (sort the Library by name or date). Several rows and columns work, in any direction."
                }

                Item { Layout.fillHeight: true; visible: !root.fullScreen }

                // The running stitch
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: Panorama.busy
                    spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: Panorama.stage
                            color: Theme.foreground
                            font: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                        Text {
                            text: Math.round(Panorama.progress * 100) + "%"
                            color: Theme.mutedFg
                            font: Theme.fontSmall
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 4
                        radius: 2
                        color: Theme.secondary
                        Rectangle {
                            width: parent.width * Panorama.progress
                            height: parent.height
                            radius: parent.radius
                            color: Theme.accent
                        }
                    }
                }

                PhotonButton {
                    Layout.fillWidth: true
                    text: "Show Preview"
                    variantOutline: true
                    enabled: root.photoCount >= 2 && !Panorama.previewBusy && !Panorama.busy
                    onClicked: root.refreshPreview()
                }

                PhotonButton {
                    Layout.fillWidth: true
                    text: root.createPending ? "Starting…" : "Create"
                    enabled: root.photoCount >= 2 && !Panorama.busy && !root.createPending
                    onClicked: root.create()
                }

                PhotonButton {
                    Layout.fillWidth: true
                    text: Panorama.busy ? "Stop" : "Cancel"
                    variantOutline: true
                    onClicked: {
                        if (Panorama.busy) Panorama.cancel()
                        else root.close()
                    }
                }
            }
        }
    }

    Connections {
        target: Panorama
        function onPreviewReady(result) {
            if (root.createPending) {
                root.createPending = false
                Panorama.stitchAsync(AppState.selectedImages, exposureCheck.checked)
                return
            }
            if (result.success) {
                root.previewRevision++
                root.previewSource = "file://" + result.filename + "?v=" + root.previewRevision
                // Photos that could not be placed are named here.
                root.errorMessage = result.message || ""
            } else if (!result.cancelled) {
                root.errorMessage = result.message
            }
        }
        function onStitchCompleted(result) {
            if (!root.opened) return
            if (result.success) root.close()
            else if (!result.cancelled) root.errorMessage = result.message
        }
    }
}
