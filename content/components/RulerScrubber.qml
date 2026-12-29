import QtQuick
import Main

// Phone adjust control: a tick ruler that slides under a fixed needle.
// Works on a 0..1 position (callers map it to their value range, linear or
// not); dragging the full ruler length covers the whole range, so a drag
// across the screen is about half of it. Double-tap resets. Haptics: a light
// tick per mark, a firm bump and a short hold on the default. With `stops`
// (a choice), only the stops are marked and the caller snaps to them.
// `vertical` (landscape side sheets): the ruler runs down under the label;
// dragging up raises the value.
Item {
    id: root

    property real position: 0.5
    property real defaultPosition: 0.5
    property string label: ""
    property string valueText: ""
    property bool active: true
    property int stops: 0
    property bool vertical: false
    // Pixels for the whole range: fine enough for one-unit steps on ±100; a
    // choice moves a stop every ~120 px.
    readonly property real rulerLength: stops > 1 ? (stops - 1) * 120 : Math.max(600, track.width * 1.6)
    // The label line's vertical centre (for a button beside it).
    readonly property real labelCenterY: labelRow.y + labelRow.height / 2

    signal moved(real position)
    signal released()
    signal reset()

    implicitHeight: vertical ? 320 : 78
    implicitWidth: vertical ? Math.max(72, labelRow.implicitWidth) : 200
    opacity: active ? 1 : 0.4

    Row {
        id: labelRow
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

    // The ruler: along the bottom, or (vertical) turned a quarter clockwise
    // in the space under the label, so its high end comes from below.
    Item {
        id: track
        readonly property real space: root.height - labelRow.height - 8
        // The whole control takes the drag: the full height (label included),
        // or the column's width when vertical (the ticks centred in it).
        width: root.vertical ? space : root.width
        height: root.vertical ? root.width : root.height
        readonly property real inset: root.vertical ? (height - 46) / 2 : 0
        // Vertical: the major ticks and the needle centred across the column
        // (they sit low in the strip, which turns into an offset sideways).
        readonly property real tickShift: root.vertical ? 8 : 0
        readonly property real needleShift: root.vertical ? 3 : 0
        x: root.vertical ? (root.width - width) / 2 : 0
        y: root.vertical ? labelRow.height + 8 + (space - height) / 2 : 0
        rotation: root.vertical ? 90 : 0

    Canvas {
        id: ticks
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: track.inset + track.tickShift
        height: 40
        renderStrategy: Canvas.Cooperative
        property real pos: root.position
        property color tickColor: Theme.mutedFg
        property color markColor: Theme.foreground
        onPosChanged: requestPaint()
        onWidthChanged: requestPaint()
        onTickColorChanged: requestPaint()
        // Another entry at the same position still draws differently (stops, length, default).
        Connections {
            target: root
            function onStopsChanged() { ticks.requestPaint() }
            function onRulerLengthChanged() { ticks.requestPaint() }
            function onDefaultPositionChanged() { ticks.requestPaint() }
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const choice = root.stops > 1
            const steps = choice ? root.stops - 1 : 50
            const centre = width / 2
            for (let i = 0; i <= steps; ++i) {
                const x = Math.round(centre + (i / steps - pos) * root.rulerLength) + 0.5
                if (x < -2 || x > width + 2) continue
                const major = choice || i % 5 === 0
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
        anchors.bottomMargin: 4 + track.inset + track.needleShift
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
        // The finger's own position: the caller may round or snap `position`
        // (steps, stops), so small moves must add up here.
        property real raw: 0
        // On the default the ruler holds until the finger has moved this far
        // (a detent: zero is easy to hit and to keep).
        readonly property real detentPx: 24
        property real hold: 0
        onPressed: (mouse) => {
            lastX = mouse.x
            dragged = false
            raw = root.position
            hold = root.stops <= 1 && Math.abs(raw - root.defaultPosition) < 1e-6 ? detentPx : 0
        }
        onPositionChanged: (mouse) => {
            let dx = mouse.x - lastX
            if (!dragged && Math.abs(dx) < 3) return
            dragged = true
            lastX = mouse.x
            if (hold > 0) {
                hold -= Math.abs(dx)
                if (hold > 0) return
                dx = Math.sign(dx) * -hold  // what is left once the detent lets go
                hold = 0
            }
            const prev = raw
            raw = Math.max(0, Math.min(1, raw - dx / root.rulerLength))
            if (root.stops > 1) {
                // A choice: the nearest stop, a tick when it changes.
                const n = root.stops - 1
                const stop = Math.round(raw * n) / n
                if (Math.abs(stop - root.position) > 1e-6) AppState.hapticTick()
                root.moved(stop)
                return
            }
            // Landing on (or crossing) the default: settle there, a firm bump, the detent.
            const d = root.defaultPosition
            if ((prev - d) * (raw - d) <= 0 && Math.abs(prev - d) > 1e-6) {
                raw = d
                hold = detentPx
                AppState.hapticDetent()
            } else if (Math.floor(raw * 50) !== Math.floor(prev * 50)) {
                AppState.hapticTick()  // a light tick on each mark
            }
            root.moved(raw)
        }
        onReleased: if (dragged) root.released()
        onDoubleClicked: root.reset()
    }
    }
}
