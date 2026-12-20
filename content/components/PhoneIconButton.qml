import QtQuick
import QtQuick.Templates as T
import Main

// A 44 px touch target with a Lucide icon (phone bars). `label` is read by
// screen readers and, when `showLabel`, shown under the icon (tool row).
T.AbstractButton {
    id: root

    property string iconName: ""
    property string label: ""
    property bool showLabel: false
    property bool highlighted: false
    property color tint: highlighted ? Theme.foreground : showLabel ? Theme.mutedFg : Theme.foreground

    implicitWidth: showLabel ? 60 : Theme.touchTarget
    implicitHeight: showLabel ? 56 : Theme.touchTarget
    opacity: enabled ? 1 : 0.35
    Accessible.name: label

    background: Rectangle {
        radius: Theme.radiusLg
        color: root.pressed ? Theme.highlight : "transparent"
    }
    contentItem: Item {
        Column {
            anchors.centerIn: parent
            spacing: 3
            PhotonIcon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: root.iconName
                size: 22
                color: root.tint
            }
            Text {
                visible: root.showLabel
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.label
                font.family: Theme.fontSmall.family
                font.pixelSize: 11
                font.weight: root.highlighted ? Font.Medium : Font.Normal
                color: root.tint
            }
        }
        // The active tool: a short accent bar above it.
        Rectangle {
            visible: root.showLabel && root.highlighted
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            width: 24; height: 2; radius: 1
            color: Theme.accent
        }
    }
}
