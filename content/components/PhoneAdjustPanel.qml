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
//   slider  {title, key, from, to, def, dec, get?, set?, toPos?, fromPos?, step?, suffix?, after?, preview?,
//            labels?}: `labels` makes a stepped ruler (one stop per label, see options())
//   tabbed  {title, color?, modes: [slider with `tab`], toggle?: {get, set}}: tabs over the ruler
//           (Hue / Sat / Lum, Sharpening's parts...); `toggle` adds an on / off switch beside them
//   lens    {type: "lens", title}: the lens profile switch and pickers instead of the ruler
// A `stacked` group (Color) shows all its sliders as rulers, without chips.
// `side` (landscape: the sheet beside the photo): the controls stand parallel
// to the short side, the chips in a column beside a vertical ruler, and the
// lists become a row of vertical faders (Curve and Lens keep their lists).
Item {
    id: root

    property var viewport: null
    property bool side: false
    property int groupIndex: 0
    // Selected entry and tab per group (by group name).
    property var selected: ({})
    property var tabs: ({})
    // Height the sheet asks for in ruler mode: constants, not the children's
    // heights (those follow the sheet's height).
    readonly property int preferredHeight: stacked ? 44 + 1 + 6 + 2 * ruler.implicitHeight + 8 + 14
                                                   : 44 + 1 + 6 + 48 + 4 + ruler.implicitHeight + 14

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
    readonly property bool stacked: !showList && group.name === "Color" && !blackAndWhite
    readonly property int paramIndex: Math.min(selected[group.name] || 0, Math.max(0, params.length - 1))
    readonly property var entry: params.length > 0 ? params[paramIndex] : null
    readonly property int tabIndex: entry && entry.modes ? Math.min(tabs[group.name + "/" + paramIndex] || 0, entry.modes.length - 1) : 0
    // The slider on the ruler (an entry, or its tab).
    readonly property var param: !entry || entry.type ? null : entry.modes ? entry.modes[tabIndex] : entry

    function p(title, key, from, to, def, extra) {
        const o = { title: title, key: key, from: from, to: to, def: def, dec: 0 }
        for (const k in extra || {}) o[k] = extra[k]
        return o
    }
    function colour(title, color, modes, extra) {
        const o = { title: title, color: color, modes: modes }
        for (const k in extra || {}) o[k] = extra[k]
        return o
    }
    // A choice as a stepped ruler: one stop per option, the label as its value.
    function options(title, opts, get, set, def) {
        const index = (v) => Math.max(0, opts.findIndex(o => o.value === v))
        return p(title, "", 0, opts.length - 1, index(def), {
            step: 1, labels: opts.map(o => o.label),
            get: () => index(get()),
            set: (i) => { const v = opts[Math.round(i)].value; if (v !== get()) set(v) } })
    }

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
                        (v) => viewport.profile = v, "normal"),
                p("Camera look", "cameraLookAmount", 0, 100, 0),
                // The white balance picker is a button on Temp's ruler.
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
        case "Curve":
            // Points are edited on the curve: the list shows it (points only on
            // phones, see ToneCurve).
            return []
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
                colour("Sharpening", null, [
                    p("Amount", "sharpness", 0, 100, 0, { tab: "Amount" }),
                    // The edge mask shows in black and white while these move (Alt on the desktop).
                    p("Masking", "sharpenMask", 0, 100, 0, { tab: "Masking", preview: true }),
                    p("Feather", "maskFeather", 0, 100, 0, { tab: "Feather", preview: true }),
                    p("Focus", "focusDetect", 0, 100, 0, { tab: "Focus", preview: true })]),
                colour("Denoise", null, [
                    p("Noise", "denoiseAmount", 0, 100, 0, {
                        tab: "Noise",
                        // A strength above zero turns denoise on.
                        set: (v) => { viewport.denoiseAmount = v; if (v > 0 && !viewport.denoiseEnabled) viewport.denoiseEnabled = true },
                        after: denoiseAfter }),
                    p("Color", "denoiseColor", 0, 100, 50, { tab: "Color", after: denoiseAfter })], {
                    toggle: { get: () => viewport.denoiseEnabled,
                              set: (v) => { viewport.denoiseEnabled = v; if (v) denoiseAfter(); viewport.commitEdit() } } })]
        case "Effects":
            return [
                p("Clarity", "clarity", -100, 100, 0), p("Dehaze", "dehaze", -100, 100, 0),
                p("Structure", "structure", -100, 100, 0), p("Centrè", "centre", -100, 100, 0),
                colour("Vignette", null, [
                    p("Amount", "vignetteAmount", -100, 100, 0, { tab: "Amount" }),
                    p("Midpoint", "vignetteMidpoint", 0, 100, 50, { tab: "Midpoint" }),
                    p("Roundness", "vignetteRoundness", -100, 100, 0, { tab: "Round" }),
                    p("Feather", "vignetteFeather", 1, 100, 50, { tab: "Feather" })]),
                colour("Grain", null, [
                    p("Amount", "grainAmount", 0, 100, 0, { tab: "Amount" }),
                    p("Size", "grainSize", 0.1, 5, 1, { tab: "Size", dec: 1 }),
                    p("Roughness", "grainRoughness", 0, 1, 0.5, { tab: "Rough", dec: 2 })])]
        case "Lens":
            return [
                { type: "lens", title: "Profile" },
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
        if (q.labels) return q.labels[Math.round(v)] || ""
        const s = Math.abs(v).toFixed(q.dec)
        const sign = q.unsigned || q.from >= 0 || Number(s) === 0 ? "" : v > 0 ? "+" : "−"
        return sign + s + (q.suffix || "")
    }
    function chipValue(e) {
        if (e.type === "lens") return viewport.lensProfileEnabled ? "On" : "Off"
        if (e.toggle) return e.toggle.get() ? "" : "Off"
        if (e.modes) return ""
        return format(e, valueOf(e))
    }
    // Side lists: every slider of the group as a fader, tabbed entries one
    // per tab (`toggle` on the entry's first).
    readonly property bool showFaders: side && showList && params.length > 0 && group.name !== "Lens"
    readonly property var faders: {
        const out = []
        for (const e of params) {
            if (e.type) continue
            if (e.modes) e.modes.forEach((m, i) => out.push({ q: m, title: e.title, sub: m.tab, color: e.color, toggle: i === 0 ? e.toggle : null }))
            else out.push({ q: e, title: e.title, sub: "", color: e.color, toggle: null })
        }
        return out
    }
    readonly property bool tempParam: !!param && (param.key === "temperatureKelvin" || param.key === "temperature")
    readonly property bool picking: !!viewport && viewport.pickingWhiteBalance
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
        t[group.name + "/" + paramIndex] = index  // per entry: Sharpening and Denoise keep their own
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

        // Ruler mode: the group's entries, then the ruler (or the lens picker);
        // side by side in a side sheet.
        GridLayout {
            visible: !root.showList
            columns: root.side ? 2 : 1
            rowSpacing: 0
            columnSpacing: 0
            Layout.fillWidth: true
            Layout.fillHeight: root.side

        ListView {
            id: chipsRow
            visible: !root.showList && !root.stacked
            Layout.fillWidth: !root.side
            Layout.fillHeight: root.side
            Layout.preferredWidth: root.side ? 160 : -1
            Layout.leftMargin: root.side ? 8 : 0  // a vertical list ignores its delegates' x
            Layout.preferredHeight: visible && !root.side ? 48 : -1
            Layout.topMargin: 6
            Layout.bottomMargin: root.side ? 6 : 0
            orientation: root.side ? ListView.Vertical : ListView.Horizontal
            spacing: 6
            leftMargin: root.side ? 0 : 10
            rightMargin: root.side ? 0 : 10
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
                // Side sheet: the open entry's tabs (and its switch) unfold under it.
                readonly property bool open: root.side && current && !!modelData.modes
                height: 36 + (open ? subRows.implicitHeight + 4 : 0)
                // Its tabs in view once they have unfolded.
                onHeightChanged: if (open) Qt.callLater(() => chipsRow.positionViewAtIndex(index, ListView.Contain))
                y: root.side ? 0 : (ListView.view.height - height) / 2
                width: root.side ? ListView.view.width - 6 : chipRow.implicitWidth + 24
                onClicked: root.select(index)
                // Double-tap resets a value (every tab of a colour).
                onDoubleClicked: {
                    if (modelData.type) return
                    for (const q of modelData.modes || [modelData]) root.setValue(q, q.def)
                    root.commit(modelData.modes ? modelData.modes[0] : modelData)
                }
                background: Item {
                    Rectangle {
                        width: parent.width
                        height: 36
                        radius: height / 2
                        color: chip.current ? Theme.foreground : Theme.secondary
                    }
                }
                contentItem: Item {
                    Row {
                        id: chipRow
                        // Side: the name at the left, the value at the right.
                        x: root.side ? 12 : (parent.width - width) / 2
                        y: (36 - height) / 2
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
                            visible: !root.side && text !== ""
                            text: root.chipValue(chip.modelData)
                            font: Theme.fontSmall
                            color: chip.current ? Theme.background : Theme.foreground
                        }
                    }
                    Text {
                        visible: root.side
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        y: (36 - height) / 2
                        text: root.chipValue(chip.modelData)
                        font: Theme.fontSmall
                        color: chip.current ? Theme.background : Theme.foreground
                    }
                    Rectangle {
                        visible: chip.open
                        x: 12; y: 40
                        width: 2; height: subRows.height
                        color: Theme.highlight
                    }
                    Column {
                        id: subRows
                        visible: chip.open
                        x: 12
                        y: 40
                        width: parent.width - 12
                        leftPadding: 12
                        spacing: 2
                        RowLayout {
                            visible: !!chip.modelData.toggle
                            width: subRows.width - subRows.leftPadding
                            height: 32
                            Text { Layout.fillWidth: true; leftPadding: 10; text: "On"; font: Theme.fontSmall; color: Theme.mutedFg }
                            PhotonSwitch {
                                padding: 0
                                checked: chip.open && !!chip.modelData.toggle && chip.modelData.toggle.get()
                                onToggled: chip.modelData.toggle.set(checked)
                            }
                        }
                        Repeater {
                            model: chip.open ? chip.modelData.modes : []
                            delegate: T.AbstractButton {
                                id: subTab
                                required property var modelData
                                required property int index
                                readonly property bool current: index === root.tabIndex
                                width: subRows.width - subRows.leftPadding
                                height: 32
                                onClicked: root.selectTab(index)
                                background: Rectangle { radius: height / 2; color: subTab.current ? Theme.secondary : "transparent" }
                                contentItem: RowLayout {
                                    Text {
                                        Layout.fillWidth: true
                                        leftPadding: 10
                                        text: subTab.modelData.tab
                                        font: subTab.current ? Theme.fontMedium : Theme.fontSmall
                                        color: subTab.current ? Theme.foreground : Theme.mutedFg
                                    }
                                    Text {
                                        rightPadding: 10
                                        text: root.format(subTab.modelData, root.valueOf(subTab.modelData))
                                        font: Theme.fontSmall
                                        color: subTab.current ? Theme.foreground : Theme.mutedFg
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Item {
            visible: !root.showList && !root.stacked
            Layout.fillWidth: true
            Layout.fillHeight: root.side
            Layout.preferredHeight: root.side ? -1 : ruler.implicitHeight
            Layout.topMargin: root.side ? 10 : 4
            Layout.bottomMargin: root.side ? 10 : 0

            RulerScrubber {
                id: ruler
                anchors.fill: parent
                vertical: root.side
                visible: root.param !== null
                stops: root.param && root.param.labels ? root.param.labels.length : 0
                // Tabbed entries: the tabs take the label's place. Picking the
                // white balance: the hint takes it.
                label: !root.param ? ""
                       : root.entry.modes ? (root.side ? root.param.tab : "")
                       : root.tempParam && root.picking ? "Tap a neutral spot for white balance"
                       : root.param.title
                valueText: !root.param || (root.entry.modes && !root.side) || (root.tempParam && root.picking) ? ""
                           : root.format(root.param, root.valueOf(root.param))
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

            // Temp: the white balance picker, on the label's line, at the right.
            PhoneIconButton {
                visible: root.tempParam
                anchors.right: parent.right
                anchors.rightMargin: 6
                y: ruler.labelCenterY - height / 2
                iconName: "pipette"
                label: "Pick the white balance"
                highlighted: root.picking
                background: Rectangle {
                    radius: Theme.radiusLg
                    color: root.picking ? Theme.secondary : parent.pressed ? Theme.highlight : "transparent"
                }
                onClicked: root.viewport.pickingWhiteBalance = !root.picking
            }

            // The tabs of a tabbed entry (with the value of the open one), and
            // its switch when it has one (Denoise).
            Row {
                visible: root.param !== null && !!root.entry.modes && !root.side
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                spacing: 4
                PhotonSwitch {
                    id: entrySwitch
                    visible: !!root.entry && !!root.entry.toggle
                    anchors.verticalCenter: parent.verticalCenter
                    padding: 0
                    checked: visible && root.entry.toggle.get()
                    onToggled: root.entry.toggle.set(checked)
                }
                Item { visible: entrySwitch.visible; width: 6; height: 1 }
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

            // Lens: corrections on / off and the profile (brand, lens).
            ColumnLayout {
                visible: !!root.entry && root.entry.type === "lens"
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    PhotonSwitch {
                        padding: 0
                        checked: root.viewport ? root.viewport.lensProfileEnabled : false
                        onToggled: {
                            root.viewport.lensProfileEnabled = checked
                            root.viewport.commitEdit()
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        text: !root.viewport ? ""
                              : root.viewport.lensProfileName !== "" ? root.viewport.lensProfileName
                              : "No matching lens profile"
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    PhotonComboBox {
                        id: brandCombo
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        model: ["Auto brand"].concat(root.viewport ? root.viewport.lensProfileMakers : [])
                        Binding on currentIndex {
                            value: {
                                if (!root.viewport || !root.viewport.lensProfileEffectiveMaker) return 0
                                return root.viewport.lensProfileMakers.indexOf(root.viewport.lensProfileEffectiveMaker) + 1
                            }
                        }
                        onActivated: (index) => {
                            root.viewport.lensProfileMaker = index === 0 ? "" : brandCombo.textAt(index)
                            root.viewport.commitEdit()
                        }
                    }
                    PhotonComboBox {
                        id: lensCombo
                        Layout.fillWidth: true
                        Layout.preferredWidth: 2
                        model: ["Auto lens"].concat(root.viewport ? root.viewport.lensProfileLenses : [])
                        Binding on currentIndex {
                            value: {
                                if (!root.viewport || !root.viewport.lensProfileEffectiveLens) return 0
                                return root.viewport.lensProfileLenses.indexOf(root.viewport.lensProfileEffectiveLens) + 1
                            }
                        }
                        onActivated: (index) => {
                            root.viewport.lensProfileLens = index === 0 ? "" : lensCombo.textAt(index)
                            root.viewport.commitEdit()
                        }
                    }
                }
            }
        }

        // Stacked group (Color): every slider on its own ruler (side by side
        // in a side sheet).
        GridLayout {
            visible: root.stacked
            Layout.columnSpan: root.side ? 2 : 1
            Layout.fillWidth: true
            Layout.fillHeight: root.side
            Layout.topMargin: root.side ? 10 : 6
            Layout.bottomMargin: root.side ? 10 : 0
            columns: root.side ? Math.max(1, root.params.length) : 1
            rowSpacing: 8
            columnSpacing: 0
            Repeater {
                model: root.stacked ? root.params : []
                delegate: RulerScrubber {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.fillHeight: root.side
                    Layout.preferredHeight: root.side ? -1 : implicitHeight
                    vertical: root.side
                    label: modelData.title
                    valueText: root.format(modelData, root.valueOf(modelData))
                    position: root.toPos(modelData, root.valueOf(modelData))
                    defaultPosition: root.toPos(modelData, modelData.def)
                    onMoved: (t) => root.setValue(modelData, root.fromPos(modelData, t))
                    onReleased: root.commit(modelData)
                    onReset: {
                        root.setValue(modelData, modelData.def)
                        root.commit(modelData)
                    }
                }
            }
        }
        }

        // Side lists: the group's sliders as vertical faders, scrolling sideways.
        ListView {
            visible: root.showFaders
            Layout.fillWidth: true
            Layout.fillHeight: visible
            orientation: ListView.Horizontal
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            leftMargin: 6
            rightMargin: 6
            model: root.showFaders ? root.faders : []
            delegate: ColumnLayout {
                id: fader
                required property var modelData
                readonly property var q: modelData.q
                readonly property bool temp: q.key === "temperatureKelvin" || q.key === "temperature"
                width: 72
                height: ListView.view.height
                spacing: 2
                // Denoise's switch, or the white balance picker over Temp; the same
                // slot on every fader, so their tracks line up.
                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    PhotonSwitch {
                        visible: !!fader.modelData.toggle
                        anchors.centerIn: parent
                        padding: 0
                        checked: visible && fader.modelData.toggle.get()
                        onToggled: fader.modelData.toggle.set(checked)
                    }
                    PhoneIconButton {
                        visible: fader.temp
                        anchors.centerIn: parent
                        iconName: "pipette"
                        label: "Pick the white balance"
                        highlighted: root.picking
                        onClicked: root.viewport.pickingWhiteBalance = !root.picking
                    }
                }
                Row {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 4
                    Rectangle {
                        visible: !!fader.modelData.color
                        width: 8; height: 8; radius: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: fader.modelData.color || "transparent"
                    }
                    Text {
                        width: Math.min(implicitWidth, 64 - (fader.modelData.color ? 12 : 0))
                        text: fader.modelData.title
                        font: Theme.fontSmall
                        color: Theme.mutedFg
                        elide: Text.ElideRight
                    }
                }
                Text {
                    // Kept when empty, for the same reason.
                    Layout.alignment: Qt.AlignHCenter
                    text: fader.modelData.sub
                    font: Theme.fontSmall
                    color: Theme.mutedFg
                }
                // A horizontal slider turned a quarter: its low end at the bottom.
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.topMargin: 6
                    Layout.bottomMargin: 6
                    PhotonSlider {
                        id: faderSlider
                        anchors.centerIn: parent
                        width: parent.height
                        height: 40
                        rotation: -90
                        from: 0
                        to: 1
                        defaultValue: root.toPos(fader.q, fader.q.def)
                        // Re-bound after a double-tap reset writes the value.
                        Binding on value { value: root.toPos(fader.q, root.valueOf(fader.q)) }
                        onMoved: {
                            root.setValue(fader.q, root.fromPos(fader.q, value))
                            if (fader.q.preview) root.viewport.showSharpenMask = root.viewport.sharpenMask > 0
                        }
                        onReleased: {
                            if (fader.q.preview) root.viewport.showSharpenMask = false
                            root.commit(fader.q)
                        }
                    }
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.bottomMargin: 8
                    text: root.format(fader.q, root.valueOf(fader.q))
                    font: Theme.fontValue
                    color: Theme.foreground
                }
            }
        }

        // List mode: the desktop controls for the group.
        DevelopView {
            visible: root.showList && !root.showFaders && root.group.name !== "Lens"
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
        Item { visible: !root.showList && !root.side; Layout.fillHeight: true }
    }
}
