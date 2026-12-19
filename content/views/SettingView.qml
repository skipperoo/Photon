import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs
import Qt.labs.platform as Platform
import Main
import "../components"

Control {
    id: root
    property real viewTopPadding: 0

    background: Rectangle {
        color: Theme.background
    }

    // A plain Flickable: drag (mouse or touch) on empty space scrolls, like
    // the Library; controls keep their own presses and drags.
    Flickable {
        id: settingsScroll
        anchors.fill: parent
        anchors.topMargin: root.viewTopPadding
        clip: true
        contentWidth: width
        contentHeight: settingsColumn.implicitHeight + settingsColumn.anchors.topMargin
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: PhotonScrollBar {}

        ColumnLayout {
            id: settingsColumn
            width: Math.min(parent.width - 80, 600)
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 40
            spacing: 32

            Text {
                text: "Settings"
                font: Theme.fontLarge
                color: Theme.foreground
            }

            // --- Performance Section ---
            Card {
                Layout.fillWidth: true
                
                ColumnLayout {
                    spacing: 24
                    width: parent.width

                    Text { text: "Performance"; font: Theme.fontMedium; color: Theme.foreground }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        Text { text: "Preferred GPU"; font: Theme.fontRegular; color: Theme.mutedFg }
                        PhotonComboBox {
                            id: gpuCombo
                            Layout.fillWidth: true
                            model: AppState.availableGpus
                            currentIndex: model.indexOf(AppState.preferredGpu)
                            onActivated: AppState.setPreferredGpu(currentText)
                            
                            background: Rectangle {
                                implicitHeight: 32
                                color: Theme.secondary
                                border.color: Theme.border
                                radius: 4
                            }
                        }
                        Text { 
                            text: "Requires application restart to take effect."
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                        }
                    }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Full Quality Denoise Preview"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true }
                            PhotonSwitch {
                                checked: AppState.previewDenoiseFull
                                onClicked: AppState.setPreviewDenoiseFull(checked)
                            }
                        }
                        Text {
                            text: "If enabled, uses the high-fidelity 2-step denoiser for previews. Slower but higher quality."
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }

                    ColumnLayout {
                        spacing: 12
                        Layout.fillWidth: true
                        Text { text: "Maintenance"; font: Theme.fontRegular; color: Theme.mutedFg }
                        PhotonButton {
                            text: "Clear Cache"
                            variantOutline: true
                            enabled: AppState.currentFolder !== ""
                            onClicked: AppState.clearCache()
                            Layout.fillWidth: true
                        }
                        Text {
                            text: AppState.currentFolder === "" ? "Open a workspace to enable cache clearing." : "Deletes the workspace's generated data: thumbnails, previews, camera looks and AI denoise results. Edits and ratings are kept; everything is rebuilt when needed."
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                        }
                    }
                }
            }

            // --- Denoise Section ---
            Card {
                Layout.fillWidth: true

                ColumnLayout {
                    spacing: 24
                    width: parent.width

                    Text { text: "Denoise"; font: Theme.fontMedium; color: Theme.foreground }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        Text { text: "Engine"; font: Theme.fontRegular; color: Theme.mutedFg }
                        PhotonComboBox {
                            id: denoiseEngineCombo
                            readonly property var values: ["ai", "classic"]
                            Layout.fillWidth: true
                            model: ["AI (RawNIND)", "Classic (BM3D)"]
                            currentIndex: AppState.denoiseEngine === "classic" ? 1 : 0
                            onActivated: (index) => AppState.setDenoiseEngine(values[index])

                            background: Rectangle {
                                implicitHeight: 32
                                color: Theme.secondary
                                border.color: Theme.border
                                radius: 4
                            }
                        }
                        Text {
                            text: AppState.aiDenoiseAvailable
                                  ? "AI removes luminance noise on Bayer RAW files, then the Color slider applies chroma BM3D + guided filtering. Photos AI cannot handle (X-Trans, JPEG/TIFF) use Classic automatically."
                                  : "The AI model is not part of this build: Classic is used for every photo."
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        visible: AppState.aiDenoiseAvailable
                        Text { text: "AI denoise device"; font: Theme.fontRegular; color: Theme.mutedFg }
                        PhotonComboBox {
                            id: aiDeviceCombo
                            Layout.fillWidth: true
                            model: AppState.aiDenoiseDevices
                            currentIndex: Math.max(0, model.indexOf(AppState.aiDenoiseDevice))
                            onActivated: AppState.setAiDenoiseDevice(currentText)

                            background: Rectangle {
                                implicitHeight: 32
                                color: Theme.secondary
                                border.color: Theme.border
                                radius: 4
                            }
                        }
                        Text {
                            text: "Auto uses the GPU when it gives the same result as the CPU and is faster. Applies to the next photo processed."
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            // --- Appearance Section ---
            Card {
                Layout.fillWidth: true
                
                ColumnLayout {
                    spacing: 24
                    width: parent.width

                    Text { text: "Appearance"; font: Theme.fontMedium; color: Theme.foreground }

                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "Dark Mode"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true }
                        PhotonSwitch {
                            checked: AppState.isDarkMode
                            onClicked: AppState.setIsDarkMode(checked)
                        }
                    }

                    ColumnLayout {
                        spacing: 12
                        Layout.fillWidth: true
                        Text { text: "Accent Color"; font: Theme.fontRegular; color: Theme.mutedFg }
                        RowLayout {
                            spacing: 12
                            readonly property var colors: ["#3b82f6", "#f43f5e", "#10b981", "#f59e0b", "#8b5cf6"] // Blue, Rose, Emerald, Amber, Violet
                            Repeater {
                                model: parent.colors
                                Rectangle {
                                    width: 32; height: 32; radius: 16
                                    color: modelData
                                    border.color: AppState.accentColor === modelData ? Theme.foreground : "transparent"
                                    border.width: 2
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: AppState.setAccentColor(modelData)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // --- Library Section ---
            Card {
                Layout.fillWidth: true

                ColumnLayout {
                    spacing: 24
                    width: parent.width

                    Text { text: "Library"; font: Theme.fontMedium; color: Theme.foreground }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        Text { text: "Auto-Scan Interval (seconds)"; font: Theme.fontRegular; color: Theme.mutedFg }
                        RowLayout {
                            spacing: 12
                            PhotonSpinBox {
                                id: scanIntervalSpin
                                from: 1; to: 300; value: AppState.scanIntervalSeconds
                                editable: true
                                onValueModified: AppState.setScanIntervalSeconds(value)
                            }
                            Text {
                                text: "Periodically check for new RAW files in the workspace"
                                font: Theme.fontSmall
                                color: Theme.mutedFg
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }

            // --- App icon (phones and tablets: the home-screen icon) ---
            Card {
                Layout.fillWidth: true
                visible: AppState.appIconSupported
                ColumnLayout {
                    id: iconSection
                    spacing: 8
                    width: parent.width
                    // The set shown; starts on the current icon's.
                    property bool light: AppState.appIcon.startsWith("light-")
                    // The designs, each in a dark and a light version
                    // (assets/app-icons, scripts/app-icons.py).
                    readonly property var designs: ["p", "histogram", "histogram-mono", "aperture", "prism",
                        "rgb", "color", "sliders", "sliders-mono", "camera", "camera-classic", "instant",
                        "instant-pink", "crop", "atom"]

                    Text { text: "App icon"; font: Theme.fontMedium; color: Theme.foreground }
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "Light icons"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true }
                        PhotonSwitch {
                            checked: iconSection.light
                            onClicked: iconSection.light = checked
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        Repeater {
                            model: iconSection.designs
                            delegate: Item {
                                id: iconCell
                                required property string modelData
                                readonly property string iconId: (iconSection.light ? "light-" : "dark-") + modelData
                                readonly property bool current: AppState.appIcon === iconId
                                width: 68
                                height: 68
                                Accessible.role: Accessible.Button
                                Accessible.name: "App icon " + iconId
                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 5
                                    source: "qrc:/Main/assets/app-icons/" + iconCell.iconId + ".png"
                                    sourceSize: Qt.size(116, 116)
                                    smooth: true
                                    mipmap: true
                                }
                                // The current icon: a ring around it.
                                Rectangle {
                                    anchors.fill: parent
                                    radius: 16
                                    color: "transparent"
                                    border.width: 2
                                    border.color: iconCell.current ? Theme.accent : "transparent"
                                }
                                TapHandler { onTapped: AppState.appIcon = iconCell.iconId }
                            }
                        }
                    }
                    Text {
                        text: Qt.platform.os === "ios"
                              ? "The home-screen icon. iOS confirms a change with a short message."
                              : "The home-screen icon. It changes when you leave Photon; the launcher can take a few seconds to show it."
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

            // --- Phone editing (the phone layout's Adjust sheet) ---
            Card {
                Layout.fillWidth: true
                visible: window.phoneLayout
                ColumnLayout {
                    spacing: 8
                    width: parent.width
                    Text { text: "Editing"; font: Theme.fontMedium; color: Theme.foreground }
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "Adjust with the ruler"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true }
                        PhotonSwitch {
                            checked: AppState.phoneRuler
                            onClicked: AppState.phoneRuler = checked
                        }
                    }
                    Text {
                        text: "On: one value at a time on a ruler under the photo. Off: all the sliders of a group, in a sheet you can resize."
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "Haptics"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true }
                        PhotonSwitch {
                            checked: AppState.haptics
                            onClicked: AppState.haptics = checked
                        }
                    }
                    Text {
                        text: "A light tick as the ruler moves, a firmer one when it reaches the default value."
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    Text {
                        visible: AppState.lowMemoryDevice
                        text: "This device leaves apps less than 4 GB of memory: Subject masks use a smaller AI model, with softer edges."
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

            // --- Pen (brush masks) ---
            Card {
                Layout.fillWidth: true
                ColumnLayout {
                    spacing: 24
                    width: parent.width

                    Text { text: "Pen"; font: Theme.fontMedium; color: Theme.foreground }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Pen pressure controls the brush flow"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PhotonSwitch {
                                checked: KeyTracker.penPressureEnabled
                                onClicked: KeyTracker.penPressureEnabled = checked
                            }
                        }
                        Text {
                            text: "For a drawing tablet or an Apple Pencil on the remote page. Off: every stroke paints at the brush's Flow."
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        enabled: KeyTracker.penPressureEnabled
                        opacity: enabled ? 1.0 : 0.5
                        Text { text: "Pressure sensitivity"; font: Theme.fontRegular; color: Theme.mutedFg }
                        PhotonComboBox {
                            Layout.fillWidth: true
                            model: ["Low", "Normal", "High", "Very high"]
                            currentIndex: KeyTracker.penSensitivity
                            onActivated: (index) => KeyTracker.penSensitivity = index

                            background: Rectangle {
                                implicitHeight: 32
                                color: Theme.secondary
                                border.color: Theme.border
                                radius: 4
                            }
                        }
                        Text {
                            text: "Higher: a lighter touch paints more. Normal follows the pen as it reports."
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            // --- Background & startup (photon --server as a login service) ---
            Card {
                Layout.fillWidth: true
                visible: Service.supported

                // Status follows the service while Settings is open.
                Timer {
                    interval: 5000
                    repeat: true
                    running: root.visible && Service.supported
                    triggeredOnStart: true
                    onTriggered: Service.refresh()
                }
                Platform.SystemTrayIcon { id: trayProbe; visible: false }

                ColumnLayout {
                    spacing: 24
                    width: parent.width

                    Text { text: "Background & startup"; font: Theme.fontMedium; color: Theme.foreground }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Start Photon at login"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true }
                            PhotonSwitch {
                                checked: Service.installed
                                enabled: !Service.busy
                                onClicked: Service.setStartAtLogin(checked)
                            }
                        }
                        Text {
                            text: "Photon starts in the background when you log in, with remote access on, "
                                  + "and starts again by itself if it crashes. Opening Photon shows its window; closing "
                                  + "it leaves Photon in the tray. Quit in the tray menu stops it until the next login."
                                  + (trayProbe.available ? "" : " This desktop has no tray: Photon runs hidden "
                                                                + "and opening Photon shows it.")
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Text { text: "Status"; font: Theme.fontRegular; color: Theme.mutedFg }
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            text: Service.busy ? "Working\u2026" : Service.statusText
                            font: Theme.fontRegular
                            color: Service.gaveUp ? Theme.destructive : Theme.foreground
                            wrapMode: Text.WordWrap
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: Service.lastCrash !== ""
                        spacing: 12
                        Text {
                            text: "Last crash: " + Service.lastCrash
                            font: Theme.fontRegular
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                        PhotonButton {
                            text: "Show report"
                            variantOutline: true
                            onClicked: Qt.openUrlExternally("file://" + Service.lastCrashReport)
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Item { Layout.fillWidth: true }
                        PhotonButton {
                            text: "Start"
                            variantOutline: true
                            visible: !Service.running
                            enabled: !Service.busy && Service.installed
                            onClicked: Service.startService()
                        }
                        PhotonButton {
                            text: "Stop"
                            variantOutline: true
                            visible: Service.running
                            enabled: !Service.busy
                            onClicked: Service.stopService()
                        }
                        PhotonButton {
                            text: "Restart"
                            variantOutline: true
                            visible: Service.running
                            enabled: !Service.busy
                            onClicked: Service.restartService()
                        }
                    }

                    Text {
                        visible: Service.error !== ""
                        text: Service.error
                        font: Theme.fontSmall
                        color: Theme.destructive
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // --- Remote Access Section (builds with remote mode) ---
            Loader {
                Layout.fillWidth: true
                active: typeof RemoteServer !== "undefined"
                visible: active
                sourceComponent: Card {
                    ColumnLayout {
                        spacing: 24
                        width: parent.width

                        Text { text: "Remote Access"; font: Theme.fontMedium; color: Theme.foreground }

                        ColumnLayout {
                            spacing: 8
                            Layout.fillWidth: true
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Use Photon from a browser"; font: Theme.fontRegular; color: Theme.foreground; Layout.fillWidth: true }
                                PhotonSwitch {
                                    checked: RemoteServer.enabled
                                    enabled: RemoteServer.hasPassword
                                    onClicked: RemoteServer.enabled = checked
                                }
                            }
                            Text {
                                text: "Edit on another device on your network, like an iPad, from its browser. "
                                      + "Photon keeps running here and its window shows that it is in use."
                                font: Theme.fontSmall
                                color: Theme.mutedFg
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                text: "For your local network only. Never expose this port to the internet "
                                      + "(no port forwarding, no public address). To reach Photon from "
                                      + "outside your home, connect your device through a VPN."
                                font: Theme.fontSmall
                                color: Theme.destructive
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                        }

                        ColumnLayout {
                            spacing: 8
                            Layout.fillWidth: true
                            Text { text: "Password"; font: Theme.fontRegular; color: Theme.mutedFg }
                            RowLayout {
                                Layout.fillWidth: true
                                PhotonInput {
                                    id: remotePassword
                                    Layout.fillWidth: true
                                    echoMode: TextInput.Password
                                    placeholderText: RemoteServer.hasPassword ? "Enter a new password" : "Choose a password"
                                    onAccepted: setRemotePassword.clicked()
                                }
                                PhotonButton {
                                    id: setRemotePassword
                                    text: RemoteServer.hasPassword ? "Change" : "Set Password"
                                    variantOutline: true
                                    enabled: remotePassword.text.length >= 8
                                    onClicked: {
                                        if (RemoteServer.setPassword(remotePassword.text))
                                            remotePassword.text = ""
                                    }
                                }
                            }
                            Text {
                                text: "At least 8 characters. Changing it signs out connected devices."
                                font: Theme.fontSmall
                                color: Theme.mutedFg
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                        }

                        ColumnLayout {
                            spacing: 8
                            Layout.fillWidth: true
                            Text { text: "Port"; font: Theme.fontRegular; color: Theme.mutedFg }
                            PhotonSpinBox {
                                from: 1024; to: 65535; value: RemoteServer.port
                                editable: true
                                // A port is shown without digit grouping.
                                textFromValue: (value) => value.toString()
                                valueFromText: (text) => parseInt(text, 10)
                                onValueModified: RemoteServer.port = value
                            }
                        }

                        ColumnLayout {
                            spacing: 8
                            Layout.fillWidth: true
                            visible: RemoteServer.running
                            Text { text: "Open on the device"; font: Theme.fontRegular; color: Theme.mutedFg }
                            Repeater {
                                model: RemoteServer.addresses
                                delegate: TextEdit {
                                    required property string modelData
                                    text: modelData
                                    readOnly: true
                                    selectByMouse: true
                                    font: Theme.fontMedium
                                    color: Theme.foreground
                                }
                            }
                            Text {
                                text: RemoteServer.clientConnected ? "Connected from " + RemoteServer.clientAddress
                                                                   : "No device connected"
                                font: Theme.fontSmall
                                color: Theme.mutedFg
                            }
                            Text {
                                text: "The first time, the browser warns about the certificate. Install Photon's "
                                      + "certificate from the link on the login page and trust it (iPad: Settings \u203A "
                                      + "General \u203A VPN & Device Management, then About \u203A Certificate Trust "
                                      + "Settings), or continue past the warning."
                                font: Theme.fontSmall
                                color: Theme.mutedFg
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                        }

                        Text {
                            visible: RemoteServer.error !== ""
                            text: RemoteServer.error
                            font: Theme.fontSmall
                            color: Theme.destructive
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            // --- Diagnostics Section ---
            Card {
                Layout.fillWidth: true
                
                ColumnLayout {
                    spacing: 24
                    width: parent.width

                    Text { text: "Diagnostics"; font: Theme.fontMedium; color: Theme.foreground }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        Text { text: "Log File Location"; font: Theme.fontRegular; color: Theme.mutedFg }
                        RowLayout {
                            Layout.fillWidth: true
                            PhotonInput { 
                                Layout.fillWidth: true
                                text: AppState.logLocation
                                readOnly: true 
                            }
                            PhotonButton { 
                                text: "Select Location"; 
                                variantOutline: true 
                                onClicked: logFileDialog.open()
                            }
                        }
                    }

                    ColumnLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        Text { text: "Log Level"; font: Theme.fontRegular; color: Theme.mutedFg }
                        PhotonComboBox {
                            Layout.fillWidth: true
                            model: ["DEBUG", "INFO", "WARNING", "ERROR"]
                            currentIndex: model.indexOf(AppState.logLevel)
                            onActivated: AppState.setLogLevel(currentText)
                            background: Rectangle {
                                implicitHeight: 32
                                color: Theme.secondary
                                border.color: Theme.border
                                radius: 4
                            }
                        }
                    }

                    PhotonButton {
                        text: "Clear Current Log"
                        variantOutline: true
                        onClicked: Logger.clearLog()
                        Layout.fillWidth: true
                    }
                }
            }
            
            Item { height: 20 }

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.border
                opacity: 0.5
            }

            Text {
                text: "Photon v" + AppState.version
                font: Theme.fontSmall
                color: Theme.mutedFg
                anchors.horizontalCenter: parent.horizontalCenter
            }
            
            Item { height: 40 } // Bottom padding
        }
    }

FileDialog {

    // Drawn inside the UI when non-native (a remote session), not as a desktop window.

    popupType: Popup.Item
    id: logFileDialog
    title: "Select Log File Location"
    fileMode: FileDialog.SaveFile
    onAccepted: AppState.setLogLocation(selectedFile)
  }
}
