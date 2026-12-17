import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import Main

// On the bare template so no Controls style (Fusion, KDE's) can widen or restyle it.
T.ScrollBar {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)
    padding: 2
    visible: policy !== ScrollBar.AlwaysOff
    minimumSize: orientation === Qt.Horizontal ? height / width : width / height
    
    contentItem: Rectangle {
        implicitWidth: control.orientation === Qt.Vertical ? 6 : 100
        implicitHeight: control.orientation === Qt.Vertical ? 100 : 6
        radius: (control.orientation === Qt.Vertical ? width : height) / 2
        color: control.pressed ? Theme.mutedFg : (control.hovered ? Theme.mutedFg : Theme.highlight)
        
        // Ensure the scrollbar is visible when active or hovered
        opacity: control.policy === ScrollBar.AlwaysOn || (control.active && control.size < 1.0) ? 0.5 : 0.0
        
        Behavior on opacity {
            NumberAnimation { duration: 200 }
        }
    }
    
    background: Rectangle {
        implicitWidth: control.orientation === Qt.Vertical ? 6 : 100
        implicitHeight: control.orientation === Qt.Vertical ? 100 : 6
        color: "transparent"
    }
}
