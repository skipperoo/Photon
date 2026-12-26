import QtQuick
import Main

// A menu or popup closing: the reverse of PopupEnter, quicker.
Transition {
    NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.ms(110) }
    NumberAnimation { property: "scale"; from: 1; to: 0.92; duration: Theme.ms(110) }
}
