import QtQuick
import QtQuick.Shapes
import Main

// Spot removal on the photo (Retouch tab). A click makes a spot, a drag
// paints a longer one; the selected spot shows its target (solid) and source
// (dashed) joined by a line; dragging either moves it. Space+drag or the
// middle button pans. Coordinates go through the viewport's source mapping
// (spots live in the lens-corrected, uncropped source).
Item {
    id: root

    property var viewport: null
    property var tool: null    // { size, feather, opacity, mode, visualize }
    property bool active: false
    property bool spaceHeld: false

    readonly property var spots: viewport ? viewport.spots : []
    readonly property int selected: viewport ? viewport.selectedSpot : -1

    function radiusForSize(size) { return Math.max(0.001, 0.1 * Math.pow(size / 100.0, 1.5)) }
    readonly property real toolRadius: radiusForSize(tool ? tool.size : 25)

    visible: active
    clip: true

    // Re-evaluated when the view moves or the spots change.
    function viewPoint(sx, sy) {
        const _deps = [viewport.imageRect, viewport.spots]
        return viewport.sourceToView(sx, sy)
    }
    function screenRadius(r) {
        const _deps = [viewport.imageRect]
        return viewport.brushScale * r
    }
    // The spot under a viewport point: {index, part: "target" | "source"}.
    function hit(x, y) {
        for (let i = spots.length - 1; i >= 0; --i) {
            const s = spots[i]
            const r = Math.max(6, screenRadius(s.r))
            const pts = s.pts
            for (let k = 0; k + 1 < pts.length; k += 2) {
                const t = viewPoint(pts[k], pts[k + 1])
                if (Math.hypot(t.x - x, t.y - y) <= r) return { index: i, part: "target" }
                if (s.dx !== undefined && s.mode !== "fill" && i === selected) {
                    const src = viewPoint(pts[k] + s.dx, pts[k + 1] + s.dy)
                    if (Math.hypot(src.x - x, src.y - y) <= r) return { index: i, part: "source" }
                }
            }
        }
        return null
    }

    // --- Spots ---
    Repeater {
        model: root.active ? root.spots.length : 0
        delegate: Item {
            id: spotItem
            required property int index
            readonly property var modelData: root.spots[index] || ({ pts: [], r: 0 })
            readonly property bool isSelected: index === root.selected
            readonly property real r: root.screenRadius(modelData.r)
            readonly property bool hasSource: modelData.dx !== undefined && modelData.mode !== "fill"
            anchors.fill: parent

            function poly(dx, dy) {
                const out = []
                const pts = modelData.pts
                for (let k = 0; k + 1 < pts.length; k += 2)
                    out.push(root.viewPoint(pts[k] + dx, pts[k + 1] + dy))
                return out
            }
            readonly property var targetPts: poly(0, 0)
            readonly property var sourcePts: hasSource ? poly(modelData.dx, modelData.dy) : []

            // Painted spots: the stroke's outline as a wide translucent line.
            Shape {
                anchors.fill: parent
                visible: spotItem.targetPts.length > 1
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: Theme.maskOverlay
                    strokeWidth: spotItem.r * 2
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathPolyline { path: spotItem.targetPts }
                }
            }
            Shape {
                anchors.fill: parent
                visible: spotItem.isSelected && spotItem.sourcePts.length > 1
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: Theme.brushCursorHalo
                    strokeWidth: spotItem.r * 2
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathPolyline { path: spotItem.sourcePts }
                }
            }
            // Link from source to target (selected spot).
            Shape {
                anchors.fill: parent
                visible: spotItem.isSelected && spotItem.hasSource
                ShapePath {
                    strokeColor: Theme.brushCursor
                    strokeWidth: 1
                    fillColor: "transparent"
                    PathPolyline {
                        path: spotItem.hasSource && spotItem.targetPts.length > 0
                              ? [spotItem.sourcePts[0], spotItem.targetPts[0]] : []
                    }
                }
            }
            // Target circle (each point of a click spot; the ends of a stroke).
            Rectangle {
                readonly property var p: spotItem.targetPts.length > 0 ? spotItem.targetPts[0] : Qt.point(0, 0)
                x: p.x - width / 2
                y: p.y - height / 2
                width: Math.max(8, spotItem.r * 2)
                height: width
                radius: width / 2
                color: "transparent"
                border.width: spotItem.isSelected ? 2 : 1
                border.color: spotItem.isSelected ? Theme.accent : Theme.brushCursor
                Rectangle {
                    anchors.centerIn: parent
                    width: parent.width + 3; height: width; radius: width / 2
                    color: "transparent"; border.width: 1; border.color: Theme.brushCursorHalo
                }
            }
            // Source circle (dashed look: a thinner ring), selected spot only.
            Rectangle {
                visible: spotItem.isSelected && spotItem.hasSource
                readonly property var p: spotItem.sourcePts.length > 0 ? spotItem.sourcePts[0] : Qt.point(0, 0)
                x: p.x - width / 2
                y: p.y - height / 2
                width: Math.max(8, spotItem.r * 2)
                height: width
                radius: width / 2
                color: "transparent"
                border.width: 1
                border.color: Theme.brushCursor
                opacity: 0.8
            }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        enabled: root.active
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        preventStealing: true
        cursorShape: (root.spaceHeld || panning) ? Qt.ClosedHandCursor
                     : (hovered !== null ? Qt.SizeAllCursor : Qt.BlankCursor)

        property bool panning: false
        property point panFrom
        property var hovered: null
        // "paint", "target" or "source" while the button is down.
        property string dragMode: ""
        property int dragIndex: -1
        property point lastSource   // last drag point (source coordinates)
        property point grab         // source-circle grab offset (source coordinates)
        property var stroke: []     // painted points (source coordinates)
        property point pressPos

        onPressed: (mouse) => {
            if (mouse.button === Qt.MiddleButton || root.spaceHeld) {
                panning = true
                panFrom = Qt.point(mouse.x, mouse.y)
                root.viewport.isPanning = true
                return
            }
            pressPos = Qt.point(mouse.x, mouse.y)
            const h = root.hit(mouse.x, mouse.y)
            const sp = root.viewport.viewToSource(mouse.x, mouse.y)
            if (h) {
                root.viewport.selectedSpot = h.index
                dragMode = h.part
                dragIndex = h.index
                lastSource = sp
                const s = root.spots[h.index]
                if (h.part === "source")
                    grab = Qt.point(s.pts[0] + s.dx - sp.x, s.pts[1] + s.dy - sp.y)
                return
            }
            dragMode = "paint"
            stroke = [sp.x, sp.y]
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
            if (!pressed) {
                hovered = root.hit(mouse.x, mouse.y)
                return
            }
            const sp = root.viewport.viewToSource(mouse.x, mouse.y)
            if (dragMode === "target") {
                root.viewport.moveSpot(dragIndex, sp.x - lastSource.x, sp.y - lastSource.y, false)
                lastSource = sp
            } else if (dragMode === "source") {
                root.viewport.setSpotSource(dragIndex, sp.x + grab.x, sp.y + grab.y, false)
            } else if (dragMode === "paint") {
                const s = stroke.slice()
                s.push(sp.x, sp.y)
                stroke = s
            }
        }
        onReleased: (mouse) => finish(true)
        onCanceled: finish(false)

        function finish(commit) {
            if (panning) {
                panning = false
                root.viewport.isPanning = false
                return
            }
            if (dragMode === "target") {
                root.viewport.moveSpot(dragIndex, 0, 0, commit)
            } else if (dragMode === "source") {
                root.viewport.setSpotSource(dragIndex, -1, -1, commit)
            } else if (dragMode === "paint" && commit) {
                // A short drag is a click: one point.
                const moved = Math.hypot(cursor.x - pressPos.x, cursor.y - pressPos.y) > 4
                const pts = moved ? stroke : stroke.slice(0, 2)
                root.viewport.addSpot(pts, root.toolRadius, root.tool ? root.tool.mode : "heal",
                                      root.tool ? root.tool.feather / 100 : 0.5,
                                      root.tool ? root.tool.opacity / 100 : 1.0)
            }
            dragMode = ""
            dragIndex = -1
            stroke = []
        }
    }

    // Painted stroke while dragging.
    Shape {
        anchors.fill: parent
        visible: area.dragMode === "paint" && area.stroke.length > 2
        ShapePath {
            strokeColor: Theme.maskOverlay
            strokeWidth: root.screenRadius(root.toolRadius) * 2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathPolyline {
                path: {
                    const out = []
                    for (let k = 0; k + 1 < area.stroke.length; k += 2)
                        out.push(root.viewPoint(area.stroke[k], area.stroke[k + 1]))
                    return out
                }
            }
        }
    }

    // Tool cursor
    Item {
        id: cursor
        visible: area.containsMouse && !root.spaceHeld && !area.panning && area.hovered === null && area.dragMode === ""
        width: 0
        height: 0
        Rectangle {
            readonly property real r: root.viewport ? root.screenRadius(root.toolRadius) : 0
            x: -width / 2
            y: -height / 2
            width: Math.max(6, r * 2)
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 1.5
            border.color: Theme.brushCursor
            Rectangle {
                anchors.centerIn: parent
                width: parent.width + 3; height: width; radius: width / 2
                color: "transparent"; border.width: 1; border.color: Theme.brushCursorHalo
            }
        }
    }
}
