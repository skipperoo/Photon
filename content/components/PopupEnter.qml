import QtQuick
import Main

// A menu or popup opening: it grows from its transformOrigin and fades in.
Transition {
    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.ms(140) }
    NumberAnimation { property: "scale"; from: 0.85; to: 1; duration: Theme.ms(200); easing.type: Theme.easeMove }
}
