import QtQuick
import QtQuick.Controls as T
import QtQuick.Layouts
import Main

// Bulk edit: set chosen develop sliders to the same value on every selected
// photo, whatever each photo had. A slider is included once moved (or ticked).
T.Dialog {
    id: root
    popupType: T.Popup.Item
    // In window coordinates (x / y below), wherever it is declared.
    parent: T.Overlay.overlay
    anchors.centerIn: fullScreen ? undefined : T.Overlay.overlay
    modal: true
    closePolicy: T.Popup.CloseOnEscape
    padding: 0
    // Phones (overlay under 640 px): the whole screen.
    readonly property bool fullScreen: T.Overlay.overlay ? T.Overlay.overlay.width < 640 : false
    width: fullScreen ? T.Overlay.overlay.width : Math.min(1120, T.Overlay.overlay ? T.Overlay.overlay.width - 40 : 1120)
    // Full screen keeps out of the status bar and the home indicator (iOS
    // draws edge to edge; the margins are 0 elsewhere).
    readonly property var safe: T.Overlay.overlay ? T.Overlay.overlay.SafeArea.margins : null
    x: 0
    y: fullScreen && safe ? safe.top : 0
    height: fullScreen ? T.Overlay.overlay.height - (safe ? safe.top + safe.bottom : 0) : Math.min(760, T.Overlay.overlay ? T.Overlay.overlay.height - 40 : 760)

    property int photoCount: 0
    // key -> slider value, only for the included sliders.
    property var values: ({})

    signal applyRequested(var settings)

    function band(name) {
        return { "label": "HSL " + name, "items": [
            { "key": "hsl" + name + "Hue", "label": "Hue", "from": -100, "to": 100, "def": 0 },
            { "key": "hsl" + name + "Saturation", "label": "Saturation", "from": -100, "to": 100, "def": 0 },
            { "key": "hsl" + name + "Luminance", "label": "Luminance", "from": -100, "to": 100, "def": 0 }
        ] }
    }
    function zone(name) {
        return [
            { "key": "cg" + name + "Hue", "label": name + " Hue", "from": 0, "to": 360, "def": 0 },
            { "key": "cg" + name + "Saturation", "label": name + " Saturation", "from": 0, "to": 100, "def": 0 },
            { "key": "cg" + name + "Luminance", "label": name + " Luminance", "from": -100, "to": 100, "def": 0 }
        ]
    }
    function s(key, label, from, to, def) {
        return { "key": key, "label": label, "from": from, "to": to, "def": def }
    }

    // The Develop panels' sliders (same ranges and defaults). Contrast is shown
    // as -100..100 and stored as 1 + v / 200, as in the Light panel.
    readonly property var sections: [
        { "label": "Light", "items": [
            s("temperature", "Temperature (from as shot)", -100, 100, 0), s("tint", "Tint", -100, 100, 0),
            s("exposure", "Exposure", -5, 5, 0), s("contrast", "Contrast", -100, 100, 0),
            s("highlights", "Highlights", -100, 100, 0), s("shadows", "Shadows", -100, 100, 0),
            s("whites", "Whites", -100, 100, 0), s("blacks", "Blacks", -100, 100, 0) ] },
        { "label": "Presence", "items": [
            s("vibrance", "Vibrance", -100, 100, 0), s("saturation", "Saturation", -100, 100, 0) ] },
        { "label": "Tone Curve (parametric)", "items": [
            s("toneCurveHighlights", "Highlights", -100, 100, 0), s("toneCurveLights", "Lights", -100, 100, 0),
            s("toneCurveDarks", "Darks", -100, 100, 0), s("toneCurveShadows", "Shadows", -100, 100, 0),
            s("toneCurveSplitShadows", "Shadows Split", 10, 70, 25), s("toneCurveSplitMid", "Mid Split", 20, 80, 50),
            s("toneCurveSplitHighlights", "Highlights Split", 30, 90, 75) ] },
        band("Red"), band("Orange"), band("Yellow"), band("Green"),
        band("Aqua"), band("Blue"), band("Purple"), band("Magenta"),
        { "label": "Black & White Mix", "items": [
            s("bwMixRed", "Red", -100, 100, 0), s("bwMixOrange", "Orange", -100, 100, 0),
            s("bwMixYellow", "Yellow", -100, 100, 0), s("bwMixGreen", "Green", -100, 100, 0),
            s("bwMixAqua", "Aqua", -100, 100, 0), s("bwMixBlue", "Blue", -100, 100, 0),
            s("bwMixPurple", "Purple", -100, 100, 0), s("bwMixMagenta", "Magenta", -100, 100, 0) ] },
        { "label": "Color Grading", "items": zone("Shadows").concat(zone("Midtones"), zone("Highlights"), [
            s("cgBalance", "Balance", -100, 100, 0), s("cgBlending", "Blending", 0, 100, 50) ]) },
        { "label": "Detail", "items": [
            s("sharpness", "Sharpening", 0, 100, 0), s("sharpenMask", "Masking", 0, 100, 0),
            s("maskFeather", "Feather", 0, 100, 0), s("focusDetect", "Focus", 0, 100, 0),
            { "key": "denoiseEnabled", "label": "Denoise", "toggle": true, "from": 0, "to": 1, "def": true },
            s("denoiseAmount", "Noise Reduction", 0, 100, 0), s("denoiseColor", "Color Noise", 0, 100, 50) ] },
        { "label": "Creative", "items": [
            s("grainAmount", "Grain Amount", 0, 100, 0), s("grainSize", "Grain Size", 0.1, 5, 1),
            s("grainRoughness", "Grain Roughness", 0, 1, 0.5), s("vignetteAmount", "Vignette Amount", -100, 100, 0),
            s("vignetteMidpoint", "Vignette Midpoint", 0, 100, 50), s("vignetteRoundness", "Vignette Roundness", -100, 100, 0),
            s("vignetteFeather", "Vignette Feather", 1, 100, 50) ] },
        { "label": "Effects", "items": [
            s("clarity", "Clarity", -100, 100, 0), s("dehaze", "Dehaze", -100, 100, 0),
            s("structure", "Structure", -100, 100, 0), s("centre", "Centrè", -100, 100, 0) ] },
        { "label": "Calibration", "items": [
            s("calibShadowsTint", "Shadows Tint", -100, 100, 0),
            s("calibRedHue", "Red Hue", -100, 100, 0), s("calibRedSat", "Red Saturation", -100, 100, 0),
            s("calibGreenHue", "Green Hue", -100, 100, 0), s("calibGreenSat", "Green Saturation", -100, 100, 0),
            s("calibBlueHue", "Blue Hue", -100, 100, 0), s("calibBlueSat", "Blue Saturation", -100, 100, 0) ] },
        { "label": "Camera Look", "items": [ s("cameraLookAmount", "Amount", 0, 100, 0) ] }
    ]

    function openFor(count) {
        photoCount = count
        values = ({})
        open()
    }

    function included(key) { return values[key] !== undefined }
    function setValue(key, v) {
        var next = Object.assign({}, values)
        next[key] = v
        values = next
    }
    function exclude(key) {
        var next = Object.assign({}, values)
        delete next[key]
        values = next
    }

    // The settings to write, in the stored units.
    function settings() {
        var out = {}
        for (var key in values)
            out[key] = key === "contrast" ? 1.0 + Math.round(values[key]) / 200.0 : values[key]
        return out
    }

    background: Rectangle {
        radius: root.fullScreen ? 0 : Theme.radiusLg
        color: Theme.background
        border.color: Theme.border
        border.width: 1
    }

    contentItem: ColumnLayout {
        spacing: 0

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 2
            Text { text: "Bulk edit"; color: Theme.foreground; font: Theme.fontLarge }
            Text {
                text: "Move a slider to include it: every included value replaces the current one on the "
                      + root.photoCount + (root.photoCount === 1 ? " selected photo." : " selected photos.")
                color: Theme.mutedFg
                font: Theme.fontSmall
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        T.ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 10
            clip: true
            contentWidth: availableWidth
            // The scrollbar gets its own lane on the right, so it never covers the sliders.
            rightPadding: vbar.width + 6
            // Placed explicitly: left to the style, it lands at x = 0, over the first column's checkboxes.
            T.ScrollBar.vertical: PhotonScrollBar {
                id: vbar
                parent: scroll
                x: scroll.width - width
                y: scroll.topPadding
                height: scroll.availableHeight
            }

            Flow {
                id: flow
                width: scroll.availableWidth
                bottomPadding: 24  // the last row's slider track sits below its implicit height
                spacing: 18
                // As many columns of at least 260 px as fit.
                readonly property int columns: Math.max(1, Math.floor((width + spacing) / (260 + spacing)))
                readonly property real columnWidth: (width - (columns - 1) * spacing) / columns

                Repeater {
                    model: root.sections

                    delegate: ColumnLayout {
                        required property var modelData
                        width: flow.columnWidth
                        spacing: 6

                        Text {
                            text: modelData.label
                            color: Theme.mutedFg
                            font: Theme.fontSmall
                        }

                        Repeater {
                            model: modelData.items

                            delegate: RowLayout {
                                id: sliderRow
                                required property var modelData
                                readonly property bool isIncluded: root.included(modelData.key)
                                Layout.fillWidth: true
                                spacing: 6

                                PhotonCheckbox {
                                    Layout.alignment: Qt.AlignTop
                                    checked: sliderRow.isIncluded
                                    onClicked: checked ? root.setValue(modelData.key, modelData.def)
                                                       : root.exclude(modelData.key)
                                }
                                // On/off settings (Denoise): a switch instead of a slider.
                                RowLayout {
                                    visible: modelData.toggle === true
                                    Layout.fillWidth: true
                                    opacity: sliderRow.isIncluded ? 1.0 : 0.5
                                    Text {
                                        text: modelData.label
                                        color: Theme.foreground
                                        font: Theme.fontRegular
                                        Layout.fillWidth: true
                                    }
                                    PhotonSwitch {
                                        checked: sliderRow.isIncluded ? root.values[modelData.key] : modelData.def
                                        onClicked: root.setValue(modelData.key, checked)
                                    }
                                }
                                ControlGroup {
                                    visible: modelData.toggle !== true
                                    Layout.fillWidth: true
                                    opacity: sliderRow.isIncluded ? 1.0 : 0.5
                                    title: modelData.label
                                    from: modelData.from
                                    to: modelData.to
                                    defaultValue: modelData.def
                                    value: sliderRow.isIncluded ? root.values[modelData.key] : modelData.def
                                    onMoved: (v) => root.setValue(modelData.key, v)
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 8

            Text {
                text: Object.keys(root.values).length + " included"
                color: Theme.mutedFg
                font: Theme.fontSmall
            }
            Item { Layout.fillWidth: true }
            PhotonButton {
                text: "Cancel"
                variantOutline: true
                onClicked: root.close()
            }
            PhotonButton {
                text: root.photoCount > 1 ? "Apply to " + root.photoCount + " photos" : "Apply"
                enabled: Object.keys(root.values).length > 0
                onClicked: {
                    root.applyRequested(root.settings())
                    root.close()
                }
            }
        }
    }
}
