import QtQuick
import QtQuick.Controls as T
import QtQuick.Layouts
import Main

T.Dialog {
    id: root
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

    property var sourceSettings: ({})
    property var selectedState: ({})
    property var sectionColumns: []
    property int minSectionColumnWidth: 250
    property string dialogTitle: "Select Settings"
    property string dialogDescription: "Choose which settings to include."
    property string confirmButtonText: "Continue"

    readonly property var defaultSectionDefinitions: [
        {
            "label": "Light",
            "items": [
                { "key": "exposure", "label": "Exposure" },
                { "key": "contrast", "label": "Contrast" },
                { "key": "highlights", "label": "Highlights" },
                { "key": "shadows", "label": "Shadows" },
                { "key": "whites", "label": "Whites" },
                { "key": "blacks", "label": "Blacks" },
                { "key": "adaptation", "label": "Adaptation" },
                { "key": "profile", "label": "Profile" }
            ]
        },
        {
            "label": "Presence",
            "items": [
                { "key": "vibrance", "label": "Vibrance" },
                { "key": "saturation", "label": "Saturation" }
            ]
        },
        {
            "label": "Color",
            "items": [
                { "key": "temperature", "label": "Temperature" },
                { "key": "whiteBalanceKelvin", "label": "Temperature (Kelvin)" },
                { "key": "tint", "label": "Tint" }
            ]
        },
        {
            "label": "HSL/Color",
            "items": [
                {
                    "key": "colorCorrection",
                    "label": "Color Correction",
                    "keys": [
                        "hslRedHue", "hslRedSaturation", "hslRedLuminance",
                        "hslOrangeHue", "hslOrangeSaturation", "hslOrangeLuminance",
                        "hslYellowHue", "hslYellowSaturation", "hslYellowLuminance",
                        "hslGreenHue", "hslGreenSaturation", "hslGreenLuminance",
                        "hslAquaHue", "hslAquaSaturation", "hslAquaLuminance",
                        "hslBlueHue", "hslBlueSaturation", "hslBlueLuminance",
                        "hslPurpleHue", "hslPurpleSaturation", "hslPurpleLuminance",
                        "hslMagentaHue", "hslMagentaSaturation", "hslMagentaLuminance"
                    ]
                }
            ]
        },
        {
            "label": "Black & White Mix",
            "items": [
                { "key": "bwMixRed", "label": "Red" },
                { "key": "bwMixOrange", "label": "Orange" },
                { "key": "bwMixYellow", "label": "Yellow" },
                { "key": "bwMixGreen", "label": "Green" },
                { "key": "bwMixAqua", "label": "Aqua" },
                { "key": "bwMixBlue", "label": "Blue" },
                { "key": "bwMixPurple", "label": "Purple" },
                { "key": "bwMixMagenta", "label": "Magenta" }
            ]
        },
        {
            "label": "Color Grading",
            "items": [
                { "key": "cgShadowsHue", "label": "Shadows Hue" },
                { "key": "cgShadowsSaturation", "label": "Shadows Saturation" },
                { "key": "cgShadowsLuminance", "label": "Shadows Luminance" },
                { "key": "cgMidtonesHue", "label": "Midtones Hue" },
                { "key": "cgMidtonesSaturation", "label": "Midtones Saturation" },
                { "key": "cgMidtonesLuminance", "label": "Midtones Luminance" },
                { "key": "cgHighlightsHue", "label": "Highlights Hue" },
                { "key": "cgHighlightsSaturation", "label": "Highlights Saturation" },
                { "key": "cgHighlightsLuminance", "label": "Highlights Luminance" },
                { "key": "cgBalance", "label": "Balance" },
                { "key": "cgBlending", "label": "Blending" }
            ]
        },
        {
            "label": "Lens Correction",
            "items": [
                { "key": "lensProfileEnabled", "label": "Enable" },
                { "key": "lensProfileDistortion", "label": "Distortion" },
                { "key": "lensProfileCA", "label": "Chromatic Aberration" },
                { "key": "lensProfileVignetting", "label": "Vignetting" }
            ]
        },
        {
            "label": "Camera Look",
            "items": [
                { "key": "cameraLookAmount", "label": "Amount" }
            ]
        },
        {
            "label": "Calibration",
            "items": [
                { "key": "calibShadowsTint", "label": "Shadows Tint" },
                { "key": "calibRedHue", "label": "Red Hue" },
                { "key": "calibRedSat", "label": "Red Saturation" },
                { "key": "calibGreenHue", "label": "Green Hue" },
                { "key": "calibGreenSat", "label": "Green Saturation" },
                { "key": "calibBlueHue", "label": "Blue Hue" },
                { "key": "calibBlueSat", "label": "Blue Saturation" }
            ]
        },
        {
            "label": "Effects",
            "items": [
                { "key": "grainAmount", "label": "Grain Amount" },
                { "key": "grainSize", "label": "Grain Size" },
                { "key": "grainRoughness", "label": "Grain Roughness" },
                { "key": "vignetteAmount", "label": "Vignette Amount" },
                { "key": "vignetteMidpoint", "label": "Vignette Midpoint" },
                { "key": "vignetteRoundness", "label": "Vignette Roundness" },
                { "key": "vignetteFeather", "label": "Vignette Feather" }
            ]
        },
        {
            "label": "Creative",
            "items": [
                { "key": "clarity", "label": "Clarity" },
                { "key": "dehaze", "label": "Dehaze" },
                { "key": "structure", "label": "Structure" },
                { "key": "centre", "label": "Centre" }
            ]
        },
        {
            // Tied to one photo's content: unselected unless picked.
            "label": "Local adjustments",
            "items": [
                { "key": "masks", "label": "Brush masks", "defaultOff": true },
                { "key": "spots", "label": "Spot removal", "defaultOff": true }
            ]
        },
        {
            "label": "Detail",
            "items": [
                { "key": "sharpness", "label": "Sharpness" },
                { "key": "sharpenMask", "label": "Masking" },
                { "key": "maskFeather", "label": "Feather" },
                { "key": "focusDetect", "label": "Focus" }
            ]
        },
        {
            "label": "Denoise",
            "items": [
                { "key": "denoiseEnabled", "label": "Enable Denoise" },
                { "key": "denoiseAmount", "label": "Denoise Amount" },
                { "key": "denoiseColor", "label": "Color Noise Reduction" }
            ]
        },
        {
            "label": "Tone Curve",
            "items": [
                {
                    "key": "toneCurveMode",
                    "label": "Curve Mode"
                },
                {
                    "key": "toneCurve",
                    "label": "Point Curves",
                    "keys": [
                        "toneCurveLuma",
                        "toneCurveRed",
                        "toneCurveGreen",
                        "toneCurveBlue"
                    ]
                },
                {
                    "key": "toneCurveParametric",
                    "label": "Parametric Curve",
                    "keys": [
                        "toneCurveShadows",
                        "toneCurveDarks",
                        "toneCurveLights",
                        "toneCurveHighlights",
                        "toneCurveSplitShadows",
                        "toneCurveSplitMid",
                        "toneCurveSplitHighlights"
                    ]
                }
            ]
        },
        {
            "label": "Geometry",
            "items": [
                { "key": "cropRect", "label": "Crop Rect" },
                { "key": "cropAspectRatio", "label": "Crop Aspect Ratio" },
                { "key": "straightenAngle", "label": "Straighten Angle" },
                { "key": "orientationSteps", "label": "Orientation Steps" },
                { "key": "flipHorizontal", "label": "Flip Horizontal" },
                { "key": "flipVertical", "label": "Flip Vertical" }
            ]
        }
    ]

    property var sectionDefinitions: defaultSectionDefinitions

    signal selectionAccepted(var filteredSettings, var selectedKeys)

    function itemSettingKeys(item) {
        if (item && item.keys && item.keys.length > 0)
            return item.keys
        if (item && item.key)
            return [item.key]
        return []
    }

    function allSettingKeys() {
        var keys = []
        for (var i = 0; i < sectionDefinitions.length; i++) {
            var section = sectionDefinitions[i]
            for (var j = 0; j < section.items.length; j++) {
                keys.push(section.items[j].key)
            }
        }
        return keys
    }

    function resetSelection(selectAll) {
        var next = {}
        var keys = allSettingKeys()
        for (var i = 0; i < keys.length; i++) {
            next[keys[i]] = selectAll && !itemDefaultOff(keys[i])
        }
        selectedState = next
    }

    function itemDefaultOff(key) {
        for (var s = 0; s < sectionDefinitions.length; s++) {
            var items = sectionDefinitions[s].items
            for (var j = 0; j < items.length; j++) {
                if (items[j].key === key)
                    return items[j].defaultOff === true
            }
        }
        return false
    }

    function openForSettings(settings) {
        sourceSettings = settings || ({})
        resetSelection(true)
        open()
    }

    function isSelected(key) {
        return selectedState[key] === true
    }

    function setSelected(key, checked) {
        var next = Object.assign({}, selectedState)
        next[key] = checked
        selectedState = next
    }

    function sectionSelected(section) {
        for (var i = 0; i < section.items.length; i++) {
            if (!isSelected(section.items[i].key))
                return false
        }
        return section.items.length > 0
    }

    function setSectionSelected(section, checked) {
        var next = Object.assign({}, selectedState)
        for (var i = 0; i < section.items.length; i++) {
            next[section.items[i].key] = checked
        }
        selectedState = next
    }

    function selectedCount() {
        var count = 0
        var keys = allSettingKeys()
        for (var i = 0; i < keys.length; i++) {
            if (isSelected(keys[i]))
                count++
        }
        return count
    }

    function selectedKeys() {
        var keys = []
        var keySet = {}
        var allKeys = allSettingKeys()
        for (var i = 0; i < allKeys.length; i++) {
            var itemKey = allKeys[i]
            if (!isSelected(itemKey))
                continue

            var itemDef = null
            for (var s = 0; s < sectionDefinitions.length && !itemDef; s++) {
                var section = sectionDefinitions[s]
                for (var j = 0; j < section.items.length; j++) {
                    if (section.items[j].key === itemKey) {
                        itemDef = section.items[j]
                        break
                    }
                }
            }

            var mappedKeys = itemSettingKeys(itemDef)
            for (var m = 0; m < mappedKeys.length; m++) {
                var mappedKey = mappedKeys[m]
                if (!keySet[mappedKey]) {
                    keySet[mappedKey] = true
                    keys.push(mappedKey)
                }
            }
        }
        return keys
    }

    function buildFilteredSettings() {
        var result = {}
        var keys = selectedKeys()
        for (var i = 0; i < keys.length; i++) {
            var key = keys[i]
            if (sourceSettings && sourceSettings[key] !== undefined)
                result[key] = sourceSettings[key]
        }
        return result
    }

    readonly property int sectionSpacing: 18

    function estimateSectionHeight(section) {
        return 26 + (section.items.length * 24)
    }

    function totalSectionsHeight() {
        var total = 0
        for (var i = 0; i < sectionDefinitions.length; i++)
            total += estimateSectionHeight(sectionDefinitions[i])
        return total
    }

    function maxFittingColumns() {
        if (!scroll || scroll.availableWidth <= 0)
            return 1
        return Math.max(1, Math.floor((scroll.availableWidth + sectionSpacing) / (minSectionColumnWidth + sectionSpacing)))
    }

    function greedyColumns(maxColumnHeight) {
        var cols = []
        var currentCol = []
        var currentHeight = 0

        for (var i = 0; i < sectionDefinitions.length; i++) {
            var section = sectionDefinitions[i]
            var sectionHeight = estimateSectionHeight(section)
            if (currentCol.length > 0 && currentHeight + sectionHeight > maxColumnHeight) {
                cols.push(currentCol)
                currentCol = []
                currentHeight = 0
            }
            currentCol.push(section)
            currentHeight += sectionHeight
        }

        if (currentCol.length > 0)
            cols.push(currentCol)

        return cols
    }

    function minimalPackingHeight(maxColumns, fromHeight) {
        var lo = fromHeight
        var hi = totalSectionsHeight()
        for (var i = 0; i < 32 && lo < hi; i++) {
            var mid = Math.floor((lo + hi) / 2)
            if (greedyColumns(mid).length > maxColumns)
                lo = mid + 1
            else
                hi = mid
        }
        return lo
    }

    function rebalanceColumns() {
        if (!scroll || scroll.height <= 0) {
            sectionColumns = [sectionDefinitions]
            return
        }

        var maxColumnHeight = Math.max(180, scroll.height - 8)
        var maxColumns = maxFittingColumns()

        if (greedyColumns(maxColumnHeight).length > maxColumns)
            maxColumnHeight = minimalPackingHeight(maxColumns, maxColumnHeight)

        sectionColumns = greedyColumns(maxColumnHeight)
    }

    function sectionColumnWidth() {
        if (!sectionColumns || sectionColumns.length === 0 || !scroll)
            return minSectionColumnWidth
        var visibleFit = Math.floor((scroll.availableWidth - (sectionColumns.length - 1) * sectionSpacing) / sectionColumns.length)
        return Math.max(minSectionColumnWidth, visibleFit)
    }

    onSectionDefinitionsChanged: Qt.callLater(rebalanceColumns)
    onOpened: Qt.callLater(rebalanceColumns)

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.background
        border.color: Theme.border
        border.width: 1
    }

    contentItem: ColumnLayout {
        spacing: 0

        Item {
            Layout.fillWidth: true
            implicitHeight: headerContent.implicitHeight + 24

            ColumnLayout {
                id: headerContent
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 2

                Text {
                    text: root.dialogTitle
                    color: Theme.foreground
                    font: Theme.fontLarge
                }

                Text {
                    text: root.dialogDescription
                    color: Theme.mutedFg
                    font: Theme.fontSmall
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.border
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            spacing: 8

            PhotonButton {
                text: "Select All"
                variantOutline: true
                onClicked: root.resetSelection(true)
            }

            PhotonButton {
                text: "Clear All"
                variantOutline: true
                onClicked: root.resetSelection(false)
            }

            Item { Layout.fillWidth: true }

            Text {
                text: root.selectedCount() + " selected"
                color: Theme.mutedFg
                font: Theme.fontSmall
                Layout.alignment: Qt.AlignVCenter
            }
        }

        T.ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            Layout.bottomMargin: 10
            clip: true
            onHeightChanged: Qt.callLater(root.rebalanceColumns)
            onWidthChanged: Qt.callLater(root.rebalanceColumns)

            T.ScrollBar.vertical: PhotonScrollBar {}

            Item {
                implicitWidth: columnsRow.implicitWidth
                implicitHeight: columnsRow.implicitHeight
                width: Math.max(scroll.availableWidth, implicitWidth)
                height: implicitHeight

                Row {
                    id: columnsRow
                    spacing: root.sectionSpacing

                    Repeater {
                        model: root.sectionColumns

                        delegate: Item {
                            required property var modelData
                            width: root.sectionColumnWidth()
                            implicitHeight: sectionColumn.implicitHeight

                            ColumnLayout {
                                id: sectionColumn
                                anchors.left: parent.left
                                anchors.right: parent.right
                                spacing: 2

                                Repeater {
                                    model: modelData

                                    delegate: ColumnLayout {
                                        required property var modelData
                                        readonly property var sectionData: modelData
                                        Layout.fillWidth: true
                                        spacing: 2

                                        PhotonCheckbox {
                                            text: sectionData.label
                                            checked: root.sectionSelected(sectionData)
                                            onClicked: root.setSectionSelected(sectionData, checked)
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.leftMargin: 24
                                            spacing: 2

                                            Repeater {
                                                model: sectionData.items

                                                delegate: PhotonCheckbox {
                                                    required property var modelData
                                                    text: modelData.label
                                                    checked: root.isSelected(modelData.key)
                                                    onClicked: root.setSelected(modelData.key, checked)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.border
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 8

            Item { Layout.fillWidth: true }

            PhotonButton {
                text: "Cancel"
                variantOutline: true
                onClicked: root.close()
            }

            PhotonButton {
                text: root.confirmButtonText
                enabled: root.selectedCount() > 0
                onClicked: {
                    root.selectionAccepted(root.buildFilteredSettings(), root.selectedKeys())
                    root.close()
                }
            }
        }
    }
}
