import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Main

Control {
    id: root
    Layout.fillWidth: true
    Layout.leftMargin: 12
    Layout.rightMargin: 12
    Layout.bottomMargin: 12
    
    property string title: "Section"
    property bool expanded: true
    // Phone list mode: no header or frame, always open (DevelopView.sections).
    property bool flat: false
    default property alias content: contentLoader.data

    padding: 0

    background: Rectangle {
        visible: !root.flat
        color: Theme.secondary
        border.color: Theme.border
        border.width: 1
        radius: Theme.radius
    }

    contentItem: ColumnLayout {
        spacing: 0

        // Flat: the section's name as a small label.
        Text {
            visible: root.flat
            Layout.topMargin: 8
            Layout.leftMargin: 16
            text: root.title
            font: Theme.fontSmall
            color: Theme.mutedFg
        }

        // Header
        MouseArea {
            id: headerArea
            visible: !root.flat
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            onClicked: root.expanded = !root.expanded
            hoverEnabled: true

            Rectangle {
                anchors.fill: parent
                color: parent.containsMouse ? Theme.highlight : "transparent"
                radius: Theme.radius
                
                // Only round top corners if expanded, all if collapsed
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: parent.radius
                    color: parent.color
                    visible: root.expanded
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                PhotonIcon {
                    name: root.expanded ? "chevron-down" : "chevron-right"
                    size: 14
                    color: Theme.mutedFg
                }

                Text {
                    text: root.title
                    font: Theme.fontMedium
                    color: Theme.foreground
                    Layout.fillWidth: true
                }
            }
            
            // Separator line when expanded
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.border
                visible: root.expanded
            }
        }

        // Content
        Item {
            id: contentContainer
            Layout.fillWidth: true
            Layout.preferredHeight: root.expanded || root.flat ? (contentLoader.implicitHeight + contentLoader.anchors.topMargin + contentLoader.anchors.bottomMargin) : 0
            clip: true
            
            // Add a subtle animation
            Behavior on Layout.preferredHeight {
                NumberAnimation { duration: 200; easing.type: Easing.InOutQuad }
            }

            ColumnLayout {
                id: contentLoader
                width: parent.width
                spacing: 16
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.topMargin: 12
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.bottomMargin: 24 // Explicit space at the bottom
            }
        }
    }
}
