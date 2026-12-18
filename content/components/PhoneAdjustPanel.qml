import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Templates as T
import Main
import "../views"

// Phone Adjust sheet: a strip of groups, then either the ruler (a row of the
// group's values, the selected one on the ruler) or the group's full list of
// controls (the desktop sections, shown without headers). Settings chooses
// between them (AppState.phoneRuler); a group with nothing for the ruler
// (point curve) shows its list.
//
// Entries of a group:
//   slider  {title, key, from, to, def, dec, get?, set?, toPos?, fromPos?, step?, suffix?, after?, preview?}
//   colour  {title, color, modes: [slider with `tab`]}: Hue / Sat / Lum tabs over the ruler
//   options {type: "options", title, options: [{label, value}], get, set}: buttons instead of the ruler
//   action  {type: "action", title, isOn, run, hint}: a toggle chip (white balance picker)
Item {
    id: root

    property var viewport: null
    property int groupIndex: 0
    // Selected entry and tab per group (by group name).
    property var selected: ({})
    property var tabs: ({})
    // Height the sheet asks for in ruler mode: constants, not the children's
    // heights (those follow the sheet's height).
    readonly property int preferredHeight: 44 + 1 + 6 + 48 + 4 + ruler.implicitHeight + 14

    readonly property bool blackAndWhite: viewport ? viewport.profileIndex === 2 : false
    // HSL and grading have no effect on black and white.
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
    ].filter(g => !blackAndWhite || (g.name !== "HSL" && g.name !== "Grading"))

    readonly property var group: groups[Math.min(groupIndex, groups.length - 1)]
    readonly property var params: paramsFor(group.name)
    readonly property bool showList: !AppState.phoneRuler || params.length === 0
    readonly property int paramIndex: Math.min(selected[group.name] || 0, Math.max(0, params.length - 1))
    readonly property var entry: params.length > 0 ? params[paramIndex] : null
    readonly property int tabIndex: entry && entry.modes ? Math.min(tabs[group.name] || 0, entry.modes.length - 1) : 0
    // The slider on the ruler (an entry, or its tab).
    readonly property var param: !entry || entry.type ? null : entry.modes ? entry.modes[tabIndex] : entry

    function p(title, key, from, to, def, extra) {
        const o = { title: title, key: key, from: from, to: to, def: def, dec: 0 }
        for (const k in extra || {}) o[k] = extra[k]
        return o
    }
    function colour(title, color, modes) { return { title: title, color: color, modes: modes } }
    function options(title, opts, get, set) { return { type: "options", title: title, options: opts, get: get, set: set } }
    readonly property var onOff: [{ label: "Off", value: false }, { label: "On", value: true }]

    function denoiseAfter() {
        if (viewport.denoiseEnabled && viewport.denoiseAmount > 0)
            viewport.startAsyncDenoise(AppState.previewDenoiseFull, viewport.zoom, viewport.visibleImageRect())
    }

    readonly property var bandNames: ["Red", "Orange", "Yellow", "Green", "Aqua", "Blue", "Purple", "Magenta"]
    readonly property var bandColors: ["#ef4444", "#f97316", "#eab308", "#22c55e", "#06b6d4", "#3b82f6", "#a855f7", "#d946ef"]

    // The ruler's entries per group. Same ranges and defaults as DevelopView
    // and LensPanel.
    function paramsFor(name) {
        if (!viewport) return []
        switch (name) {
        case "Light": {
            const kelvin = !viewport.isBitmapSource
            return [
                options("Profile", viewport.profileOptions, () => viewport.profile || "normal",
                        (v) => viewport.profile = v),
                p("Camera look", "cameraLookAmount", 0, 100, 0),
                { type: "action", title: "Pick white", isOn: () => viewport.pickingWhiteBalance,
                  run: () => viewport.pickingWhiteBalance = !viewport.pickingWhiteBalance,
                  hint: "Tap a neutral grey or white in the photo" },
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
            if (blackAndWhite)
                return bandNames.map((b, i) => p(b, "bwMix" + b, -100, 100, 0, { color: bandColors[i] }))
            return [p("Vibrance", "vibrance", -100, 100, 0), p("Saturation", "saturation", -100, 100, 0)]
        case "Curve": {
            const mode = options("Mode", [{ label: "Points", value: "manual" }, { label: "Parametric", value: "parametric" }],
                                 () => viewport.toneCurveMode, (v) => viewport.toneCurveMode = v)
            // Points are edited on the curve: the list shows it.
            if (viewport.toneCurveMode !== "parametric") return []
            return [mode,
                p("Highlights", "toneCurveHighlights", -100, 100, 0), p("Lights", "toneCurveLights", -100, 100, 0),
                p("Darks", "toneCurveDarks", -100, 100, 0), p("Shadows", "toneCurveShadows", -100, 100, 0),
                p("Shadows split", "toneCurveSplitShadows", 10, 70, 25), p("Mid split", "toneCurveSplitMid", 20, 80, 50),
                p("Highlights split", "toneCurveSplitHighlights", 30, 90, 75)]
        }
        case "HSL":
            return bandNames.map((b, i) => colour(b, bandColors[i], [
                p("Hue", "hsl" + b + "Hue", -100, 100, 0, { tab: "Hue" }),
                p("Saturation", "hsl" + b + "Saturation", -100, 100, 0, { tab: "Sat" }),
                p("Luminance", "hsl" + b + "Luminance", -100, 100, 0, { tab: "Lum" })]))
        case "Grading":
            return ["Shadows", "Midtones", "Highlights"].map(r => colour(r, null, [
                p("Hue", "cg" + r + "Hue", 0, 360, 0, { tab: "Hue", suffix: "°", unsigned: true }),
                p("Saturation", "cg" + r + "Saturation", 0, 100, 0, { tab: "Sat" }),
                p("Luminance", "cg" + r + "Luminance", -100, 100, 0, { tab: "Lum" })]))
                .concat([p("Balance", "cgBalance", -100, 100, 0), p("Blending", "cgBlending", 0, 100, 50)])
        case "Detail":
            return [
                p("Sharpening", "sharpness", 0, 100, 0),
                // The edge mask shows in black and white while these move (Alt on the desktop).
                p("Masking", "sharpenMask", 0, 100, 0, { preview: true }),
                p("Feather", "maskFeather", 0, 100, 0, { preview: true }),
                p("Focus", "focusDetect", 0, 100, 0, { preview: true }),
                options("Denoise", onOff, () => viewport.denoiseEnabled,
                        (v) => { viewport.denoiseEnabled = v; if (v) denoiseAfter() }),
                p("Noise", "denoiseAmount", 0, 100, 0, {
                    // A strength above zero turns denoise on.
                    set: (v) => { viewport.denoiseAmount = v; if (v > 0 && !viewport.denoiseEnabled) viewport.denoiseEnabled = true },
                    after: denoiseAfter }),
                p("Color noise", "denoiseColor", 0, 100, 50, { after: denoiseAfter })]
        case "Effects":
            return [
                p("Clarity", "clarity", -100, 100, 0), p("Dehaze", "dehaze", -100, 100, 0),
                p("Structure", "structure", -100, 100, 0), p("Centrè", "centre", -100, 100, 0),
                p("Vignette", "vignetteAmount", -100, 100, 0), p("Midpoint", "vignetteMidpoint", 0, 100, 50),
                p("Roundness", "vignetteRoundness", -100, 100, 0), p("Feather", "vignetteFeather", 1, 100, 50),
                p("Grain", "grainAmount", 0, 100, 0), p("Grain size", "grainSize", 0.1, 5, 1, { dec: 1 }),
                p("Roughness", "grainRoughness", 0, 1, 0.5, { dec: 2 })]
        case "Lens":
            // Brand and lens are chosen in the list (Settings: ruler off).
            return [
                options("Profile", onOff, () => viewport.lensProfileEnabled, (v) => viewport.lensProfileEnabled = v),
                p("Distortion", "lensProfileDistortion", 0, 100, 50),
                p("Aberration", "lensProfileCA", 0, 100, 50),
                p("Vignetting", "lensProfileVignetting", 0, 100, 50)]
        case "Calibration":
            return [p("Shadows tint", "calibShadowsTint", -100, 100, 0)].concat(
                [["Red", "#ef4444"], ["Green", "#22c55e"], ["Blue", "#3b82f6"]].map(c => colour(c[0], c[1], [
                    p("Hue", "calib" + c[0] + "Hue", -100, 100, 0, { tab: "Hue" }),
                    p("Saturation", "calib" + c[0] + "Sat", -100, 100, 0, { tab: "Sat" })])))
        }
        return []
    }

    function valueOf(q) { return q.get ? q.get() : viewport[q.key] }
    function setValue(q, v) {
        if (q.step) v = Math.round(v / q.step) * q.step
        else v = Number(v.toFixed(q.dec))
        v = Math.max(q.from, Math.min(q.to, v))
        if (q.set) q.set(v)
        else viewport[q.key] = v
    }
    function toPos(q, v) { return q.toPos ? q.toPos(v) : (v - q.from) / (q.to - q.from) }
    function fromPos(q, t) { return q.fromPos ? q.fromPos(t) : q.from + t * (q.to - q.from) }
    function changedSlider(q) { return Math.abs(valueOf(q) - q.def) > (q.dec ? 0.5 * Math.pow(10, -q.dec) : 0.5) }
    function changed(e) {
        if (e.type) return false
        return e.modes ? e.modes.some(changedSlider) : changedSlider(e)
    }
    function format(q, v) {
        const s = Math.abs(v).toFixed(q.dec)
        const sign = q.unsigned || q.from >= 0 || Number(s) === 0 ? "" : v > 0 ? "+" : "−"
        return sign + s + (q.suffix || "")
    }
    function chipValue(e) {
        if (e.type === "options") {
            const v = e.get()
            const o = e.options.find(x => x.value === v)
            return o ? o.label : ""
        }
        if (e.type === "action" || e.modes) return ""
        return format(e, valueOf(e))
    }
    function commit(q) {
        if (q.after) q.after()
        viewport.commitEdit()
    }
    function select(index) {
        const s = Object.assign({}, selected)
        s[group.name] = index
        selected = s
    }
    function selectTab(index) {
        const t = Object.assign({}, tabs)
        t[group.name] = index
        tabs = t
    }

    // Leaving the group or the sheet ends the white balance pick.
    onGroupChanged: if (viewport) viewport.pickingWhiteBalance = false
    onVisibleChanged: if (!visible && viewport) viewport.pickingWhiteBalance = false

    Rectangle { anchors.fill: parent; color: Theme.surface }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Groups.
        ListView {
            id: groupList
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 44
            orientation: ListView.Horizontal
            clip: true
            model: root.groups
            currentIndex: root.groupIndex
            boundsBehavior: Flickable.StopAtBounds
            leftMargin: 8
            rightMargin: 8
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
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        // Ruler mode: the group's entries, then the ruler (or the entry's options).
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
            currentIndex: root.paramIndex
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: T.AbstractButton {
                id: chip
                required property var modelData
                required property int index
                readonly property bool current: index === root.paramIndex
                readonly property bool on: modelData.type === "action" && modelData.isOn()
                height: 36
                y: (ListView.view.height - height) / 2
                width: chipRow.implicitWidth + 24
                onClicked: {
                    root.select(index)
                    if (modelData.type === "action") modelData.run()
                }
                // Double-tap resets a value (every tab of a colour).
                onDoubleClicked: {
                    if (modelData.type) return
                    for (const q of modelData.modes || [modelData]) root.setValue(q, q.def)
                    root.commit(modelData.modes ? modelData.modes[0] : modelData)
                }
                background: Rectangle {
                    radius: height / 2
                    color: chip.current ? Theme.foreground : Theme.secondary
                    border.width: chip.on ? 2 : 0
                    border.color: Theme.accent
                }
                contentItem: Item {
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle {
                            visible: !!chip.modelData.color
                            width: 10; height: 10; radius: 5
                            anchors.verticalCenter: parent.verticalCenter
                            color: chip.modelData.color || "transparent"
                        }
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
                            visible: text !== ""
                            text: root.chipValue(chip.modelData)
                            font: Theme.fontSmall
                            color: chip.current ? Theme.background : Theme.foreground
                        }
                    }
                }
            }
        }

        Item {
            visible: !root.showList
            Layout.fillWidth: true
            Layout.preferredHeight: ruler.implicitHeight
            Layout.topMargin: 4

            RulerScrubber {
                id: ruler
                anchors.fill: parent
                visible: root.param !== null
                // Colour entries: the tabs take the label's place.
                label: root.param && !root.entry.modes ? root.param.title : ""
                valueText: root.param && !root.entry.modes ? root.format(root.param, root.valueOf(root.param)) : ""
                position: root.param ? root.toPos(root.param, root.valueOf(root.param)) : 0.5
                defaultPosition: root.param ? root.toPos(root.param, root.param.def) : 0.5
                onMoved: (t) => {
                    root.setValue(root.param, root.fromPos(root.param, t))
                    if (root.param.preview) root.viewport.showSharpenMask = root.viewport.sharpenMask > 0
                }
                onReleased: {
                    if (root.param.preview) root.viewport.showSharpenMask = false
                    root.commit(root.param)
                }
                onReset: {
                    root.setValue(root.param, root.param.def)
                    root.commit(root.param)
                }
            }

            // Hue / Sat / Lum of a colour entry, with the value of the open tab.
            Row {
                visible: root.param !== null && !!root.entry.modes
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                spacing: 4
                Repeater {
                    model: root.entry && root.entry.modes ? root.entry.modes : []
                    delegate: T.AbstractButton {
                        id: tab
                        required property var modelData
                        required property int index
                        readonly property bool current: index === root.tabIndex
                        height: 30
                        width: tabText.implicitWidth + 20
                        onClicked: root.selectTab(index)
                        background: Rectangle {
                            radius: height / 2
                            color: tab.current ? Theme.secondary : "transparent"
                        }
                        contentItem: Text {
                            id: tabText
                            text: tab.modelData.tab + (tab.current ? "  " + root.format(tab.modelData, root.valueOf(tab.modelData)) : "")
                            font: tab.current ? Theme.fontMedium : Theme.fontSmall
                            color: tab.current ? Theme.foreground : Theme.mutedFg
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            // Options of a selector entry (profile, curve mode, on / off).
            Flow {
                visible: !!root.entry && root.entry.type === "options"
                anchors.centerIn: parent
                width: parent.width - 24
                spacing: 8
                Repeater {
                    model: root.entry && root.entry.type === "options" ? root.entry.options : []
                    delegate: T.AbstractButton {
                        id: option
                        required property var modelData
                        readonly property bool current: root.entry.get() === modelData.value
                        height: 40
                        width: Math.max(72, optionText.implicitWidth + 28)
                        onClicked: {
                            root.entry.set(modelData.value)
                            root.viewport.commitEdit()
                        }
                        background: Rectangle {
                            radius: height / 2
                            color: option.current ? Theme.foreground : Theme.secondary
                        }
                        contentItem: Text {
                            id: optionText
                            text: option.modelData.label
                            font: Theme.fontRegular
                            color: option.current ? Theme.background : Theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            Text {
                visible: !!root.entry && root.entry.type === "action"
                anchors.centerIn: parent
                width: parent.width - 32
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.entry && root.entry.type === "action"
                      ? (root.entry.isOn() ? root.entry.hint : "Tap " + root.entry.title + " again to pick another spot") : ""
                font: Theme.fontRegular
                color: Theme.mutedFg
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
