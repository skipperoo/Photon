pragma Singleton
import "."
import QtQuick
import Main

QtObject {
    // Theme switching logic
    readonly property bool isDark: AppState.isDarkMode

    // Palette Definitions
    readonly property color background: isDark ? "#09090b" : "#ffffff"
    readonly property color foreground: isDark ? "#fafafa" : "#09090b"
    readonly property color mutedFg:    isDark ? "#a1a1aa" : "#71717a"
    readonly property color primary:    isDark ? "#fafafa" : "#18181b"
    readonly property color primaryFg:  isDark ? "#18181b" : "#fafafa"
    readonly property color border:     isDark ? "#27272a" : "#e4e4e7"
    readonly property color input:      isDark ? "#27272a" : "#ffffff"
    readonly property color secondary:  isDark ? "#27272a" : "#f4f4f5"
    readonly property color accent:     AppState.accentColor
    readonly property color highlight:  isDark ? "#3f3f46" : "#f4f4f5"
    readonly property color destructive: "#DB2F01"
    // Brush mask overlay on the photo (alpha = strength at full coverage)
    readonly property color maskOverlay: Qt.rgba(1.0, 0.23, 0.19, 0.45)
    // Brush cursor on the photo: the ring and a dark halo so it shows on any photo
    readonly property color brushCursor: "#ffffff"
    readonly property color brushCursorHalo: Qt.rgba(0, 0, 0, 0.5)
    readonly property color ratingStar: "#eab308"  // ratings, favorite presets
    readonly property color ring:       isDark ? "#d4d4d8" : "#a1a1aa"
    readonly property color card:       isDark ? "#09090b" : "#ffffff"

    readonly property int radius: 6
    readonly property int radiusSm: 4
    readonly property int radiusLg: 8

    readonly property font fontRegular: Qt.font({ family: "sans-serif", pixelSize: 14 })
    readonly property font fontMedium: Qt.font({ family: "sans-serif", pixelSize: 14, weight: Font.Medium })
    readonly property font fontLarge: Qt.font({ family: "sans-serif", pixelSize: 18, weight: Font.Bold })
    readonly property font fontSmall: Qt.font({ family: "sans-serif", pixelSize: 12 })

    // Spacing
    readonly property int spacingXs: 4
    readonly property int spacingSm: 8
    readonly property int spacingMd: 12
    readonly property int spacingLg: 16
    readonly property int spacingXl: 24
    readonly property int spacing2xl: 32

    // Phone layout: the raised surface of sheets and bars, the touch target,
    // and the bundled Instrument Sans for titles and values.
    // Dims what lies under a sheet or a view moving over it.
    readonly property color scrim: "#000000"
    readonly property color surface: isDark ? "#18181b" : "#f4f4f5"
    readonly property int touchTarget: 44
    property FontLoader displayFontLoader: FontLoader { source: "qrc:/Main/assets/fonts/InstrumentSans-SemiBold.ttf" }
    readonly property string displayFamily: displayFontLoader.status === FontLoader.Ready ? displayFontLoader.name : "sans-serif"
    readonly property font fontTitle: Qt.font({ family: displayFamily, pixelSize: 17 })
    readonly property font fontValue: Qt.font({ family: displayFamily, pixelSize: 15 })

    // Transitions: their length, or 0 when the system asks for less motion.
    readonly property bool motion: !AppState.reduceMotion
    function ms(duration) { return motion ? duration : 0 }
    // The standard curve for things that move (fast out, slow in).
    readonly property int easeMove: Easing.OutCubic
}
