import QtQuick
import QtQuick.Shapes
import Main

// On-photo handles of the selected mask's gradients (Masks tab), and the
// colour / luminance picker of range components. Handles sit above the
// painting layer, so a drag on a handle never paints.
Item {
    id: root

    property var viewport: null
    property var brush: null   // shared state: pickComponent, objectComponent (-1: none), objectExclude
    property bool active: false

    readonly property int maskIndex: viewport ? viewport.selectedMask : -1
    readonly property var mask: viewport && maskIndex >= 0 && maskIndex < viewport.masks.length
                                ? viewport.masks[maskIndex] : null
    readonly property var components: mask && mask.components ? mask.components : []

    visible: active && mask !== null
    clip: true

    // Re-evaluated when the view moves or the masks change.
    function viewPoint(sx, sy) {
        const _deps = [viewport.imageRect, viewport.masks]
        return viewport.sourceToView(sx, sy)
    }

    // --- Picker: a click on the photo sets the range component's target ---
    MouseArea {
        anchors.fill: parent
        enabled: root.active && root.brush && root.brush.pickComponent >= 0
        visible: enabled
        cursorShape: Qt.CrossCursor
        onClicked: (mouse) => {
            const ci = root.brush.pickComponent
            const g = root.viewport.sampleMaskGuideAt(mouse.x, mouse.y)
            const c = root.components[ci]
            if (c && g.logLuma !== undefined) {
                if (c.type === "color")
                    root.viewport.setMaskComponent(root.maskIndex, ci, { a: g.a, b: g.b })
                else
                    root.viewport.setMaskComponent(root.maskIndex, ci,
                                                   { lo: g.logLuma - 0.75, hi: g.logLuma + 0.75 })
                root.viewport.commitMaskComponent(root.maskIndex, ci)
            }
            root.brush.pickComponent = -1
        }
    }

    // --- Object: clicks on the photo select it (Alt+click: not part of it) ---
    MouseArea {
        anchors.fill: parent
        enabled: root.active && root.brush && root.brush.objectComponent >= 0
                 && root.components[root.brush.objectComponent] !== undefined
                 && root.components[root.brush.objectComponent].type === "object"
        visible: enabled
        cursorShape: Qt.CrossCursor
        onClicked: (mouse) => {
            const exclude = root.brush.objectExclude !== ((mouse.modifiers & Qt.AltModifier) !== 0)
            root.viewport.addMaskObjectPoint(root.maskIndex, root.brush.objectComponent,
                                             mouse.x, mouse.y, !exclude)
        }
    }

    // A draggable round handle; `moved(x, y)` in this item's coordinates.
    component Handle: Rectangle {
        id: handle
        signal moved(real x, real y)
        signal released()
        property real cx: 0
        property real cy: 0
        x: cx - width / 2
        y: cy - height / 2
        width: 14
        height: 14
        radius: 7
        color: dragArea.pressed ? Theme.accent : Theme.brushCursor
        border.width: 1.5
        border.color: Theme.brushCursorHalo
        MouseArea {
            id: dragArea
            anchors.fill: parent
            anchors.margins: -6
            preventStealing: true
            cursorShape: Qt.SizeAllCursor
            onPositionChanged: (mouse) => {
                if (!pressed) return
                const p = mapToItem(root, mouse.x, mouse.y)
                handle.moved(p.x, p.y)
            }
            onReleased: handle.released()
        }
    }

    // By count: a live edit replaces the masks model, and delegates rebuilt
    // mid-drag would drop the pressed handle.
    Repeater {
        model: root.components.length
        delegate: Item {
            id: comp
            required property int index
            readonly property var modelData: root.components[index] || ({})
            anchors.fill: parent
            readonly property bool linear: modelData.type === "linear"
            readonly property bool radial: modelData.type === "radial"
            readonly property bool object: modelData.type === "object"
            visible: linear || radial || object

            // Object: its clicks (filled: part of it; hollow: not).
            Repeater {
                model: comp.object && comp.modelData.points ? comp.modelData.points : []
                delegate: Rectangle {
                    required property var modelData
                    readonly property point v: root.viewPoint(modelData[0], modelData[1])
                    readonly property bool include: modelData[2] !== 0
                    x: v.x - width / 2
                    y: v.y - height / 2
                    width: 12
                    height: 12
                    radius: 6
                    color: include ? Theme.brushCursor : "transparent"
                    border.width: 2
                    border.color: include ? Theme.brushCursorHalo : Theme.destructive
                }
            }

            // Linear: full effect at p0 (solid), none at p1 (dashed).
            readonly property point v0: linear ? root.viewPoint(modelData.x0, modelData.y0) : Qt.point(0, 0)
            readonly property point v1: linear ? root.viewPoint(modelData.x1, modelData.y1) : Qt.point(0, 0)
            // Radial handles.
            readonly property var rh: {
                const _deps = [root.viewport.imageRect, root.viewport.masks]
                return radial ? root.viewport.radialHandles(root.maskIndex, index) : ({})
            }
            readonly property real ax: (rh.xx || 0) - (rh.cx || 0)
            readonly property real ay: (rh.xy || 0) - (rh.cy || 0)
            readonly property real bx: (rh.yx || 0) - (rh.cx || 0)
            readonly property real by: (rh.yy || 0) - (rh.cy || 0)

            Shape {
                anchors.fill: parent
                visible: comp.linear
                ShapePath {
                    strokeColor: Theme.brushCursor
                    strokeWidth: 1.5
                    fillColor: "transparent"
                    startX: comp.v0.x; startY: comp.v0.y
                    PathLine { x: comp.v1.x; y: comp.v1.y }
                }
            }
            // The lines across the photo where the gradient starts and ends.
            Repeater {
                model: comp.linear ? [comp.v0, comp.v1] : []
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property real dx: comp.v1.x - comp.v0.x
                    readonly property real dy: comp.v1.y - comp.v0.y
                    x: modelData.x - width / 2
                    y: modelData.y - height / 2
                    width: Math.max(root.width, root.height) * 2
                    height: 1
                    rotation: Math.atan2(dy, dx) * 180 / Math.PI + 90
                    color: Theme.brushCursor
                    opacity: index === 0 ? 0.9 : 0.45
                }
            }
            Handle {
                visible: comp.linear
                cx: comp.v0.x; cy: comp.v0.y
                onMoved: (x, y) => {
                    const s = root.viewport.viewToSource(x, y)
                    root.viewport.setMaskComponent(root.maskIndex, comp.index, { x0: s.x, y0: s.y })
                }
                onReleased: root.viewport.commitMaskComponent(root.maskIndex, comp.index)
            }
            Handle {
                visible: comp.linear
                cx: comp.v1.x; cy: comp.v1.y
                onMoved: (x, y) => {
                    const s = root.viewport.viewToSource(x, y)
                    root.viewport.setMaskComponent(root.maskIndex, comp.index, { x1: s.x, y1: s.y })
                }
                onReleased: root.viewport.commitMaskComponent(root.maskIndex, comp.index)
            }

            // The midpoint moves the whole gradient (same angle and length).
            Handle {
                visible: comp.linear
                cx: (comp.v0.x + comp.v1.x) / 2; cy: (comp.v0.y + comp.v1.y) / 2
                onMoved: (x, y) => {
                    const c = comp.modelData
                    const s = root.viewport.viewToSource(x, y)
                    const dx = s.x - (c.x0 + c.x1) / 2, dy = s.y - (c.y0 + c.y1) / 2
                    root.viewport.setMaskComponent(root.maskIndex, comp.index,
                                                   { x0: c.x0 + dx, y0: c.y0 + dy, x1: c.x1 + dx, y1: c.y1 + dy })
                }
                onReleased: root.viewport.commitMaskComponent(root.maskIndex, comp.index)
            }

            // Radial: the ellipse outline and three handles.
            Shape {
                anchors.fill: parent
                visible: comp.radial && comp.rh.cx !== undefined
                ShapePath {
                    strokeColor: Theme.brushCursor
                    strokeWidth: 1.5
                    fillColor: "transparent"
                    PathPolyline {
                        path: {
                            const pts = []
                            for (let i = 0; i <= 64; ++i) {
                                const t = i / 64 * 2 * Math.PI
                                pts.push(Qt.point((comp.rh.cx || 0) + Math.cos(t) * comp.ax + Math.sin(t) * comp.bx,
                                                  (comp.rh.cy || 0) + Math.cos(t) * comp.ay + Math.sin(t) * comp.by))
                            }
                            return pts
                        }
                    }
                }
            }
            Handle {
                id: centreHandle
                visible: comp.radial
                cx: comp.rh.cx || 0; cy: comp.rh.cy || 0
                onMoved: (x, y) => {
                    const dx = x - comp.rh.cx, dy = y - comp.rh.cy
                    root.viewport.setRadialHandles(root.maskIndex, comp.index, x, y,
                                                   comp.rh.xx + dx, comp.rh.xy + dy,
                                                   comp.rh.yx + dx, comp.rh.yy + dy)
                }
                onReleased: root.viewport.commitMaskComponent(root.maskIndex, comp.index)
            }
            Handle {
                visible: comp.radial
                cx: comp.rh.xx || 0; cy: comp.rh.xy || 0
                onMoved: (x, y) => {
                    // Rotates and sizes the ellipse; the y axis keeps its
                    // length, perpendicular to the new x axis.
                    const ax = x - comp.rh.cx, ay = y - comp.rh.cy
                    const len = Math.hypot(ax, ay) || 1
                    const bl = Math.hypot(comp.rh.yx - comp.rh.cx, comp.rh.yy - comp.rh.cy)
                    root.viewport.setRadialHandles(root.maskIndex, comp.index, comp.rh.cx, comp.rh.cy,
                                                   x, y,
                                                   comp.rh.cx - ay / len * bl, comp.rh.cy + ax / len * bl)
                }
                onReleased: root.viewport.commitMaskComponent(root.maskIndex, comp.index)
            }
            Handle {
                visible: comp.radial
                cx: comp.rh.yx || 0; cy: comp.rh.yy || 0
                onMoved: (x, y) => {
                    // Sizes the y axis only (projected on its direction).
                    const bx = comp.rh.yx - comp.rh.cx, by = comp.rh.yy - comp.rh.cy
                    const bl = Math.hypot(bx, by) || 1
                    const d = Math.max(4, ((x - comp.rh.cx) * bx + (y - comp.rh.cy) * by) / bl)
                    root.viewport.setRadialHandles(root.maskIndex, comp.index, comp.rh.cx, comp.rh.cy,
                                                   comp.rh.xx, comp.rh.xy,
                                                   comp.rh.cx + bx / bl * d, comp.rh.cy + by / bl * d)
                }
                onReleased: root.viewport.commitMaskComponent(root.maskIndex, comp.index)
            }
        }
    }
}
