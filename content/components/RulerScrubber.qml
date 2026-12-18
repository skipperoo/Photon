import QtQuick
import Main

// Phone adjust control: a tick ruler that slides under a fixed needle.
// Works on a 0..1 position (callers map it to their value range, linear or
// not); dragging the full ruler length covers the whole range, so a drag
// across the screen is about half of it. Double-tap resets.
Item {
    id: root

    property real position: 0.5
    property real defaultPosition: 0.5
    property string label: ""
    property string valueText: ""
    property bool active: true
    // Pixels for the whole range: fine enough for one-unit steps on ±100.
    readonly property real rulerLength: Math.max(600, width * 1.6)

    signal moved(real position)
    signal released()
    signal reset()

    implicitHeight: 78
    opacity: active ? 1 : 0.4

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        spacing: 8
        Text {
            text: root.label
            font: Theme.fontRegular
            color: Theme.mutedFg
            anchors.baseline: valueLabel.baseline
        }
        Text {
            id: valueLabel
            text: root.valueText
            font: Theme.fontValue
            color: Theme.foreground
        }
    }

    Canvas {
        id: ticks
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 40
        renderStrategy: Canvas.Cooperative
        property real pos: root.position
        property color tickColor: Theme.mutedFg
        property color markColor: Theme.foreground
        onPosChanged: requestPaint()
        onWidthChanged: requestPaint()
        onTickColorChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const steps = 50
            const gap = root.rulerLength / steps
            const centre = width / 2
            for (let i = 0; i <= steps; ++i) {
                const x = Math.round(centre + (i / steps - pos) * root.rulerLength) + 0.5
                if (x < -2 || x > width + 2) continue
                const major = i % 5 === 0
                // Ticks fade towards the edges so the needle stays the focus.
                const fade = 1 - Math.min(1, Math.abs(x - centre) / centre) * 0.75
                ctx.globalAlpha = fade
                ctx.strokeStyle = tickColor
                ctx.lineWidth = 1
                ctx.beginPath()
                const h = major ? 18 : 10
                ctx.moveTo(x, height - 6 - h)
                ctx.lineTo(x, height - 6)
                ctx.stroke()
            }
            // The default value: a dot under the ruler.
            const dx = centre + (root.defaultPosition - pos) * root.rulerLength
            if (dx > -4 && dx < width + 4) {
                ctx.globalAlpha = 1
                ctx.fillStyle = markColor
                ctx.beginPath()
                ctx.arc(dx, height - 2, 2, 0, Math.PI * 2)
                ctx.fill()
            }
        }
    }

    // The needle.
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        width: 2
        height: 32
        radius: 1
        color: Theme.accent
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.active
        preventStealing: true
        property real lastX: 0
        property bool dragged: false
        onPressed: (mouse) => { lastX = mouse.x; dragged = false }
        onPositionChanged: (mouse) => {
            const dx = mouse.x - lastX
            if (!dragged && Math.abs(dx) < 3) return
            dragged = true
            lastX = mouse.x
            const next = Math.max(0, Math.min(1, root.position - dx / root.rulerLength))
            // Settle on the default when crossing it, so zero is easy to hit.
            const crossed = (root.position - root.defaultPosition) * (next - root.defaultPosition) < 0
            // A haptic tick on the default and on each long mark (a tenth of the range).
            if (crossed || Math.floor(next * 10) !== Math.floor(root.position * 10))
                AppState.hapticTick()
            root.moved(crossed ? root.defaultPosition : next)
        }
        onReleased: if (dragged) root.released()
        onDoubleClicked: root.reset()
    }
}
