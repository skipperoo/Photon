import QtQuick
import Main

// Painting brush masks on the photo (Masks tab). Left drag paints into the
// selected mask (Alt or the Erase toggle erases); Shift+click paints a
// straight line from the last point; Space+drag or the middle button pans;
// the wheel still zooms (not handled here). The cursor shows the brush:
// outer circle = size, inner dashed circle = where the feather starts.
Item {
    id: root

    property var viewport: null
    property var brush: null   // { size, feather, flow, erase, overlay }
    property bool active: false
    property bool spaceHeld: false
    property bool altHeld: false

    // Brush size 1..100 -> radius as a fraction of the photo's long edge.
    function brushRadius() {
        const s = brush ? brush.size / 100.0 : 0.3
        return Math.max(0.002, 0.25 * Math.pow(s, 1.5))
    }

    readonly property real screenRadius: viewport && active ? viewport.brushScale * brushRadius() : 0
    property point lastPoint: Qt.point(-1, -1)  // last painted point (viewport coordinates)

    visible: active

    // Pen pressure while a tablet pen touches (scales the flow); 1 for a mouse.
    readonly property real pressure: KeyTracker.penPressure

    function paintStart(x, y) {
        if (!viewport) return false
        const erase = (brush && brush.erase) || altHeld
        return viewport.beginMaskStroke(x, y, brushRadius(),
                                        brush ? brush.feather / 100.0 : 0.5,
                                        brush ? brush.flow / 100.0 : 1.0, erase,
                                        root.pressure)
    }

    MouseArea {
        id: area
        anchors.fill: parent
        enabled: root.active
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        preventStealing: true
        cursorShape: (root.spaceHeld || panning) ? Qt.ClosedHandCursor : Qt.BlankCursor

        property bool painting: false
        property bool panning: false
        property point panFrom

        onPressed: (mouse) => {
            if (mouse.button === Qt.MiddleButton || root.spaceHeld) {
                panning = true
                panFrom = Qt.point(mouse.x, mouse.y)
                root.viewport.isPanning = true
                return
            }
            const shiftLine = (mouse.modifiers & Qt.ShiftModifier) && root.lastPoint.x >= 0
            const from = shiftLine ? root.lastPoint : Qt.point(mouse.x, mouse.y)
            painting = root.paintStart(from.x, from.y)
            if (painting && shiftLine) root.viewport.addMaskStrokePoint(mouse.x, mouse.y, root.pressure)
            root.lastPoint = Qt.point(mouse.x, mouse.y)
        }
        onPositionChanged: (mouse) => {
            cursor.x = mouse.x
            cursor.y = mouse.y
            if (panning) {
                root.viewport.pan = Qt.point(root.viewport.pan.x + mouse.x - panFrom.x,
                                             root.viewport.pan.y + mouse.y - panFrom.y)
                panFrom = Qt.point(mouse.x, mouse.y)
                return
            }
            // Only while the button is down: a pen lifting can send a last
            // move without it (and full pressure) before the release.
            if (painting && (mouse.buttons & Qt.LeftButton)) {
                root.viewport.addMaskStrokePoint(mouse.x, mouse.y, root.pressure)
                root.lastPoint = Qt.point(mouse.x, mouse.y)
            }
        }
        onReleased: {
            if (panning) {
                panning = false
                root.viewport.isPanning = false
            }
            if (painting) {
                painting = false
                root.viewport.endMaskStroke()
            }
        }
        onCanceled: {
            if (panning) {
                panning = false
                root.viewport.isPanning = false
            }
            if (painting) {
                painting = false
                root.viewport.endMaskStroke()
            }
        }
    }

    // Brush cursor
    Item {
        id: cursor
        // Hidden while a click picks a range target or an object.
        visible: area.containsMouse && !root.spaceHeld && !area.panning && root.screenRadius > 0
                 && !(root.brush && (root.brush.pickComponent >= 0 || root.brush.objectComponent >= 0))
        width: 0
        height: 0

        Rectangle {  // size
            x: -width / 2
            y: -height / 2
            width: root.screenRadius * 2
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 1.5
            border.color: (root.brush && root.brush.erase) || root.altHeld ? Theme.destructive : Theme.brushCursor
        }
        Rectangle {  // contrast ring so the cursor shows on bright photos
            x: -width / 2
            y: -height / 2
            width: root.screenRadius * 2 + 3
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 1
            border.color: Theme.brushCursorHalo
        }
        Canvas {  // feather start (dashed)
            id: featherRing
            readonly property real r: root.screenRadius * (1.0 - (root.brush ? root.brush.feather / 100.0 : 0.5))
            visible: r > 2 && r < root.screenRadius - 2
            x: -width / 2
            y: -height / 2
            width: Math.ceil(r * 2 + 4)
            height: width
            onRChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.strokeStyle = Theme.brushCursor
                ctx.lineWidth = 1
                ctx.setLineDash([4, 4])
                ctx.beginPath()
                ctx.arc(width / 2, height / 2, r, 0, 2 * Math.PI)
                ctx.stroke()
            }
        }
        Rectangle {  // centre
            x: -1.5; y: -1.5; width: 3; height: 3; radius: 1.5
            color: Theme.brushCursor
        }
    }
}
