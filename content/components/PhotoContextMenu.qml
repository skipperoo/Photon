import QtQuick
import QtQuick.Controls.Basic as T
import Main

T.Menu {
    id: root
    implicitWidth: 200
    topPadding: 4
    bottomPadding: 4
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    // Grows from where it opens (the press).
    transformOrigin: T.Popup.TopLeft
    enter: PopupEnter {}
    exit: PopupExit {}

    // ─── Properties ──────────────────────────────────────────────────────────

    property int selectionCount: 0
    property bool canCopy: true
    property bool canPaste: false
    property bool showFilterSection: true
    property int filterOperator: 2
    property int filterRating: 0
    property var operatorLabels: ["=", ">", "≥", "<", "≤"]
    property bool keepFilterMenuOpen: false
    property bool canRemoveCopy: false
    // Phones: the library holds Photon's own copies of the photos.
    property bool canRemoveFromLibrary: false
    // Phones and tablets: the library's albums; `albumId` is the open album.
    property bool albumActions: false
    property string albumId: ""

    // ─── Signals ─────────────────────────────────────────────────────────────

    signal copyRequested()
    signal pasteRequested()
    signal bulkEditRequested()
    signal ratingRequested(int rating)
    signal filterOperatorCycleRequested()
    signal filterRatingRequested(int rating)
    signal rotateRightRequested()
    signal rotateLeftRequested()
    signal flipHorizontalRequested()
    signal flipVerticalRequested()
    signal createPanoramaRequested()
    signal createHdrMergeRequested()
    signal createVirtualCopyRequested()
    signal removeVirtualCopyRequested()
    signal removeFromLibraryRequested()
    signal addToAlbumRequested()
    signal moveToAlbumRequested()
    signal removeFromAlbumRequested()

    // ─── Helpers ─────────────────────────────────────────────────────────────
 
    // x, y: window (scene) coordinates; the menu is placed in its parent's,
    // which may be offset (iOS safe area).
    function openAt(x, y) {
        root.transformOrigin = T.Popup.TopLeft
        const p = root.parent ? root.parent.mapFromItem(null, x, y) : Qt.point(x, y)
        root.x = p.x
        root.y = p.y
        open()
    }

    // Above a button: its bottom-right corner at (right, bottom), growing from
    // there; kept there as the entries settle (the height changes after open).
    function openAbove(right, bottom) {
        root.transformOrigin = T.Popup.BottomRight
        const p = root.parent ? root.parent.mapFromItem(null, right, bottom) : Qt.point(right, bottom)
        root.x = Qt.binding(() => Math.max(8, p.x - root.width))
        root.y = Qt.binding(() => Math.max(8, p.y - root.height))
        open()
    }

    function stars(value) {
        if (value <= 0) return "Off"
        return value === 1 ? "star" : "stars"
    }

    onAboutToHide: {
        if (!keepFilterMenuOpen) return
        keepFilterMenuOpen = false
        Qt.callLater(function() {
            root.x = root.x
            root.y = root.y
            root.open()
            filterMenu.open()
        })
    }

    // ─── Internal components ─────────────────────────────────────────────────

    component MenuBg: Rectangle {
        color: Theme.secondary
        border.color: Theme.border
        border.width: 1
        radius: Theme.radius
    }

    component StyledMenuItem: T.MenuItem {
        id: item
        implicitWidth: 200
        implicitHeight: 36
        leftPadding: 12
        rightPadding: 12
        topPadding: 0
        bottomPadding: 0
        spacing: 8
        // An icon drawn in currentColor (black in the file): tinted with this colour.
        property color tint: "transparent"

        background: Rectangle {
            color: item.highlighted ? Theme.accent : "transparent"
            radius: Theme.radius
            anchors.fill: parent
            anchors.margins: 2
        }

        contentItem: Row {
            spacing: item.spacing
            anchors.verticalCenter: parent.verticalCenter

            Image {
                source: item.icon.source
                width: 16
                height: 16
                anchors.verticalCenter: parent.verticalCenter
                visible: item.icon.source != ""
                fillMode: Image.PreserveAspectFit
                layer.enabled: item.tint.a > 0
                layer.effect: ShaderEffect {
                    property color color: item.tint
                    fragmentShader: "qrc:/Main/shaders/ColorMask.frag.qsb"
                }
            }

            Text {
                text: item.text
                font: Theme.fontSmall
                color: item.enabled ? Theme.foreground : Theme.mutedFg
                verticalAlignment: Text.AlignVCenter
                height: item.implicitHeight
                leftPadding: (item.icon.source == "" ) ? 24 : 0
            }
        }

        // Submenu arrow indicator
        indicator: Item {
            width: 12
            height: item.implicitHeight
            visible: item.subMenu !== null
            anchors.right: parent.right
            anchors.rightMargin: 8
            Text {
                anchors.centerIn: parent
                color: item.enabled ? Theme.foreground : Theme.mutedFg
            }
        }
    }

    component StyledMenu: T.Menu {
        implicitWidth: 150
        topPadding: 4
        bottomPadding: 4
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

        background: MenuBg {}

        delegate: StyledMenuItem {}
    }

    component StyledSeparator: T.MenuSeparator {
        topPadding: 4
        bottomPadding: 4
        contentItem: Rectangle {
            implicitWidth: root.implicitWidth
            implicitHeight: 1
            color: Theme.mutedFg
        }
    }

    // ─── Root menu background ────────────────────────────────────────────────

    background: MenuBg {}
    delegate: StyledMenuItem {}

    // ─── Items ───────────────────────────────────────────────────────────────

    StyledMenuItem {
        text: "Copy settings"
        icon.source: "qrc:/Main/assets/icons/copy-menu.svg"
        enabled: root.canCopy
        onTriggered: { root.copyRequested(); root.close() }
    }

    StyledMenuItem {
        text: root.canPaste
              ? root.selectionCount > 1
                ? "Paste settings to " + root.selectionCount + " photos"
                : "Paste settings"
              : "Settings buffer empty"
        icon.source: "qrc:/Main/assets/icons/clipboard-paste-menu.svg"
        enabled: root.canPaste
        onTriggered: { root.pasteRequested(); root.close() }
    }

    StyledMenuItem {
        text: root.selectionCount > 1 ? "Bulk edit " + root.selectionCount + " photos…" : "Bulk edit…"
        icon.source: "qrc:/Main/assets/icons/sliders-horizontal-menu.svg"
        enabled: root.selectionCount > 0
        onTriggered: { root.bulkEditRequested(); root.close() }
    }

    StyledSeparator {}

    StyledMenu {
        title: "Rating"

        StyledMenuItem {
            text: "No rating"
            onTriggered: root.ratingRequested(0)
        }
        Repeater {
            model: 5
            delegate: StyledMenuItem {
                required property int index
                text: (index + 1) + " " + root.stars(index + 1)
                onTriggered: root.ratingRequested(index + 1)
            }
        }
    }

    StyledMenu {
        id: filterMenu
        title: "Filter"
        enabled: root.showFilterSection

        StyledMenuItem {
            text: "Criteria: " + root.operatorLabels[root.filterOperator]
            onTriggered: {
                root.filterOperatorCycleRequested()
                root.keepFilterMenuOpen = true
            }
        }
        StyledMenuItem {
            text: "All"
            onTriggered: root.filterRatingRequested(0)
        }
        Repeater {
            model: 5
            delegate: StyledMenuItem {
                required property int index
                text: (index + 1) + " " + root.stars(index + 1)
                onTriggered: root.filterRatingRequested(index + 1)
            }
        }
    }

    StyledSeparator { visible: root.showFilterSection }

    StyledMenu {
        id: mergeMenu
        title: "Merge Photos"
        enabled: root.selectionCount > 1

        StyledMenuItem {
            text: "Panorama"
            icon.source: "qrc:/Main/assets/icons/panorama.svg"
            onTriggered: { root.createPanoramaRequested(); root.close() }
        }
        StyledMenuItem {
            text: "HDR"
            icon.source: "qrc:/Main/assets/icons/hdr.svg"
            onTriggered: { root.createHdrMergeRequested(); root.close() }
        }
    }

    StyledMenuItem {
        text: root.selectionCount > 1 ? "Create virtual copies" : "Create virtual copy"
        icon.source: "qrc:/Main/assets/icons/copy-menu.svg"
        enabled: root.selectionCount > 0
        onTriggered: { root.createVirtualCopyRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Remove virtual copy"
        icon.source: "qrc:/Main/assets/icons/trash.svg"
        visible: root.canRemoveCopy
        height: visible ? implicitHeight : 0
        onTriggered: { root.removeVirtualCopyRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Remove from library"
        icon.source: "qrc:/Main/assets/icons/trash.svg"
        visible: root.canRemoveFromLibrary
        height: visible ? implicitHeight : 0
        enabled: root.selectionCount > 0
        onTriggered: { root.removeFromLibraryRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Add to album…"
        icon.source: "qrc:/Main/assets/icons/folder.svg"
        tint: Theme.foreground
        visible: root.albumActions
        height: visible ? implicitHeight : 0
        enabled: root.selectionCount > 0
        onTriggered: { root.addToAlbumRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Move to album…"
        icon.source: "qrc:/Main/assets/icons/folder.svg"
        tint: Theme.foreground
        visible: root.albumActions && root.albumId !== ""
        height: visible ? implicitHeight : 0
        enabled: root.selectionCount > 0
        onTriggered: { root.moveToAlbumRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Remove from album"
        icon.source: "qrc:/Main/assets/icons/trash.svg"
        visible: root.albumActions && root.albumId !== ""
        height: visible ? implicitHeight : 0
        enabled: root.selectionCount > 0
        onTriggered: { root.removeFromAlbumRequested(); root.close() }
    }

    StyledSeparator {}

    StyledMenuItem {
        text: "Rotate right"
        icon.source: "qrc:/Main/assets/icons/rotate-cw-menu.svg"
        onTriggered: { root.rotateRightRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Rotate left"
        icon.source: "qrc:/Main/assets/icons/rotate-ccw.svg"
        icon.color: Theme.foreground
        onTriggered: { root.rotateLeftRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Flip horizontally"
        icon.source: "qrc:/Main/assets/icons/flip-horizontal-menu.svg"
        onTriggered: { root.flipHorizontalRequested(); root.close() }
    }

    StyledMenuItem {
        text: "Flip vertically"
        icon.source: "qrc:/Main/assets/icons/flip-vertical-menu.svg"
        onTriggered: { root.flipVerticalRequested(); root.close() }
    }
}
