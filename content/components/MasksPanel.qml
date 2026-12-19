import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as T
import Main

// Brush masks: the mask list, the brush, and the selected mask's local
// sliders. Painting happens on the photo (MaskOverlay); the brush settings
// live in `brush` (shared with the overlay).
Rectangle {
    id: root
    implicitWidth: 320
    color: Theme.background

    property var viewport: null
    property real viewTopPadding: 0
    // { size, feather, flow, erase, overlay } owned by the Develop layout.
    property var brush: null

    readonly property var masks: viewport ? viewport.masks : []
    readonly property int selected: viewport ? viewport.selectedMask : -1
    readonly property var current: selected >= 0 && selected < masks.length ? masks[selected] : null

    // A pending pick or Object click belongs to the mask it was started on.
    onSelectedChanged: if (brush) { brush.pickComponent = -1; brush.objectComponent = -1 }

    function adjustValue(key) {
        const v = current && current.adjust ? current.adjust[key] : undefined
        return v === undefined ? 0.0 : v
    }
    function setAdjust(key, value) {
        if (viewport && selected >= 0) viewport.setMaskAdjust(selected, key, value)
    }
    function commitAdjust(key) {
        if (viewport && selected >= 0) viewport.commitMaskAdjust(selected, key)
    }

    // Left border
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
                        text: "MASKS"
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        Layout.fillWidth: true
                    }
                    PhotonButton {
                        text: "New mask"
                        variantOutline: true
                        enabled: root.viewport !== null
                        onClicked: root.viewport.addMask()
                    }
                }

                Text {
                    visible: root.masks.length === 0
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                    text: "Paint on the photo to create a mask, then move its sliders. Each mask changes only where it is painted."
                }

                // --- Mask list ---
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    visible: root.masks.length > 0

                    Repeater {
                        model: root.masks.length
                        delegate: Rectangle {
                            id: row
                            required property int index
                            readonly property var modelData: root.masks[index] || ({})
                            readonly property bool isSelected: index === root.selected
                            property bool renaming: false
                            Layout.fillWidth: true
                            implicitHeight: 36
                            radius: Theme.radius
                            color: isSelected ? Theme.secondary : (rowMouse.containsMouse ? Theme.highlight : "transparent")

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: root.viewport.selectedMask = row.index
                                onDoubleClicked: row.renaming = true
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 4
                                spacing: 4

                                Rectangle {
                                    implicitWidth: 8; implicitHeight: 8; radius: 4
                                    color: row.isSelected ? Theme.accent : Theme.mutedFg
                                    opacity: row.modelData.visible ? 1.0 : 0.4
                                }
                                Text {
                                    visible: !row.renaming
                                    Layout.fillWidth: true
                                    text: row.modelData.name + (row.modelData.invert ? "  (inverted)" : "")
                                    elide: Text.ElideRight
                                    font: Theme.fontRegular
                                    color: Theme.foreground
                                    opacity: row.modelData.visible ? 1.0 : 0.5
                                }
                                PhotonInput {
                                    id: nameField
                                    visible: row.renaming
                                    Layout.fillWidth: true
                                    topPadding: 4
                                    bottomPadding: 4
                                    leftPadding: 6
                                    text: row.modelData.name
                                    onVisibleChanged: if (visible) { forceActiveFocus(); selectAll() }
                                    onAccepted: {
                                        root.viewport.renameMask(row.index, text)
                                        row.renaming = false
                                    }
                                    onActiveFocusChanged: if (!activeFocus) row.renaming = false
                                    Keys.onEscapePressed: row.renaming = false
                                }
                                PhotonButton {
                                    variantGhost: true
                                    display: T.AbstractButton.IconOnly
                                    icon.source: "qrc:/Main/assets/icons/eye.svg"
                                    icon.color: row.modelData.visible ? Theme.foreground : Theme.mutedFg
                                    opacity: row.modelData.visible ? 1.0 : 0.5
                                    implicitWidth: 30
                                    implicitHeight: 30
                                    onClicked: root.viewport.setMaskVisible(row.index, !row.modelData.visible)
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: row.modelData.visible ? "Hide" : "Show"
                                }
                                PhotonButton {
                                    variantGhost: true
                                    display: T.AbstractButton.IconOnly
                                    icon.source: "qrc:/Main/assets/icons/copy.svg"
                                    icon.color: Theme.mutedFg
                                    implicitWidth: 30
                                    implicitHeight: 30
                                    onClicked: root.viewport.duplicateMask(row.index)
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Duplicate mask"
                                }
                                PhotonButton {
                                    variantGhost: true
                                    display: T.AbstractButton.IconOnly
                                    icon.source: "qrc:/Main/assets/icons/trash.svg"
                                    icon.color: Theme.mutedFg
                                    implicitWidth: 30
                                    implicitHeight: 30
                                    onClicked: root.viewport.deleteMask(row.index)
                                    T.ToolTip.visible: hovered
                                    T.ToolTip.text: "Delete mask"
                                }
                            }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

                // --- Brush ---
                Text {
                    text: "BRUSH"
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    PhotonButton {
                        Layout.fillWidth: true
                        text: "Paint"
                        variantOutline: root.brush ? root.brush.erase : false
                        onClicked: if (root.brush) root.brush.erase = false
                    }
                    PhotonButton {
                        Layout.fillWidth: true
                        text: "Erase"
                        variantOutline: root.brush ? !root.brush.erase : true
                        onClicked: if (root.brush) root.brush.erase = true
                        T.ToolTip.visible: hovered
                        T.ToolTip.text: "Or hold Alt while painting"
                    }
                }
                ControlGroup {
                    title: "Size"
                    value: root.brush ? root.brush.size : 30
                    from: 1; to: 100; stepSize: 1
                    defaultValue: 30
                    onMoved: (v) => { if (root.brush) root.brush.size = v }
                }
                ControlGroup {
                    title: "Feather"
                    value: root.brush ? root.brush.feather : 50
                    from: 0; to: 100; stepSize: 1
                    defaultValue: 50
                    onMoved: (v) => { if (root.brush) root.brush.feather = v }
                }
                ControlGroup {
                    title: "Flow"
                    value: root.brush ? root.brush.flow : 100
                    from: 1; to: 100; stepSize: 1
                    defaultValue: 100
                    onMoved: (v) => { if (root.brush) root.brush.flow = v }
                }
                PhotonSwitch {
                    text: window.phoneLayout ? "Show overlay" : "Show overlay (O)"
                    checked: root.brush ? root.brush.overlay : false
                    onClicked: if (root.brush) root.brush.overlay = checked
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                    text: window.phoneLayout ? "Paint on the photo with one finger. Leave Masks to zoom or move the photo."
                          : "[ and ] change the size, Shift+[ and Shift+] the feather. Shift+click paints a straight line from the last point. Space+drag or the middle button pans."
                }

                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border; visible: root.current !== null }

                // --- Selected mask's sliders ---
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.current !== null

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: root.current ? root.current.name.toUpperCase() : ""
                            font: Theme.fontSmall
                            color: Theme.mutedFg
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        PhotonButton {
                            text: "Reset"
                            variantGhost: true
                            onClicked: root.viewport.resetMaskAdjust(root.selected)
                        }
                    }

                    PhotonSwitch {
                        text: "Invert"
                        checked: root.current ? root.current.invert : false
                        onClicked: root.viewport.setMaskInvert(root.selected, checked)
                    }
                    PhotonSwitch {
                        text: "Edge-aware"
                        checked: root.current ? root.current.edgeAware === true : false
                        onClicked: root.viewport.setMaskEdgeAware(root.selected, checked)
                        T.ToolTip.visible: hovered
                        T.ToolTip.text: "Snap the mask to the photo's edges"
                    }

                    // --- Gradients and range parts, combined after the strokes ---
                    Text {
                        text: "Add to mask"
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 8
                        Repeater {
                            model: [ { type: "linear", label: "Linear" }, { type: "radial", label: "Radial" },
                                     { type: "color", label: "Color range" }, { type: "luma", label: "Luminance range" } ]
                            delegate: PhotonButton {
                                required property var modelData
                                Layout.fillWidth: true
                                text: modelData.label
                                variantOutline: true
                                onClicked: {
                                    const ci = root.viewport.addMaskComponent(root.selected, modelData.type)
                                    if (root.brush && (modelData.type === "color" || modelData.type === "luma"))
                                        root.brush.pickComponent = ci
                                }
                            }
                        }
                        // AI parts (when the models are installed).
                        Repeater {
                            model: root.viewport && root.viewport.aiMasksAvailable
                                   ? [ { type: "subject", label: "Subject" }, { type: "object", label: "Object" } ] : []
                            delegate: PhotonButton {
                                required property var modelData
                                Layout.fillWidth: true
                                text: modelData.label
                                variantOutline: true
                                onClicked: {
                                    const ci = root.viewport.addMaskComponent(root.selected, modelData.type)
                                    if (root.brush && modelData.type === "object") {
                                        root.brush.objectExclude = false
                                        root.brush.objectComponent = ci
                                    }
                                }
                            }
                        }
                    }
                    // By count (a slider drag survives the live model updates).
                    Repeater {
                        model: root.current && root.current.components ? root.current.components.length : 0
                        delegate: Rectangle {
                            id: compCard
                            required property int index
                            readonly property var modelData: root.current.components[index] || ({})
                            readonly property var c: modelData
                            readonly property bool ai: c.type === "subject" || c.type === "object"
                            readonly property int clicks: c.points ? c.points.length : 0
                            readonly property bool taking: root.brush !== null && root.brush.objectComponent === index
                            Layout.fillWidth: true
                            implicitHeight: compColumn.implicitHeight + 16
                            radius: Theme.radius
                            color: "transparent"
                            border.width: 1
                            border.color: Theme.border

                            function set(values) { root.viewport.setMaskComponent(root.selected, index, values) }
                            function commit() { root.viewport.commitMaskComponent(root.selected, index) }

                            ColumnLayout {
                                id: compColumn
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        Layout.fillWidth: true
                                        text: ({ linear: "Linear gradient", radial: "Radial gradient",
                                                 color: "Color range", luma: "Luminance range",
                                                 subject: "Subject", object: "Object" })[compCard.c.type]
                                        font: Theme.fontRegular
                                        color: Theme.foreground
                                        elide: Text.ElideRight
                                    }
                                    PhotonComboBox {
                                        implicitWidth: 104
                                        model: ["Add", "Subtract", "Intersect"]
                                        currentIndex: compCard.c.op === "subtract" ? 1 : (compCard.c.op === "intersect" ? 2 : 0)
                                        onActivated: (i) => { compCard.set({ op: ["add", "subtract", "intersect"][i] }); compCard.commit() }
                                    }
                                    PhotonButton {
                                        variantGhost: true
                                        display: T.AbstractButton.IconOnly
                                        icon.source: "qrc:/Main/assets/icons/trash.svg"
                                        icon.color: Theme.mutedFg
                                        implicitWidth: 30
                                        implicitHeight: 30
                                        onClicked: {
                                            if (root.brush) root.brush.objectComponent = -1
                                            root.viewport.removeMaskComponent(root.selected, compCard.index)
                                        }
                                    }
                                }
                                PhotonSwitch {
                                    visible: compCard.c.type === "radial"
                                    text: "Effect inside"
                                    checked: compCard.c.inside !== false
                                    onClicked: { compCard.set({ inside: checked }); compCard.commit() }
                                }
                                ControlGroup {
                                    visible: compCard.c.type === "color"
                                    title: "Range"
                                    value: (compCard.c.range || 0.5) * 100
                                    from: 5; to: 200; stepSize: 1; defaultValue: 50
                                    onMoved: (v) => compCard.set({ range: v / 100 })
                                    onReleased: compCard.commit()
                                }
                                ControlGroup {
                                    visible: compCard.c.type === "luma"
                                    title: "Darkest (stops)"
                                    value: compCard.c.lo !== undefined ? compCard.c.lo : -4
                                    from: -14; to: 2; defaultValue: -4
                                    onMoved: (v) => compCard.set({ lo: Math.min(v, compCard.c.hi) })
                                    onReleased: compCard.commit()
                                }
                                ControlGroup {
                                    visible: compCard.c.type === "luma"
                                    title: "Brightest (stops)"
                                    value: compCard.c.hi !== undefined ? compCard.c.hi : 0
                                    from: -14; to: 2; defaultValue: 0
                                    onMoved: (v) => compCard.set({ hi: Math.max(v, compCard.c.lo) })
                                    onReleased: compCard.commit()
                                }
                                ControlGroup {
                                    visible: compCard.c.type !== "linear" && !compCard.ai
                                    title: "Feather"
                                    value: (compCard.c.feather !== undefined ? compCard.c.feather : 0.5) * 100
                                    from: 0; to: 100; stepSize: 1; defaultValue: 50
                                    onMoved: (v) => compCard.set({ feather: v / 100 })
                                    onReleased: compCard.commit()
                                }
                                PhotonButton {
                                    visible: compCard.c.type === "color" || compCard.c.type === "luma"
                                    Layout.fillWidth: true
                                    text: root.brush && root.brush.pickComponent === compCard.index
                                          ? "Click the photo…" : "Pick from photo"
                                    variantOutline: true
                                    onClicked: if (root.brush) root.brush.pickComponent =
                                                   root.brush.pickComponent === compCard.index ? -1 : compCard.index
                                }
                                // Object: clicks on the photo select it.
                                PhotonButton {
                                    visible: compCard.c.type === "object"
                                    Layout.fillWidth: true
                                    text: compCard.taking ? "Done" : "Add clicks"
                                    variantOutline: true
                                    onClicked: if (root.brush) root.brush.objectComponent = compCard.taking ? -1 : compCard.index
                                }
                                PhotonSwitch {
                                    visible: compCard.c.type === "object" && compCard.taking
                                    text: window.phoneLayout ? "Exclude" : "Exclude (Alt+click)"
                                    checked: root.brush !== null && root.brush.objectExclude
                                    onClicked: if (root.brush) root.brush.objectExclude = checked
                                }
                                // Model state: running, or why it failed.
                                Text {
                                    visible: compCard.ai && root.viewport !== null
                                             && (root.viewport.aiMaskBusy || root.viewport.aiMaskError !== "")
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    font: Theme.fontSmall
                                    color: root.viewport && root.viewport.aiMaskBusy ? Theme.foreground : Theme.destructive
                                    text: !root.viewport ? ""
                                          : root.viewport.aiMaskBusy
                                            ? (compCard.c.type === "subject" ? "Finding the subject…" : "Selecting…")
                                            : root.viewport.aiMaskError
                                    SequentialAnimation on opacity {
                                        running: root.viewport !== null && root.viewport.aiMaskBusy
                                        loops: Animation.Infinite
                                        alwaysRunToEnd: true
                                        NumberAnimation { to: 0.4; duration: 600 }
                                        NumberAnimation { to: 1.0; duration: 600 }
                                    }
                                }
                                Text {
                                    visible: compCard.c.type === "linear" || compCard.c.type === "radial" || compCard.ai
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    font: Theme.fontSmall
                                    color: Theme.mutedFg
                                    text: compCard.c.type === "linear"
                                          ? "Drag the end handles on the photo to turn and stretch, the middle one to move. Full effect at the solid line, none at the faint one."
                                          : compCard.c.type === "radial"
                                            ? "Drag the centre to move, the side handles to size and rotate."
                                            : compCard.c.type === "subject"
                                              ? "Selects the photo's main subject. Combine it with the brush or other parts to refine it."
                                                + (AppState.lowMemoryDevice ? " This device leaves apps less than 4 GB of memory, so a smaller model finds the subject: its edges are softer." : "")
                                              : compCard.clicks === 0
                                                ? (window.phoneLayout ? "Tap the object on the photo. More taps refine it; with Exclude on, a tap marks what is not part of it."
                                                                      : "Click the object on the photo. More clicks refine it; Alt+click marks what is not part of it.")
                                                : window.phoneLayout ? compCard.clicks + (compCard.clicks === 1 ? " tap" : " taps") + ". Undo removes the last one."
                                                : compCard.clicks + (compCard.clicks === 1 ? " click" : " clicks")
                                                  + ". Ctrl+Z removes the last one."
                                }
                            }
                        }
                    }

                    // The local sliders, grouped like the Edit panel.
                    Repeater {
                        model: [
                            { group: "White balance", items: [
                                { key: "temperature", title: "Temperature", ramp: SliderRamps.whiteBalanceTemperature },
                                { key: "tint", title: "Tint", ramp: SliderRamps.whiteBalanceTint } ] },
                            { group: "Light", items: [
                                { key: "exposure", title: "Exposure", from: -4, to: 4 },
                                { key: "contrast", title: "Contrast", step: 1 },
                                { key: "highlights", title: "Highlights" },
                                { key: "shadows", title: "Shadows" },
                                { key: "whites", title: "Whites" },
                                { key: "blacks", title: "Blacks" } ] },
                            { group: "Presence", items: [
                                { key: "clarity", title: "Clarity" },
                                { key: "dehaze", title: "Dehaze" },
                                { key: "saturation", title: "Saturation" } ] },
                            { group: "Detail", items: [
                                { key: "sharpness", title: "Sharpness" } ] }
                        ]
                        delegate: ColumnLayout {
                            id: groupColumn
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 12

                            Text {
                                text: groupColumn.modelData.group
                                font: Theme.fontSmall
                                color: Theme.mutedFg
                                Layout.topMargin: 4
                            }
                            Repeater {
                                model: groupColumn.modelData.items
                                delegate: ControlGroup {
                                    required property var modelData
                                    title: modelData.title
                                    value: root.adjustValue(modelData.key)
                                    opacity: value === 0 ? 0.6 : 1.0
                                    from: modelData.from !== undefined ? modelData.from : -100
                                    to: modelData.to !== undefined ? modelData.to : 100
                                    stepSize: modelData.step !== undefined ? modelData.step : 0
                                    defaultValue: 0.0
                                    trackRamp: modelData.ramp !== undefined ? modelData.ramp : null
                                    onMoved: (v) => root.setAdjust(modelData.key, modelData.step ? Math.round(v) : v)
                                    onReleased: root.commitAdjust(modelData.key)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
