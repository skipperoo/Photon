import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Main

Rectangle {
    id: root
    
    property string message: ""
    property string type: "info" // info, warning, error
    property int duration: 3000

    // As wide as the message, at most the window less a margin (phones):
    // longer messages wrap.
    readonly property real maxWidth: parent && parent.parent ? parent.parent.width - 2 * Theme.spacingLg : 600
    width: Math.min(layout.implicitWidth + 2 * Theme.spacingLg, maxWidth)
    height: Math.max(50, layout.implicitHeight + 2 * Theme.spacingMd)
    color: Theme.card
    radius: Theme.radius
    border.color: Theme.border
    border.width: 1

    // Shadow/Glow effect using a simple drop shadow logic
    layer.enabled: true

    RowLayout {
        id: layout
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingLg
        anchors.rightMargin: Theme.spacingLg
        spacing: Theme.spacingMd

        PhotonIcon {
            name: root.type === "error" ? "circle-x" : root.type === "warning" ? "triangle-alert" : "info"
            size: 16
            color: root.type === "error" ? Theme.destructive : root.type === "warning" ? "#f59e0b" : Theme.accent
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            text: root.message
            font: Theme.fontMedium
            color: Theme.foreground
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            Layout.alignment: Qt.AlignVCenter
            Layout.fillWidth: true
            Layout.maximumWidth: root.maxWidth - 2 * Theme.spacingLg - 16 - Theme.spacingMd
        }
    }

    // Entrance and Exit animations
    SequentialAnimation on opacity {
        id: fadeAnim
        running: true
        NumberAnimation { from: 0; to: 1; duration: 200; easing.type: Easing.OutCubic }
        PauseAnimation { duration: root.duration }
        NumberAnimation { from: 1; to: 0; duration: 250; easing.type: Easing.InCubic }
        onStopped: root.destroy()
    }

    NumberAnimation on y {
        from: root.y + 10
        to: root.y
        duration: 200
        easing.type: Easing.OutBack
    }
}
