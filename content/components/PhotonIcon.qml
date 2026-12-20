import QtQuick
import Main

// A Lucide icon from assets/icons, tinted: the same on every platform (text
// glyphs such as ▶ or ⚙ turn into colour emoji on some, Android among them).
Image {
    id: root

    property string name            // file name without .svg, e.g. "chevron-down"
    property color color: Theme.foreground
    property int size: 16

    source: name === "" ? "" : "qrc:/Main/assets/icons/" + name + ".svg"
    sourceSize.width: size
    sourceSize.height: size
    width: size
    height: size
    fillMode: Image.PreserveAspectFit
    layer.enabled: true
    layer.effect: ShaderEffect {
        property color color: root.color
        fragmentShader: "qrc:/Main/shaders/ColorMask.frag.qsb"
    }
}
