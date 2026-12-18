import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs
import Main
import "../components"

Item {
    id: root

    signal openFolderRequested()
    signal continueSessionRequested()
    signal settingsRequested()

    property bool hasLastSession: false

    Rectangle {
        anchors.fill: parent
        color: Theme.background

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // Left Pane: Aesthetic Photo (not on phones: the actions need the width)
            Rectangle {
                visible: !window.compactLayout && window.height >= 520
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#1a1a2e"

                // Gradient placeholder for aesthetic photo
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#16213e" }
                        GradientStop { position: 0.5; color: "#0f3460" }
                        GradientStop { position: 1.0; color: "#e94560" }
                    }
                }

                // Optional: Add some abstract shapes or overlay
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, parent.height) * 0.5
                    height: width
                    radius: width / 2
                    color: "#ffffff"
                    opacity: 0.1
                }
            }

            // Right Pane: Action Zone
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.background

                // Scrolls when the window is too short (a phone on its side).
                Flickable {
                    anchors.fill: parent
                    contentHeight: Math.max(height, actions.implicitHeight + 2 * Theme.spacingLg)
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true

                    ColumnLayout {
                        id: actions
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: (parent.height - implicitHeight) / 2
                        spacing: Theme.spacingLg
                        width: Math.min(400, parent.width * 0.8)

                        // Logo / App Name
                        Text {
                            text: "Photon"
                            font: Theme.fontLarge
                            color: Theme.foreground
                            Layout.alignment: Qt.AlignHCenter
                        }

                        Text {
                            text: "Professional RAW Image Editor"
                            font: Theme.fontRegular
                            color: Theme.mutedFg
                            Layout.alignment: Qt.AlignHCenter
                        }

                        Item { height: Theme.spacingXl }

                        // Continue Session Button (conditional)
                        PhotonButton {
                            id: continueButton
                            Layout.fillWidth: true
                            text: "Continue Session"
                            visible: root.hasLastSession
                            onClicked: {
                              root.continueSessionRequested()
                            }
                        }

                        // Open Folder Button
                        PhotonButton {
                            id: openFolderButton
                            Layout.fillWidth: true
                            text: "Open Folder"
                            variantOutline: true
                            // Android's folder dialog returns content:// addresses, iOS's sandboxed ones.
                            onClicked: RemoteSession.active || (Qt.platform.os === "android" || Qt.platform.os === "ios") ? folderPicker.open() : folderDialog.open()
                        }

                        PhotonButton {
                            id: importButton
                            Layout.fillWidth: true
                            visible: Qt.platform.os === "android" || Qt.platform.os === "ios"
                            enabled: window.importTotal === 0
                            text: window.importTotal > 0 ? "Importing " + window.importDone + " / " + window.importTotal + "\u2026"
                                                         : "Import Photos"
                            onClicked: window.importPhotos()
                        }

                        Item { height: Theme.spacingXl }

                        // Settings Button
                        PhotonButton {
                            id: settingsButton
                            Layout.alignment: Qt.AlignHCenter
                            text: "Settings"
                            icon.source: "qrc:/Main/assets/icons/settings.svg"
                            icon.color: Theme.foreground
                            variantOutline: true
                            onClicked: root.settingsRequested()
                        }
                    }
                }
            }
        }
    }

FolderDialog {

    // Drawn inside the UI when non-native (a remote session), not as a desktop window.

    popupType: Popup.Item
    id: folderDialog
    title: "Select a folder containing RAW images"
    onAccepted: {
      // Set the current folder and switch to Library view
      AppState.setCurrentFolder(selectedFolder)
      AppState.setCurrentView(AppState.ViewState.Library)
    }
  }

  // A remote session (and Android): our picker, which can also create a folder.
  // On Android it starts in the imported albums.
  FolderPicker {
    id: folderPicker
    title: folderDialog.title
    currentFolder: AppState.currentFolder !== "" ? AppState.currentFolder
                   : (Qt.platform.os === "android" || Qt.platform.os === "ios") ? AppState.libraryFolder() : ""
    onAccepted: {
      AppState.setCurrentFolder(selectedFolder)
      AppState.setCurrentView(AppState.ViewState.Library)
    }
  }
}
