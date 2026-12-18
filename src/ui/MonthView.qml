pragma ComponentBehavior: Bound
import Callie.Ui
import QtQuick
import QtQuick.Controls

/// A month as whole weeks: each day lists what it holds, as many as fit, and
/// says how many more there are. Click a day to see it on its own.
Item {
    id: root

    required property EventModel model
    /// The first day of the first week shown, and the days shown, whole weeks.
    required property date rangeStart
    required property int dayCount
    /// The month being shown (0 to 11); days outside it are quieter.
    required property int month

    signal dayClicked(date day)
    /// An event held at an edge asks for the month before (-1) or after (1).
    signal pageRequested(int direction)

    readonly property int weeks: Math.max(1, Math.ceil(dayCount / 7))
    /// Which of the seven columns show: all, or only working days.
    readonly property var shownColumns: {
        const shown = []
        for (let i = 0; i < 7; ++i) {
            if (!Settings.hideWeekends || !root.model.isDayOff(dateFor(i)))
                shown.push(i)
        }
        return shown
    }
    readonly property real cellWidth: width / Math.max(1, shownColumns.length)
    readonly property real cellHeight: (height - weekdays.height) / weeks

    function dateFor(i) {
        return Views.dayAt(rangeStart, i)
    }

    function isToday(d) {
        const now = Settings.times.date(Clock.now)
        return d.getFullYear() === now.getFullYear() && d.getMonth() === now.getMonth() && d.getDate(
                    ) === now.getDate()
    }

    function showEvent(event, item) {
        details.showNear(event, root.model.callService(event.joinUrl), item)
    }

    /// Opens the details of the event in `row`, centered.
    function showRow(row) {
        const event = root.model.eventAt(row)
        details.showCentered(event, root.model.callService(event.joinUrl))
    }

    /// The day under the pointer at `event`'s time of day, where a copy pasted
    /// now would start.
    function pasteTarget(event) {
        const day = pointer.hovered ? root.cellAt(pointer.point.scenePosition) : -1
        return day < 0 ? null : Settings.times.at(root.dateFor(day), Settings.times.minutesIntoDay(
                                                      event.start))
    }

    HoverHandler {
        id: pointer
    }

    // ---- Dragging events to other days ---------------------------------------
    /// The day a chip is dragged from, and the one it would land on.
    property int dragFrom: -1
    property int dropIndex: -1

    /// The day cell under a point in the scene, or -1.
    function cellAt(scenePosition) {
        const at = root.mapFromItem(null, scenePosition.x, scenePosition.y)
        const row = Math.floor((at.y - weekdays.height) / root.cellHeight)
        const shown = Math.floor(at.x / root.cellWidth)
        if (row < 0 || row >= root.weeks || shown < 0 || shown >= root.shownColumns.length)
            return -1
        const index = row * 7 + root.shownColumns[shown]
        return index < root.dayCount ? index : -1
    }

    function dragChip(from, chip, scenePosition) {
        root.dragFrom = from
        root.dropIndex = root.cellAt(scenePosition)
        pager.track(chip, scenePosition, root.edgeAt(scenePosition))
    }

    /// Moves the chip's event by the days between where it was and where it landed.
    function dropChip(chip) {
        const days = root.dropIndex < 0 ? 0 : root.dropIndex - root.dragFrom
        root.dragFrom = -1
        root.dropIndex = -1
        if (days === 0) {
            chip.settle()
            return
        }
        const event = chip.event
        mover.move(chip, event, Settings.times.shifted(event.start, days, 0), Settings.times.shifted(event.end,
                                                                                                     days, 0))
    }

    Row {
        id: weekdays
        width: parent.width
        height: 36

        Repeater {
            model: 7

            Text {
                required property int index
                visible: root.shownColumns.indexOf(index) >= 0
                width: root.cellWidth
                height: weekdays.height
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                // Named from the grid's own first row, whatever day the week starts on.
                text: Qt.locale().dayName(root.dateFor(index).getDay(),
                                          Locale.ShortFormat).toUpperCase()
                color: Theme.textFaint
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textXs
                font.weight: Theme.weightHeavy
                font.letterSpacing: 0.8
            }
        }
    }

    Grid {
        anchors.top: weekdays.bottom
        // Hidden weekend cells take no place in the grid.
        columns: Math.max(1, root.shownColumns.length)

        Repeater {
            model: root.dayCount

            Rectangle {
                id: cell

                required property int index
                readonly property date date: root.dateFor(index)
                readonly property bool inMonth: date.getMonth() === root.month
                readonly property bool today: root.isToday(date)
                readonly property var events: root.model.eventsOn(index, root.model.revision)
                readonly property int fits: Math.max(0, Math.floor((height - dayLabel.height
                                                                    - Theme.space3) / (
                                                                       AppTheme.monthChipHeight
                                                                       + Theme.space1)))
                readonly property int shown: events.length > fits ? Math.max(0, fits - 1) :
                                                                    events.length

                visible: root.shownColumns.indexOf(index % 7) >= 0
                // A chip dragged out of the cell is drawn over the others.
                z: root.dragFrom === index ? 1 : 0
                width: root.cellWidth
                height: root.cellHeight
                color: today ? AppTheme.todayWash : root.model.isDayOff(date) ? AppTheme.dayOffWash :
                                                                                "transparent"

                border.width: root.dropIndex === index && root.dragFrom !== index ? 2 : 0
                border.color: Theme.accent

                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.hairline
                }
                Rectangle {
                    width: 1
                    height: parent.height
                    color: Theme.hairline
                }

                TapHandler {
                    onTapped: root.dayClicked(cell.date)
                }

                // The week's number, on the first day shown in each row.
                Text {
                    visible: Settings.weekNumbers && cell.index % 7 === root.shownColumns[0]
                    anchors {
                        top: parent.top
                        right: parent.right
                        topMargin: Theme.space3
                        rightMargin: Theme.space3
                    }
                    text: qsTr("W%1").arg(Views.weekNumber(root.dateFor(cell.index),
                                                           Settings.firstDayOfWeek))
                    color: Theme.textFaint
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textXs
                    font.weight: Theme.weightBold
                }

                // The date, as an accent sticker on today.
                Item {
                    id: dayLabel
                    x: Theme.space2
                    y: Theme.space2
                    width: 26
                    height: 26

                    Rectangle {
                        visible: cell.today
                        anchors {
                            fill: parent
                            topMargin: Theme.stickerEdge
                            bottomMargin: -Theme.stickerEdge
                        }
                        radius: Theme.radiusSm
                        color: Theme.accentEdge
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radiusSm
                        color: cell.today ? Theme.accent : "transparent"
                    }
                    Text {
                        anchors.centerIn: parent
                        text: cell.date.getDate()
                        color: cell.today ? Theme.accentText : cell.inMonth ? Theme.text :
                                                                              Theme.textFaint

                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textSm
                        font.weight: cell.today ? Theme.weightHeavy : Theme.weightBold
                        font.features: {
                            "tnum": 1
                        }
                    }
                }

                Column {
                    anchors {
                        top: dayLabel.bottom
                        topMargin: Theme.space1
                        left: parent.left
                        right: parent.right
                        leftMargin: Theme.space2
                        rightMargin: Theme.space2
                    }
                    spacing: Theme.space1

                    Repeater {
                        model: cell.events.slice(0, cell.shown)

                        MonthChip {
                            id: chipItem
                            width: cell.width - 2 * Theme.space2
                            carried: pager.carry !== null && pager.carry.event.eventId
                                     === chipItem.event.eventId
                            onClicked: root.showEvent(chipItem.event, chipItem)
                            onDragged: scenePosition => root.dragChip(cell.index, chipItem,
                                                                      scenePosition)
                            onDropped: root.dropChip(chipItem)
                        }
                    }

                    Text {
                        visible: cell.events.length > cell.shown
                        text: qsTr("%n more", "", cell.events.length - cell.shown)
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textXs
                        font.weight: Theme.weightBold
                    }
                }
            }
        }
    }

    /// An event copied from its card.
    signal eventCopied(var event)

    EventDetails {
        id: details
        source: root.model.source
        onCopied: event => root.eventCopied(event)
    }

    EventMover {
        id: mover
        anchors.fill: parent
        source: root.model.source
        // Saved, the stand-in stays until the event shows where it went; put back, it is done.
        onSaved: {
            if (pager.dropped)
                pager.clearWhenShown()
        }
        onMovingChanged: {
            if (!moving && pager.dropped && !pager.waiting)
                pager.clear()
        }
    }

    // ---- Carrying events to other months -----------------------------------
    /// The edge an event dragged to `scenePosition` is held at: -1 at the left
    /// or past it, 1 at the right, else 0.
    function edgeAt(scenePosition) {
        const at = root.mapFromItem(null, scenePosition.x, scenePosition.y)
        return at.x < Theme.space4 ? -1 : at.x > root.width - Theme.space4 ? 1 : 0
    }

    function carryFrom(chip, scenePosition) {
        // Kept, rather than bound to the carry, so the chip stays out of the
        // drag until the page replaces it.
        chip.carried = true
        const grab = chip.mapFromItem(null, scenePosition.x, scenePosition.y)
        pager.carry = {
            "event": chip.event,
            "origin": root.dateFor(root.dragFrom),
            "grab": grab,
            "width": chip.width
        }
        root.dragFrom = -1
    }

    function dropCarried(scenePosition) {
        const carry = pager.carry
        const index = root.cellAt(scenePosition)
        root.dropIndex = -1
        const days = index < 0 ? 0 : Views.daysBetween(carry.origin, root.dateFor(index))
        if (days === 0) {
            pager.clear()
            return
        }
        pager.dropped = true
        mover.move(ghost.item, carry.event, Settings.times.shifted(carry.event.start, days, 0),
                   Settings.times.shifted(carry.event.end, days, 0))
        // Busy with another change, so nothing is waiting to be saved; a change saved at once
        // leaves the stand-in waiting for the event to show.
        if (!mover.moving && !pager.waiting)
            pager.clear()
    }

    DragPager {
        id: pager
        model: root.model
        onHandOff: (item, scenePosition) => root.carryFrom(item, scenePosition)
        onPageRequested: direction => root.pageRequested(direction)
        // Dropped or canceled, no day waits for it.
        onCarryChanged: {
            if (!carry)
                root.dropIndex = -1
        }
        onMoved: scenePosition => {
            root.dropIndex = root.cellAt(scenePosition)
            pager.track(null, scenePosition, root.edgeAt(scenePosition))
        }
        onReleased: scenePosition => root.dropCarried(scenePosition)
    }

    // The event being carried to another month, under the pointer.
    Loader {
        id: ghost

        readonly property point at: root.mapFromItem(null, pager.point.x, pager.point.y)

        active: pager.carry !== null
        z: 10
        x: pager.carry ? at.x - pager.carry.grab.x : 0
        y: pager.carry ? at.y - pager.carry.grab.y : 0

        sourceComponent: MonthChip {
            enabled: false
            modelData: pager.carry.event
            width: pager.carry.width
        }
    }

    /// One event in a day cell: all-day events as stickers, timed ones as a dot,
    /// the start time and the title.
    component MonthChip: AbstractButton {
        id: chip

        required property var modelData
        readonly property var event: modelData
        readonly property bool faded: event.declined || (Settings.dimPast && event.end < Clock.now)

        /// Where the chip was dropped, held there while the move is saved.
        property point held
        property bool settling: false
        /// Being dragged to another day.
        readonly property bool dragging: drag.active
        /// The view has taken over the drag to carry the event to another month.
        property bool carried: false

        signal dragged(point scenePosition)
        signal dropped

        function settle() {
            settling = false
        }

        height: AppTheme.monthChipHeight
        opacity: carried ? 0 : faded ? Theme.fadedOpacity : 1
        Accessible.name: event.summary
        transform: Translate {
            x: chip.settling ? chip.held.x : drag.activeTranslation.x
            y: chip.settling ? chip.held.y : drag.activeTranslation.y
        }

        HoverHandler {
            cursorShape: drag.active ? Qt.ClosedHandCursor : denied.active ? Qt.ForbiddenCursor :
                                                                             Qt.PointingHandCursor
        }
        // A read-only event cannot move; trying to drag it shows as much.
        DragHandler {
            id: denied
            target: null
            enabled: chip.event.canEdit !== true
            cursorShape: Qt.ForbiddenCursor
        }
        DragHandler {
            id: drag
            target: null
            // Handing the drag off ends it here.
            enabled: chip.event.canEdit === true && !chip.settling && !chip.carried
            onCentroidChanged: {
                if (active && !chip.carried)
                    chip.dragged(centroid.scenePosition)
            }
            onActiveChanged: {
                if (active || chip.carried)
                    return
                chip.held = Qt.point(activeTranslation.x, activeTranslation.y)
                chip.settling = true
                chip.dropped()
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm
            readonly property bool pending: chip.event.allDay && chip.event.response
                                            === "needsAction"

            color: pending ? Theme.surface : chip.event.allDay ? AppTheme.calendarColor(chip.event.calendarColor,
                                                                                        AppTheme.calendar) :
                                                                 chip.hovered ? Theme.surfaceAlt :
                                                                                "transparent"
            border.width: pending ? AppTheme.inviteOutline : 0
            border.color: AppTheme.calendarColor(chip.event.calendarColor, AppTheme.calendar)

            Stripes {
                visible: chip.event.allDay && response === "tentative"
                anchors.fill: parent
                radius: parent.radius
                calendarColor: chip.event.calendarColor
                response: chip.event.response
            }
        }

        contentItem: Row {
            leftPadding: Theme.space2
            spacing: Theme.space2

            CalendarMark {
                visible: !chip.event.allDay
                anchors.verticalCenter: parent.verticalCenter
                width: 7
                height: 7
                calendarColor: chip.event.calendarColor
                response: chip.event.response
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: chip.width - x - Theme.space2
                text: chip.event.allDay ? chip.event.summary : qsTr("%1 %2").arg(Settings.times.time(
                                                                                     chip.event.start)).arg(
                                              chip.event.summary)
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: chip.event.allDay && chip.event.response !== "needsAction"
                       ? AppTheme.calendarInk(chip.event.calendarColor, AppTheme.calendar) :
                         Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textXs
                font.weight: Theme.weightBold
                font.strikeout: chip.event.declined
            }
        }
    }
}
