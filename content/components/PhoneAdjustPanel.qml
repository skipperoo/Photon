import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Templates as T
import Main
import "../views"

// Phone Adjust sheet: a strip of groups, then either the ruler (a row of the
// group's values, the selected one on the ruler) or the group's full list of
// controls (the desktop sections, shown without headers).
Item {
    id: root

    property var viewport: null
    property bool listMode: false
    property int groupIndex: 0
    // Selected value per group (by group name).
    property var selected: ({})
    // Height the sheet asks for: short for the ruler, taller for the list.
    // Constants, not the children's heights: those follow the sheet's height.
    readonly property int preferredHeight: showList ? Math.round(window.height * 0.45) : 44 + 1 + 54 + ruler.implicitHeight + 14

    readonly property var group: groups[groupIndex]
    readonly property var params: paramsFor(group.name)
    readonly property bool showList: listMode || params.length === 0
    readonly property int paramIndex: Math.min(selected[group.name] || 0, Math.max(0, params.length - 1))
    readonly property var param: params.length > 0 ? params[paramIndex] : null

    readonly property var groups: [
        { name: "Light", sections: ["Profile", "Camera Look", "Light"] },
        { name: "Color", sections: ["Presence", "Black & White Mix"] },
        { name: "Curve", sections: ["Tone Curve"] },
        { name: "HSL", sections: ["HSL"] },
        { name: "Grading", sections: ["Color Grading"] },
        { name: "Detail", sections: ["Detail"] },
        { name: "Effects", sections: ["Effects", "Creative"] },
        { name: "Lens", sections: [] },
        { name: "Calibration", sections: ["Calibration"] }
    ]

    function p(title, key, from, to, def, extra) {
        const o = { title: title, key: key, from: from, to: to, def: def, dec: 0 }
        for (const k in extra || {}) o[k] = extra[k]
        return o
    }

    function denoiseAfter() {
        if (viewport.denoiseEnabled && viewport.denoiseAmount > 0)
            viewport.startAsyncDenoise(AppState.previewDenoiseFull, viewport.zoom, viewport.visibleImageRect())
    }

    // The ruler's values per group; groups without any (HSL, Grading, Lens)
    // open in list mode. Same ranges and defaults as DevelopView.
    function paramsFor(name) {
        if (!viewport) return []
        switch (name) {
        case "Light": {
            const kelvin = !viewport.isBitmapSource
            return [
                kelvin ? p("Temp", "temperatureKelvin", SliderRamps.kelvinMin, SliderRamps.kelvinMax, viewport.asShotKelvin,
                           { toPos: SliderRamps.kelvinToPosition, fromPos: SliderRamps.positionToKelvin, step: 10, suffix: " K", unsigned: true })
                       : p("Temp", "temperature", -100, 100, 0),
                p("Tint", "tint", -100, 100, 0),
                p("Exposure", "exposure", -5, 5, 0, { dec: 2 }),
                p("Contrast", "contrast", -100, 100, 0, {
                    get: () => Math.round((viewport.contrast - 1.0) * 200.0),
                    set: (v) => viewport.contrast = 1.0 + Math.round(v) / 200.0 }),
                p("Highlights", "highlights", -100, 100, 0),
                p("Shadows", "shadows", -100, 100, 0),
                p("Whites", "whites", -100, 100, 0),
                p("Blacks", "blacks", -100, 100, 0)
            ]
        }
        case "Color":
            return viewport.profileIndex === 2 ? [] : [p("Vibrance", "vibrance", -100, 100, 0), p("Saturation", "saturation", -100, 100, 0)]
        case "Curve":
            return viewport.toneCurveMode !== "parametric" ? [] : [
                p("Highlights", "toneCurveHighlights", -100, 100, 0), p("Lights", "toneCurveLights", -100, 100, 0),
                p("Darks", "toneCurveDarks", -100, 100, 0), p("Shadows", "toneCurveShadows", -100, 100, 0)]
        case "Detail":
            return [
                p("Sharpening", "sharpness", 0, 100, 0), p("Masking", "sharpenMask", 0, 100, 0),
                // The ruler has no switch: a strength above zero turns denoise on.
                p("Noise", "denoiseAmount", 0, 100, 0, {
                    set: (v) => { viewport.denoiseAmount = v; if (v > 0 && !viewport.denoiseEnabled) viewport.denoiseEnabled = true },
                    after: denoiseAfter }),
                p("Color noise", "denoiseColor", 0, 100, 50, { after: denoiseAfter })]
        case "Effects":
            return [
                p("Clarity", "clarity", -100, 100, 0), p("Dehaze", "dehaze", -100, 100, 0),
                p("Structure", "structure", -100, 100, 0), p("Vignette", "vignetteAmount", -100, 100, 0),
                p("Grain", "grainAmount", 0, 100, 0)]
        case "Calibration":
            return [
                p("Shadows tint", "calibShadowsTint", -100, 100, 0),
                p("Red hue", "calibRedHue", -100, 100, 0), p("Red sat", "calibRedSat", -100, 100, 0),
                p("Green hue", "calibGreenHue", -100, 100, 0), p("Green sat", "calibGreenSat", -100, 100, 0),
                p("Blue hue", "calibBlueHue", -100, 100, 0), p("Blue sat", "calibBlueSat", -100, 100, 0)]
        }
        return []
    }

    function valueOf(q) { return q.get ? q.get() : viewport[q.key] }
    function setValue(q, v) {
        if (q.step) v = Math.round(v / q.step) * q.step
        else if (q.dec === 0) v = Math.round(v)
        v = Math.max(q.from, Math.min(q.to, v))
        if (q.set) q.set(v)
        else viewport[q.key] = v
    }
    function toPos(q, v) { return q.toPos ? q.toPos(v) : (v - q.from) / (q.to - q.from) }
    function fromPos(q, t) { return q.fromPos ? q.fromPos(t) : q.from + t * (q.to - q.from) }
    function changed(q) { return Math.abs(valueOf(q) - q.def) > (q.dec ? 0.005 : 0.5) }
    function format(q, v) {
        const s = Math.abs(v).toFixed(q.dec)
        const sign = q.unsigned || q.from >= 0 || Number(s) === 0 ? "" : v > 0 ? "+" : "−"
        return sign + s + (q.suffix || "")
    }
    function commit(q) {
        if (q.after) q.after()
        viewport.commitEdit()
    }

    Rectangle { anchors.fill: parent; color: Theme.surface }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Groups, and the ruler / list switch.
        RowLayout {
            id: strip
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 44
            spacing: 0
            ListView {
                id: groupList
                Layout.fillWidth: true
                Layout.fillHeight: true
                orientation: ListView.Horizontal
                clip: true
                model: root.groups
                currentIndex: root.groupIndex
                boundsBehavior: Flickable.StopAtBounds
                leftMargin: 8
                delegate: T.AbstractButton {
                    id: groupButton
                    required property var modelData
                    required property int index
                    readonly property bool current: index === root.groupIndex
                    height: ListView.view.height
                    width: groupText.implicitWidth + 24
                    onClicked: root.groupIndex = index
                    contentItem: Text {
                        id: groupText
                        text: groupButton.modelData.name
                        font: groupButton.current ? Theme.fontMedium : Theme.fontRegular
                        color: groupButton.current ? Theme.foreground : Theme.mutedFg
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        color: "transparent"
                        Rectangle {
                            visible: groupButton.current
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: groupText.implicitWidth; height: 2; radius: 1
                            color: Theme.accent
                        }
                    }
                }
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            }
            T.Button {
                visible: root.params.length > 0
                Layout.preferredWidth: Theme.touchTarget
                Layout.fillHeight: true
                onClicked: root.listMode = !root.listMode
                background: null
                contentItem: Item {
                    PhotonIcon {
                        anchors.centerIn: parent
                        name: root.listMode ? "ruler" : "list"
                        size: 20
                        color: Theme.foreground
                    }
                }
                Accessible.name: root.listMode ? "Show the ruler" : "Show all sliders"
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        // Ruler mode: the group's values, then the ruler.
        ListView {
            id: chipsRow
            visible: !root.showList
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 48 : 0
            Layout.topMargin: 6
            orientation: ListView.Horizontal
            spacing: 6
            leftMargin: 10
            rightMargin: 10
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.params
            delegate: T.AbstractButton {
                id: chip
                required property var modelData
                required property int index
                readonly property bool current: index === root.paramIndex
                height: 36
                y: (ListView.view.height - height) / 2
                width: chipRow.implicitWidth + 24
                onClicked: {
                    const s = Object.assign({}, root.selected)
                    s[root.group.name] = index
                    root.selected = s
                }
                onDoubleClicked: {
                    root.setValue(modelData, modelData.def)
                    root.commit(modelData)
                }
                background: Rectangle {
                    radius: height / 2
                    color: chip.current ? Theme.foreground : Theme.secondary
                }
                contentItem: Item {
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle {
                            visible: root.changed(chip.modelData)
                            width: 5; height: 5; radius: 2.5
                            anchors.verticalCenter: parent.verticalCenter
                            color: Theme.accent
                        }
                        Text {
                            text: chip.modelData.title
                            font: Theme.fontSmall
                            color: chip.current ? Theme.background : Theme.mutedFg
                        }
                        Text {
                            text: root.format(chip.modelData, root.valueOf(chip.modelData))
                            font: Theme.fontSmall
                            color: chip.current ? Theme.background : Theme.foreground
                        }
                    }
                }
            }
        }

        RulerScrubber {
            id: ruler
            visible: !root.showList && root.param !== null
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            Layout.topMargin: 4
            label: root.param ? root.param.title : ""
            valueText: root.param ? root.format(root.param, root.valueOf(root.param)) : ""
            position: root.param ? root.toPos(root.param, root.valueOf(root.param)) : 0.5
            defaultPosition: root.param ? root.toPos(root.param, root.param.def) : 0.5
            onMoved: (t) => root.setValue(root.param, root.fromPos(root.param, t))
            onReleased: root.commit(root.param)
            onReset: {
                root.setValue(root.param, root.param.def)
                root.commit(root.param)
            }
        }

        // List mode: the desktop controls for the group.
        DevelopView {
            visible: root.showList && root.group.name !== "Lens"
            Layout.fillWidth: true
            Layout.fillHeight: visible
            viewport: root.viewport
            compact: true
            sections: root.group.sections.length > 0 ? root.group.sections : ["-"]
            background: null
        }
        LensPanel {
            visible: root.showList && root.group.name === "Lens"
            Layout.fillWidth: true
            Layout.fillHeight: visible
            viewport: root.viewport
            viewTopPadding: 4
        }
        Item { visible: !root.showList; Layout.fillHeight: true }
    }
}
