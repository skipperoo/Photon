import QtQuick
import QtQuick.Layouts
import Qt.labs.platform as Platform
import Main 1.0
import "../components"

Window {
    id: appWindow
    width: 1280
    height: 800
    // main.cpp shows it: photon --server starts in the tray.
    visible: false
    title: "Photon"
    color: Theme.background
    // iOS: draw under the status bar and home indicator (else iOS shows black
    // bands there); the content keeps to the safe area below.
    flags: Qt.platform.os === "ios" ? Qt.Window | Qt.ExpandedClientAreaHint : Qt.Window

    function showWindow() {
        appWindow.show()
        appWindow.raise()
        appWindow.requestActivate()
    }

    // The UI runs in one place at a time: here, or in the remote session's
    // offscreen window while a browser is connected.
    Loader {
        anchors.fill: parent
        anchors.topMargin: parent.SafeArea.margins.top
        // The bottom inset is AppContent's (window.safeBottom): phone bars
        // reach the screen's edge and pad themselves.
        anchors.leftMargin: parent.SafeArea.margins.left
        anchors.rightMargin: parent.SafeArea.margins.right
        active: !RemoteSession.active
        sourceComponent: AppContent {}
    }

    Loader {
        anchors.centerIn: parent
        active: RemoteSession.active
        sourceComponent: ColumnLayout {
            spacing: 16
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "Photon is being used remotely"
                color: Theme.foreground
                font: Theme.fontLarge
            }
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: RemoteServer.clientConnected ? "Connected from " + RemoteServer.clientAddress
                                                   : "Waiting for the device to reconnect…"
                color: Theme.mutedFg
                font: Theme.fontMedium
            }
            PhotonButton {
                Layout.alignment: Qt.AlignHCenter
                text: "Use Photon here"
                onClicked: RemoteServer.endSession()
            }
        }
    }

    // photon --server: the tray icon (where the desktop has a tray).
    Platform.SystemTrayIcon {
        id: tray
        visible: Service.serverMode
        icon.source: "qrc:/Main/assets/icons/photon.png"
        tooltip: {
            if (typeof RemoteServer === "undefined") return "Photon"
            if (!RemoteServer.hasPassword) return "Photon · remote access needs a password (Settings)"
            if (RemoteServer.clientConnected) return "Photon · used from " + RemoteServer.clientAddress
            return RemoteServer.running ? "Photon · remote access on" : "Photon"
        }
        onActivated: function(reason) {
            if (reason === Platform.SystemTrayIcon.Trigger
                    || reason === Platform.SystemTrayIcon.DoubleClick)
                appWindow.showWindow()
        }
        menu: Platform.Menu {
            Platform.MenuItem {
                text: "Open Photon"
                onTriggered: appWindow.showWindow()
            }
            Platform.MenuItem {
                text: tray.tooltip.replace("Photon · ", "")
                enabled: false
                visible: tray.tooltip !== "Photon"
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Quit Photon"
                onTriggered: Qt.quit()
            }
        }
    }
}
