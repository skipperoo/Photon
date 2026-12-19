import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as T
import Main

// Spot removal: the tool (mode, size, feather, opacity) and the selected
// spot. Spots are made on the photo (SpotOverlay); the tool settings live in
// `tool` (shared with the overlay). With a spot selected, the sliders edit it.
Rectangle {
    id: root
    implicitWidth: 320
    color: Theme.background

    property var viewport: null
    property real viewTopPadding: 0
    // { size, feather, opacity, mode, visualize } owned by the Develop layout.
    property var tool: null

    readonly property var spots: viewport ? viewport.spots : []
    readonly property int selected: viewport ? viewport.selectedSpot : -1
    readonly property var current: selected >= 0 && selected < spots.length ? spots[selected] : null

    // Size 1..100 <-> radius as a fraction of the photo's long edge.
    function radiusForSize(size) { return Math.max(0.001, 0.1 * Math.pow(size / 100.0, 1.5)) }
    function sizeForRadius(r) { return Math.max(1, Math.min(100, 100.0 * Math.pow(r / 0.1, 1.0 / 1.5))) }

    function setParam(key, value, commit) {
        if (root.current) root.viewport.setSpotParam(root.selected, key, value, commit)
    }

    Rectangle { visible: !window.phoneLayout; anchors.left: parent.left; width: 1; height: parent.height; color: Theme.border }  // phones: no frame

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: root.viewTopPadding
        spacing: 0

        // A plain Flickable (like the Develop panel): a drag with mouse or
        // touch scrolls it; sliders keep their own horizontal drags.
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 20
            clip: true
            contentWidth: width
            contentHeight: panelColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: PhotonScrollBar {}

            ColumnLayout {
                id: panelColumn
                width: parent.width
                spacing: 16

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "SPOT REMOVAL"
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        Layout.fillWidth: true
                    }
                    PhotonButton {
                        text: "Clear all"
                        variantGhost: true
                        visible: root.spots.length > 0
                        onClicked: root.viewport.clearSpots()
                    }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                    text: root.spots.length === 0
                          ? (window.phoneLayout ? "Tap a spot to remove it, or paint over a longer blemish. Photon picks a matching source nearby; drag either circle to move it." : "Click a spot to remove it, or paint over a longer blemish. Photon picks a matching source nearby; drag either circle to move it.")
                          : root.spots.length + (root.spots.length === 1 ? " spot" : " spots")
                }

                // --- Mode ---
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Repeater {
                        model: [ { mode: "heal", label: "Heal", tip: "Copy texture from the source and blend its tone into the surroundings" },
                                 { mode: "clone", label: "Clone", tip: "Copy the source exactly" },
                                 { mode: "fill", label: "Fill", tip: "Rebuild the area from the rest of the photo (content-aware)" } ]
                        delegate: PhotonButton {
                            required property var modelData
                            readonly property string activeMode: root.current ? (root.current.mode || "heal")
                                                                              : (root.tool ? root.tool.mode : "heal")
                            Layout.fillWidth: true
                            text: modelData.label
                            variantOutline: activeMode !== modelData.mode
                            T.ToolTip.visible: hovered
                            T.ToolTip.text: modelData.tip
                            onClicked: {
                                if (root.tool) root.tool.mode = modelData.mode
                                if (root.current) root.viewport.setSpotMode(root.selected, modelData.mode)
                            }
                        }
                    }
                }

                ControlGroup {
                    title: "Size"
                    value: root.current ? root.sizeForRadius(root.current.r) : (root.tool ? root.tool.size : 25)
                    from: 1; to: 100; stepSize: 1
                    defaultValue: 25
                    onMoved: (v) => {
                        if (root.tool) root.tool.size = v
                        root.setParam("radius", root.radiusForSize(v), false)
                    }
                    onReleased: root.setParam("radius", root.radiusForSize(value), true)
                }
                ControlGroup {
                    title: "Feather"
                    value: root.current ? root.current.feather * 100 : (root.tool ? root.tool.feather : 50)
                    from: 0; to: 100; stepSize: 1
                    defaultValue: 50
                    onMoved: (v) => {
                        if (root.tool) root.tool.feather = v
                        root.setParam("feather", v / 100, false)
                    }
                    onReleased: root.setParam("feather", value / 100, true)
                }
                ControlGroup {
                    title: "Opacity"
                    value: root.current ? (root.current.opacity !== undefined ? root.current.opacity : 1) * 100
                                        : (root.tool ? root.tool.opacity : 100)
                    from: 0; to: 100; stepSize: 1
                    defaultValue: 100
                    onMoved: (v) => {
                        if (root.tool) root.tool.opacity = v
                        root.setParam("opacity", v / 100, false)
                    }
                    onReleased: root.setParam("opacity", value / 100, true)
                }

                PhotonSwitch {
                    text: "Visualize spots (V)"
                    checked: root.tool ? root.tool.visualize : false
                    onClicked: if (root.tool) root.tool.visualize = checked
                    T.ToolTip.visible: hovered
                    T.ToolTip.text: "A high-contrast view where dust shows as dots"
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: root.current !== null
                    PhotonButton {
                        Layout.fillWidth: true
                        text: "Next source (/)"
                        variantOutline: true
                        enabled: root.current !== null && root.current.mode !== "fill"
                        onClicked: root.viewport.nextSpotSource(root.selected)
                    }
                    PhotonButton {
                        Layout.fillWidth: true
                        text: "Delete"
                        variantOutline: true
                        onClicked: root.viewport.removeSpot(root.selected)
                    }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                    text: window.phoneLayout ? "Tap a spot on the photo to remove it. Spots are hidden while cropping."
                          : "[ and ] change the size. Delete removes the selected spot, Esc deselects. Space+drag or the middle button pans. Spots are hidden while cropping."
                }
            }
        }
    }
}
