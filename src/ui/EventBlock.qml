pragma ComponentBehavior: Bound
import Callie.Ui

import QtQuick

/// One timed event in the week/day grid, drawn as a sticker in its calendar's
/// colors. Click for details. An event the user may change can be dragged to
/// another time or day, or stretched from its top or bottom edge; all snap to
/// AppTheme.snapMinutes, show where the event will land, and report the change
/// rather than making it.
Rectangle {
    id: root

    required property string summary
    required property string location
    required property url joinUrl
    required property string calendarName
    required property string description
    /// The calendar's own color; the theme turns it into fill, ink and edge.
    required property color calendarColor
    required property date start
    required property date end
    /// The user said no; shown struck through when declined events are shown.
    required property bool declined
    /// How many earlier events this one steps in over; deeper ones draw on top,
    /// outlined so they stand apart from what they cover.
    required property int depth
    /// The user's answer: "tentative" (maybe) shows striped, and "needsAction"
    /// (not answered yet) shows hollow, outlined in the calendar's color.
    required property string response
    required property bool canEdit
    /// The event's length, from the model, which stretching cannot go below one snap of.
    property int lengthMinutes: 0

    /// Days the drag has carried the event, and the x distance to get there;
    /// the view sets both from draggedTo, since only it knows its columns.
    property int dayShift: 0
    property real dayShiftX: 0
    /// The latest a drag can start the event in its day, leaving one snap before midnight.
    readonly property int latestStart: 24 * 60 - AppTheme.snapMinutes
    /// Minutes the top edge moves the start, which the end stays put for.
    readonly property int topShift: topEdge.active || settling ? Settings.times.shiftWithinDay(start,
                                                                                               topEdge.minutes,
                                                                                               latestStart) :
                                                                 0
    readonly property int dragShift: drag.active || settling ? Settings.times.shiftWithinDay(start,
                                                                                             drag.minutes,
                                                                                             latestStart) :
                                                               0
    /// Minutes the drag or either edge moves the start, and adds to the length.
    readonly property int minuteShift: dragShift + topShift
    readonly property int lengthChange: (stretch.active || settling ? stretch.minutes : 0)
                                        - topShift

    /// The change was dropped and waits to be saved; the event stays where it
    /// landed until the view reloads it or calls settle().
    property bool settling: false
    /// Being dragged to another time or day.
    readonly property bool dragging: drag.active
    /// A read-only event pulled as if to move it. Read from the press, as a drag handler of its
    /// own would take the drag from an event stacked over it.
    readonly property bool refused: !canEdit && tap.pressed && pulled(tap.point)
                                    > Application.styleHints.startDragDistance
    /// The view has taken over the drag to carry the event onto other days.
    property bool carried: false
    /// How tall an hour is drawn in the grid the block sits on.
    property real hourHeight: AppTheme.minHourHeight
    /// How much taller the block is drawn while being stretched.
    readonly property real stretchHeight: lengthChange / 60 * root.hourHeight

    signal moveRequested(int deltaMinutes, int deltaDays)
    signal resizeRequested(int deltaMinutes)
    /// The top edge moved the start by `deltaMinutes`, keeping the end.
    signal startResizeRequested(int deltaMinutes)
    signal draggedTo(point scenePosition)
    signal activated

    /// Puts the block back where its event is, after a canceled or failed change.
    function settle() {
        settling = false
        dayShift = 0
        dayShiftX = 0
        drag.minutes = 0
        stretch.minutes = 0
        topEdge.minutes = 0
    }

    /// How far a press has moved from where it began.
    function pulled(point) {
        return Math.hypot(point.position.x - point.pressPosition.x, point.position.y
                          - point.pressPosition.y)
    }

    function snapped(pixels) {
        return Math.round(pixels / root.hourHeight * 60 / AppTheme.snapMinutes)
                * AppTheme.snapMinutes
    }

    /// The block's height at rest, not as a drag of its edges stretches it, so the edges do not
    /// change under the pointer while one is dragged.
    readonly property real restingHeight: height - stretchHeight
    /// The resize edges take only a share of a short block, leaving its middle to select and drag.
    readonly property real edgeHeight: Math.min(6, Math.max(2, restingHeight / 4))
    /// Too short for a top edge as well: its start changes in the editor instead.
    readonly property bool tooShortToStretchUp: restingHeight < 16
    readonly property bool compact: height < 34
    /// Too short for the title at its usual size.
    readonly property bool tiny: height < AppTheme.minEventHeight
    readonly property bool hovered: hover.hovered
    readonly property bool pending: response === "needsAction"
    readonly property color fill: AppTheme.calendarColor(calendarColor, AppTheme.calendar)
    readonly property color ink: shade(pending ? Theme.text : AppTheme.calendarInk(calendarColor,
                                                                                   AppTheme.calendar))
    readonly property bool past: Settings.dimPast && end < Clock.now
    readonly property bool faded: declined || past

    radius: Theme.radiusMd
    color: shade(pending ? Theme.surface : fill)

    opacity: drag.active ? 0.85 : 1

    // Faded by mixing toward the background rather than by opacity, so a
    // faded event still hides what it covers.
    function shade(color) {
        return faded ? Qt.tint(color, Theme.tint(Theme.bg, 1 - Theme.fadedOpacity)) : color
    }
    scale: drag.active ? 1.02 : 1
    z: drag.active ? 100 : 1 + depth
    border.width: pending ? AppTheme.inviteOutline : depth > 0 ? 1 : 0
    border.color: pending ? shade(fill) : Theme.bg
    transform: Translate {
        x: root.dayShiftX
        y: root.minuteShift / 60 * root.hourHeight
    }

    Behavior on scale {
        NumberAnimation {
            duration: Theme.durFast
            easing.type: Theme.easingBounce
            easing.overshoot: Theme.bounce
        }
    }
    Behavior on opacity {
        NumberAnimation {
            duration: Theme.durFast
        }
    }

    // The sticker's edge, showing below it.
    Rectangle {
        visible: !root.pending
        z: -1
        anchors {
            fill: parent
            topMargin: Theme.stickerEdge
            bottomMargin: -Theme.stickerEdge
        }
        radius: root.radius
        color: root.shade(AppTheme.calendarEdge(root.calendarColor, AppTheme.calendar))
    }

    Stripes {
        anchors.fill: parent
        radius: root.radius
        calendarColor: root.calendarColor
        response: root.response
    }

    Column {
        anchors {
            fill: parent
            leftMargin: Theme.space3 + 1
            rightMargin: Theme.space3
            // Centered in a short block, so the line sits evenly between its edges.
            topMargin: root.compact ? Math.max(0, (root.height - title.height) / 2) : Theme.space2
        }
        spacing: 1
        clip: true
        // Shorter than the smallest text, a block shows no half-cut letters; hovering or opening it
        // still names the event.
        visible: root.height >= Theme.textXs

        // A short block has room for one line: the title, then the start time while it fits.
        Row {
            width: parent.width
            spacing: Theme.space2

            Text {
                id: title
                width: Math.min(implicitWidth, parent.width - (startTime.visible
                                                               ? startTime.implicitWidth
                                                                 + parent.spacing : 0))
                text: root.summary
                textFormat: Text.PlainText
                color: root.ink
                font.family: Theme.fontFamily
                font.pixelSize: root.tiny ? Theme.textXs : Theme.textSm
                font.weight: Theme.weightHeavy
                font.strikeout: root.declined
                elide: Text.ElideRight
            }

            Text {
                id: startTime
                anchors.baseline: title.baseline
                visible: root.compact && parent.width - title.implicitWidth >= implicitWidth
                         + parent.spacing
                text: Settings.times.time(Settings.times.shifted(root.start, root.dayShift,
                                                                 root.minuteShift))
                textFormat: Text.PlainText
                color: root.ink
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textXs
                font.weight: Theme.weightStrong
            }
        }

        Text {
            width: parent.width
            visible: !root.compact
            textFormat: Text.PlainText
            text: {
                const from = Settings.times.shifted(root.start, root.dayShift, root.minuteShift)
                const to = Settings.times.shifted(root.end, root.dayShift, root.minuteShift
                                                  + root.lengthChange)
                const span = qsTr("%1 to %2").arg(Settings.times.time(from)).arg(Settings.times.time(
                                                                                     to))
                return root.location ? qsTr("%1, %2").arg(span).arg(root.location) : span
            }
            // Full-strength ink, lighter weight: the theme's contrast check covers it.
            color: root.ink
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textXs
            font.weight: Theme.weightStrong
            elide: Text.ElideRight
        }
    }

    HoverHandler {
        id: hover
        cursorShape: drag.active ? Qt.ClosedHandCursor : root.refused ? Qt.ForbiddenCursor :
                                                                        Qt.PointingHandCursor

    }
    // Takes the tap for itself, so the event under it in a cascade does not open too.
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: root.activated()
    }

    DragHandler {
        id: drag

        property int minutes: 0

        target: null
        // Handing the drag off ends it here.
        enabled: root.canEdit && !root.settling && !root.carried
        onCentroidChanged: {
            if (!active || root.carried)
                return
            minutes = root.snapped(centroid.scenePosition.y - centroid.scenePressPosition.y)
            root.draggedTo(centroid.scenePosition)
        }
        onActiveChanged: {
            if (active || root.carried)
                return
            if (root.minuteShift !== 0 || root.dayShift !== 0) {
                root.settling = true
                root.moveRequested(root.minuteShift, root.dayShift)
            } else {
                root.settle()
            }
        }
    }

    // The top edge, to start the event earlier or later.
    Item {
        objectName: "topEdge"
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
        }
        height: root.edgeHeight
        visible: root.canEdit && !root.tooShortToStretchUp

        HoverHandler {
            cursorShape: Qt.SizeVerCursor
        }
        DragHandler {
            id: topEdge

            property int minutes: 0

            target: null
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            enabled: !root.settling
            onCentroidChanged: {
                if (!active)
                    return
                // Never shorter than one snap.
                minutes = Math.min(root.lengthMinutes - AppTheme.snapMinutes, root.snapped(
                                       centroid.scenePosition.y - centroid.scenePressPosition.y))
            }
            onActiveChanged: {
                if (active)
                    return
                if (root.topShift !== 0) {
                    root.settling = true
                    root.startResizeRequested(root.topShift)
                } else {
                    root.settle()
                }
            }
        }
    }

    // The bottom edge, to stretch or shorten the event.
    Item {
        objectName: "bottomEdge"
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        height: root.edgeHeight
        visible: root.canEdit

        HoverHandler {
            cursorShape: Qt.SizeVerCursor
        }
        DragHandler {
            id: stretch

            property int minutes: 0

            target: null
            // The edge is inside the block, whose own drag would move it instead.
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            enabled: !root.settling
            onCentroidChanged: {
                if (!active)
                    return
                // Never shorter than one snap.
                minutes = Math.max(AppTheme.snapMinutes - root.lengthMinutes, root.snapped(
                                       centroid.scenePosition.y - centroid.scenePressPosition.y))
            }
            onActiveChanged: {
                if (active)
                    return
                if (minutes !== 0) {
                    root.settling = true
                    root.resizeRequested(minutes)
                } else {
                    root.settle()
                }
            }
        }
    }
}
