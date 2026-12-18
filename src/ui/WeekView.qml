pragma ComponentBehavior: Bound
import Callie.Ui

import QtQuick
import QtQuick.Controls

Item {
    id: root

    required property EventModel model

    /// A day's heading was clicked, to look at that day on its own.
    signal dayClicked(date day)
    /// A time was drawn on the grid for a new event: minutes into `day`, with
    /// the drawn block to open the composer beside.
    signal rangeDrawn(date day, int fromMinutes, int toMinutes, Item block)
    /// An event held at an edge asks for the days before (-1) or after (1).
    signal pageRequested(int direction)

    /// Forgets the drawn block, once its composer has closed.
    function clearDraft() {
        drawer.column = -1
    }
    property date anchorDate: Clock.now
    property int dayCount: 7

    /// Whether each column shows: a week can leave out the weekend, which
    /// keeps its place in the model but takes no width.
    readonly property var shown: {
        const list = []
        for (let i = 0; i < dayCount; ++i)
            list.push(dayCount < 7 || !Settings.hideWeekends || !root.model.isDayOff(dateForColumn(
                                                                                         i)))

        return list
    }
    readonly property int shownCount: shown.filter(s => s).length

    readonly property int todayColumn: {
        for (let i = 0; i < dayCount; ++i)
            if (shown[i] && isToday(dateForColumn(i)))
                return i
        return -1
    }
    // Today's column can take a larger share of the width.
    readonly property real todayShare: Settings.widenToday && todayColumn >= 0
                                       ? AppTheme.todayShare : 1
    /// The width of an ordinary day column.
    readonly property real dayWidth: (width - AppTheme.gutterWidth) / Math.max(1, shownCount - 1
                                                                               + todayShare)

    /// How tall an hour is drawn: the working day and a margin either side
    /// fill the grid, down to a minimum.
    readonly property int hourHeight: Math.max(AppTheme.minHourHeight, Math.floor(grid.height
                                                                                  / shownHours))
    readonly property real workHours: (Settings.workEnd - Settings.workStart) / 60
    readonly property real shownHours: Math.max(AppTheme.fitHours, workHours) + 2
                                       * AppTheme.fitMargin / 60

    function columnX(i) {
        let x = AppTheme.gutterWidth
        for (let j = 0; j < i; ++j)
            x += columnWidth(j)
        return x
    }

    function columnWidth(i) {
        if (!shown[i])
            return 0
        return i === todayColumn ? todayShare * dayWidth : dayWidth
    }

    function dateForColumn(i) {
        const d = new Date(root.anchorDate)
        d.setDate(d.getDate() + i)
        return d
    }

    function isToday(d) {
        // Today in the chosen zone, which can differ from the system's.
        const now = Settings.times.date(Clock.now)
        if (d.getFullYear() !== now.getFullYear())
            return false
        if (d.getMonth() !== now.getMonth())
            return false
        return d.getDate() === now.getDate()
    }

    // ---- Day header --------------------------------------------------------
    Item {
        id: header

        /// The weekday and date, above where a day's work place shows.
        readonly property int dateHeight: 64
        readonly property bool hasWorkPlaces: root.model.workPlaces.some(p => p !== "")

        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        height: dateHeight + (hasWorkPlaces ? Theme.textXs + Theme.space2 : 0)

        // The week's number, in the corner above the hours.
        Text {
            visible: Settings.weekNumbers
            width: AppTheme.gutterWidth
            height: header.dateHeight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: qsTr("W%1").arg(Views.weekNumber(root.dateForColumn(0), Settings.firstDayOfWeek))
            color: Theme.textFaint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textXs
            font.weight: Theme.weightHeavy
        }

        Row {
            anchors.fill: parent
            leftPadding: AppTheme.gutterWidth

            Repeater {
                model: root.dayCount

                Item {
                    id: dayHeader
                    required property int index
                    readonly property date date: root.dateForColumn(index)
                    readonly property bool today: root.isToday(date)

                    width: root.columnWidth(index)
                    height: header.height
                    visible: width > 0

                    TapHandler {
                        onTapped: root.dayClicked(dayHeader.date)
                    }
                    HoverHandler {
                        cursorShape: root.dayCount > 1 ? Qt.PointingHandCursor : Qt.ArrowCursor
                    }

                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: (header.dateHeight - height) / 2
                        spacing: Theme.space1

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: Qt.formatDate(dayHeader.date, "ddd").toUpperCase()
                            color: dayHeader.today ? Theme.accent : Theme.textFaint
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.textXs
                            font.weight: Theme.weightHeavy
                            font.letterSpacing: 0.8
                        }

                        // Today's date is an accent sticker; the rest are plain.
                        Item {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 33
                            height: 33

                            Rectangle {
                                visible: dayHeader.today
                                anchors {
                                    fill: parent
                                    topMargin: Theme.stickerEdge
                                    bottomMargin: -Theme.stickerEdge
                                }
                                radius: Theme.radiusMd
                                color: Theme.accentEdge
                            }
                            Rectangle {
                                anchors.fill: parent
                                radius: Theme.radiusMd
                                color: dayHeader.today ? Theme.accent : "transparent"
                            }
                            Text {
                                anchors.centerIn: parent
                                text: dayHeader.date.getDate()
                                color: dayHeader.today ? Theme.accentText : Theme.text
                                font.family: Theme.displayFontFamily
                                font.pixelSize: AppTheme.textDate
                                font.weight: Theme.weightBold
                                font.features: {
                                    "tnum": 1
                                }
                            }
                        }
                    }

                    // Where the user works that day, such as Home or Office.
                    Text {
                        anchors {
                            left: parent.left
                            right: parent.right
                            bottom: parent.bottom
                            bottomMargin: Theme.space1
                        }
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: root.model.workPlaces[dayHeader.index] || ""
                        textFormat: Text.PlainText
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textXs
                        font.weight: Theme.weightBold
                    }
                }
            }
        }
    }

    // ---- All-day events ----------------------------------------------------
    Item {
        id: allDayStrip

        anchors {
            top: header.bottom
            left: parent.left
            right: parent.right
        }
        // A thin strip when empty, so the grid still starts below a hairline.
        height: root.model.allDayRows > 0 ? root.model.allDayRows * AppTheme.allDayRowHeight + Theme.space2 :
                                            Theme.space4
        clip: true

        HoverHandler {
            id: stripHover
        }

        Repeater {
            model: root.model

            AllDayChip {
                id: chip
                view: root
                carried: pager.carry !== null && pager.carry.event.eventId === eventId
                onActivated: root.showDetails(chip)
                onDraggedTo: scenePosition => pager.track(chip, scenePosition, root.edgeAt(
                                                              scenePosition))
                onMoveRequested: (days, endDays) => root.commitChange(chip, 0, days, 0, endDays)
            }
        }

        // The all-day event being carried to other days, where it would land.
        AllDayChip {
            id: chipGhost

            readonly property var event: pager.carry && !pager.carry.timed ? pager.carry.event :
                                                                             null

            visible: event !== null && root.carried !== null
            enabled: false
            view: root
            z: 3
            index: -1
            eventId: event ? event.eventId : ""
            summary: event ? event.summary : ""
            allDay: true
            firstDay: root.carried ? root.carried.column : 0
            daySpan: event !== null ? pager.carry.span : 1
            lane: 0
            calendarColor: event ? event.calendarColor : "transparent"
            declined: event ? event.declined : false
            response: event ? event.response : ""
            end: event ? event.end : new Date()
            joinUrl: event ? event.joinUrl : ""
            canEdit: false
        }

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            height: 1
            color: Theme.hairline
        }
    }

    // ---- Scrollable time grid ---------------------------------------------
    Flickable {
        id: grid
        anchors {
            top: allDayStrip.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        contentHeight: 24 * root.hourHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        /// The hour height contentY was last placed for.
        property int drawnHour: 0
        /// Minutes into the day at the top, kept while the hours grow or shrink.
        property real topMinute: 0

        function place() {
            drawnHour = root.hourHeight
            contentY = Math.min(topMinute / 60 * drawnHour, Math.max(0, contentHeight - height))
        }

        // Open on the working day, a little above its start so that hour's label shows.
        Component.onCompleted: {
            topMinute = Math.max(0, Settings.workStart - AppTheme.fitMargin)
            place()
        }
        // Flickable clamps contentY to a shrunken height first, so the top
        // comes from topMinute rather than from where contentY was left.
        onContentHeightChanged: {
            if (drawnHour > 0)
                place()
        }
        onContentYChanged: {
            if (drawnHour === root.hourHeight)
                topMinute = contentY * 60 / drawnHour
        }

        // Inset so the window's resize strip does not cover the handle.
        ScrollBar.vertical: ScrollBar {
            rightPadding: Theme.resizeBorder + Theme.space1
        }

        Item {
            width: grid.width
            height: grid.contentHeight

            // Hour lines + gutter labels
            Repeater {
                model: 24

                Item {
                    id: hourRow
                    required property int index
                    y: index * root.hourHeight
                    width: grid.width
                    height: root.hourHeight

                    Rectangle {
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                        }
                        anchors.leftMargin: AppTheme.gutterWidth
                        height: 1
                        color: Theme.hairline
                    }

                    Text {
                        anchors {
                            right: parent.left
                            top: parent.top
                        }
                        anchors.rightMargin: -AppTheme.gutterWidth + Theme.space3
                        anchors.topMargin: -7
                        visible: hourRow.index > 0
                        text: Settings.times.hour(hourRow.index)
                        color: Theme.textFaint
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textXs
                        font.weight: Theme.weightBold
                        font.features: {
                            "tnum": 1
                        }
                    }
                }
            }

            // Day columns: a hairline on the left, a wash on today and on days off.
            Repeater {
                model: root.dayCount

                Rectangle {
                    id: column
                    required property int index
                    readonly property date date: root.dateForColumn(index)
                    readonly property bool dayOff: root.model.isDayOff(date)

                    x: root.columnX(index)
                    width: root.columnWidth(index)
                    visible: width > 0
                    height: grid.contentHeight
                    color: root.isToday(date) ? AppTheme.todayWash : dayOff ? AppTheme.dayOffWash :
                                                                              "transparent"

                    // Outside working hours, shaded like a day off.
                    Rectangle {
                        visible: Settings.showWorkHours && !column.dayOff
                        width: parent.width
                        height: Settings.workStart / 60 * root.hourHeight
                        color: AppTheme.dayOffWash
                    }
                    Rectangle {
                        visible: Settings.showWorkHours && !column.dayOff
                        y: Settings.workEnd / 60 * root.hourHeight
                        width: parent.width
                        height: parent.height - y
                        color: AppTheme.dayOffWash
                    }

                    Rectangle {
                        width: 1
                        height: parent.height
                        color: Theme.hairline
                    }
                }
            }

            // Dragging across empty time draws a new event, in snapped steps.
            MouseArea {
                id: drawer

                property int column: -1
                /// The slot first pressed, which the drawn range always keeps.
                property int pressedMinute: 0
                property int fromMinutes: 0
                property int toMinutes: 0
                /// Only a real drag draws; a plain click does nothing.
                property bool dragged: false
                readonly property int firstMinute: Math.min(fromMinutes, toMinutes)
                readonly property int lastMinute: Math.max(fromMinutes, toMinutes)

                function minutesAt(y) {
                    const snapped = Math.round(y / root.hourHeight * 60 / AppTheme.snapMinutes)
                          * AppTheme.snapMinutes
                    return Math.max(0, Math.min(24 * 60, snapped))
                }

                function columnAt(x) {
                    return root.columnAtX(x)
                }

                HoverHandler {
                    id: gridHover
                }

                x: AppTheme.gutterWidth
                width: root.columnX(root.dayCount) - AppTheme.gutterWidth
                height: grid.contentHeight
                // Keeps the drag from scrolling the grid instead; the wheel still scrolls.
                preventStealing: true
                cursorShape: Qt.CrossCursor

                onPressed: mouse => {
                    dragged = false
                    pressedMinute = Math.floor(mouse.y / root.hourHeight * 60
                                               / AppTheme.snapMinutes) * AppTheme.snapMinutes
                    fromMinutes = pressedMinute
                    toMinutes = pressedMinute + AppTheme.snapMinutes
                    column = -1
                    pressColumn = columnAt(mouse.x + x)
                    pressY = mouse.y
                }
                onPositionChanged: mouse => {
                    if (!dragged && Math.abs(mouse.y - pressY) < root.hourHeight / 8)
                        return
                    dragged = true
                    column = pressColumn
                    const at = minutesAt(mouse.y)
                    // Downward from the pressed slot, or upward to include it.
                    if (at > pressedMinute) {
                        fromMinutes = pressedMinute
                        toMinutes = Math.max(at, pressedMinute + AppTheme.snapMinutes)
                    } else {
                        fromMinutes = at
                        toMinutes = pressedMinute + AppTheme.snapMinutes
                    }
                }
                onReleased: {
                    if (dragged && column >= 0)
                        root.rangeDrawn(root.dateForColumn(column), firstMinute, lastMinute, draft)
                    else
                        column = -1
                }

                property int pressColumn: -1
                property real pressY: 0
            }

            // The new event being drawn, until its composer closes.
            Rectangle {
                id: draft

                readonly property date day: root.dateForColumn(Math.max(0, drawer.column))

                visible: drawer.column >= 0
                z: 60
                x: root.columnX(Math.max(0, drawer.column)) + 3
                y: drawer.firstMinute / 60 * root.hourHeight
                width: root.columnWidth(Math.max(0, drawer.column)) - 6
                height: (drawer.lastMinute - drawer.firstMinute) / 60 * root.hourHeight - 2
                radius: Theme.radiusMd
                color: Theme.tint(Theme.accent, 0.35)
                border.width: 2
                border.color: Theme.accent

                Text {
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: Theme.space2
                    }
                    text: qsTr("%1 to %2").arg(Settings.times.time(Settings.times.at(draft.day,
                                                                                     drawer.firstMinute))).arg(
                              Settings.times.time(Settings.times.at(draft.day, drawer.lastMinute)))
                    elide: Text.ElideRight
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textXs
                    font.weight: Theme.weightHeavy
                }
            }

            // Events
            Repeater {
                model: root.model

                EventBlock {
                    id: block
                    hourHeight: root.hourHeight

                    required property int index
                    required property string uid
                    required property string eventId
                    required property int dayIndex
                    required property int startMinutes
                    required property int durationMinutes
                    required property int lane
                    required property int laneCount
                    required property int roomMinutes
                    required property bool allDay

                    readonly property real columnInner: root.columnWidth(dayIndex) - 6
                    readonly property real laneWidth: columnInner / laneCount
                    // Stepping in within its lane never takes more than half of it.
                    readonly property real indent: Math.min(depth * AppTheme.cascadeIndent,
                                                            laneWidth / 2)

                    visible: !allDay && dayIndex >= 0 && dayIndex < root.dayCount
                             && root.columnWidth(dayIndex) > 0 && !carried
                    carried: pager.carry !== null && pager.carry.event.eventId === eventId

                    x: root.columnX(dayIndex) + 3 + lane * laneWidth + indent
                    width: laneWidth - indent - (laneCount > 1 ? 3 : 0)
                    y: startMinutes / 60 * root.hourHeight
                    height: {
                        const pixels = durationMinutes / 60 * root.hourHeight
                        // A clear gap under each, so back-to-back events read as two; a short one
                        // keeps room for its sticker edge and a pixel of the grid, though never
                        // more than half of the event.
                        const wanted = Math.max(Theme.stickerEdge + 1, Math.min(Theme.space2 + Theme.stickerEdge,
                                                                                pixels / 4))
                        const gap = Math.min(wanted, pixels / 2)
                        // Too short to read, a block grows toward the shortest readable height,
                        // but never into the block below it, so events sit flush as their times do.
                        const room = roomMinutes < 0 ? Infinity : roomMinutes / 60 * root.hourHeight
                                                       - gap
                        return Math.max(pixels - gap + stretchHeight, Math.min(
                                            AppTheme.minEventHeight, room))
                    }

                    onActivated: root.showDetails(block)
                    onHoveredChanged: root.blockHovered(block, hovered)

                    lengthMinutes: durationMinutes

                    onDraggedTo: scenePosition => root.dragBlock(block, scenePosition)
                    onMoveRequested: (deltaMinutes, deltaDays) => root.commitChange(block,
                                                                                    deltaMinutes,
                                                                                    deltaDays, 0)
                    onResizeRequested: deltaMinutes => root.commitChange(block, 0, 0, deltaMinutes)
                    onStartResizeRequested: deltaMinutes => root.commitChange(block, deltaMinutes, 0,
                                                                              -deltaMinutes)
                }
            }

            // The timed event being carried to other days, where it would land.
            EventBlock {
                id: ghost

                hourHeight: root.hourHeight

                readonly property var event: pager.carry && pager.carry.timed ? pager.carry.event :
                                                                                null

                visible: event !== null && root.carried !== null
                enabled: false
                z: 100
                opacity: 0.85
                x: root.carried ? root.columnX(root.carried.column) + 3 : 0
                y: root.carried ? root.carried.minutes / 60 * root.hourHeight : 0
                width: root.carried ? root.columnWidth(root.carried.column) - 6 : 0
                height: Math.max(AppTheme.minEventHeight, (event !== null ? pager.carry.length : 0)
                                 / 60 * root.hourHeight - Theme.space2 - Theme.stickerEdge)
                summary: event ? event.summary : ""
                location: event ? event.location : ""
                joinUrl: event ? event.joinUrl : ""
                calendarName: event ? event.calendarName : ""
                description: event ? event.description : ""
                calendarColor: event ? event.calendarColor : "transparent"
                start: root.carried ? root.carried.from : new Date()
                end: root.carried ? root.carried.to : new Date()
                declined: event ? event.declined : false
                depth: 0
                response: event ? event.response : ""
                canEdit: false
            }

            // The current time across the whole week, faint beside today's line.
            Rectangle {
                visible: now.visible
                x: AppTheme.gutterWidth
                y: now.y + now.height / 2 - height / 2
                width: root.columnX(root.dayCount) - AppTheme.gutterWidth
                height: 1
                z: 49
                color: Theme.tint(Theme.accent, 0.45)
            }

            // Now indicator: an accent line across today, with the time in the gutter.
            Item {
                id: now
                readonly property date current: Clock.now
                readonly property int columnIndex: root.todayColumn

                visible: columnIndex >= 0
                y: Settings.times.minutesIntoDay(current) / 60 * root.hourHeight
                x: root.columnX(columnIndex) + 2
                width: root.columnWidth(columnIndex) - 4
                height: 3
                z: 50

                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: Theme.accent
                }

                Rectangle {
                    anchors {
                        verticalCenter: parent.verticalCenter
                        horizontalCenter: parent.left
                    }
                    width: 13
                    height: 13
                    radius: width / 2
                    color: Theme.accent
                    border.width: 3
                    border.color: Theme.bg
                }
            }

            Rectangle {
                visible: now.visible
                z: 50
                x: Theme.space1
                y: now.y + now.height / 2 - height / 2
                width: nowLabel.implicitWidth + 12
                height: nowLabel.implicitHeight + 2
                radius: height / 2
                color: Theme.accent

                Text {
                    id: nowLabel
                    anchors.centerIn: parent
                    text: Settings.times.time(now.current)
                    color: Theme.accentText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textXs
                    font.weight: Theme.weightHeavy
                    font.features: {
                        "tnum": 1
                    }
                }
            }
        }
    }

    // ---- Event tooltip and details -----------------------------------------
    function whenText(block) {
        return qsTr("%1 to %2").arg(Settings.times.time(block.start)).arg(Settings.times.time(
                                                                              block.end))
    }

    // Beside the event, on whichever side has room, kept inside the view.
    function placeBeside(block, popup) {
        mover.placeBeside(block, popup)
    }

    property EventBlock hoveredBlock: null

    // A sync rebuilds the blocks, which clears this without a hover change.
    onHoveredBlockChanged: {
        if (!hoveredBlock) {
            tipDelay.stop()
            tip.visible = false
        }
    }

    function blockHovered(block, hovered) {
        if (hovered && pager.carry)
            return
        if (hovered) {
            hoveredBlock = block
            tipDelay.restart()
        } else if (hoveredBlock === block) {
            hoveredBlock = null
            tipDelay.stop()
            tip.visible = false
        }
    }

    /// Scrolls the day: "scrollDown" and "scrollUp" by an hour, "top" and "bottom" all the way.
    function scroll(how) {
        const hours = {
            "top": -Infinity,
            "scrollUp": -1,
            "scrollDown": 1,
            "bottom": Infinity
        }
        const end = Math.max(0, grid.contentHeight - grid.height)
        grid.contentY = Math.max(0, Math.min(end, grid.contentY + hours[how] * root.hourHeight))
    }

    /// Where a copy of `event` pasted now would start: the slot under the
    /// pointer, or its day at the event's time of day over the all-day strip.
    function pasteTarget(event) {
        if (gridHover.hovered) {
            const at = gridHover.point.position
            return Settings.times.at(root.dateForColumn(drawer.columnAt(at.x + drawer.x)), drawer.minutesAt(
                                         at.y))
        }
        if (stripHover.hovered)
            return Settings.times.at(root.dateForColumn(root.columnAtX(stripHover.point.position.x)),
                                     Settings.times.minutesIntoDay(event.start))
        return null
    }

    function showDetails(block) {
        tipDelay.stop()
        tip.visible = false
        details.showNear(root.model.eventAt(block.index), root.model.callService(block.joinUrl),
                         block)
    }

    /// Opens the details of the event in `row`, centered, for when there is no
    /// block under the pointer to place them by.
    function showRow(row) {
        const event = root.model.eventAt(row)
        details.showCentered(event, root.model.callService(event.joinUrl))
    }

    Timer {
        id: tipDelay
        interval: 450
        onTriggered: {
            const block = root.hoveredBlock
            if (!block || details.opened)
                return
            tip.summary = block.summary
            tip.when = block.calendarName ? qsTr("%1, %2").arg(root.whenText(block)).arg(
                                                block.calendarName) : root.whenText(block)
            tip.timing = root.model.timing(block.start, block.end, Clock.now)
            tip.hasCall = root.model.callService(block.joinUrl) !== ""
            root.placeBeside(block, tip)
            tip.visible = true
        }
    }

    EventTip {
        id: tip
        visible: false
        z: 200
    }

    // ---- Moving and stretching events -----------------------------------------
    /// The shown column under `x`, or the nearest shown one past either edge.
    function columnAtX(x) {
        let found = -1
        for (let i = 0; i < root.dayCount; ++i) {
            if (!root.shown[i])
                continue
            if (found < 0 || x >= root.columnX(i))
                found = i
        }
        return Math.max(0, found)
    }

    function dragBlock(block, scenePosition) {
        tipDelay.stop()
        tip.visible = false
        const at = block.parent.mapFromItem(null, scenePosition.x, scenePosition.y)
        const column = root.columnAtX(at.x)
        block.dayShift = column - block.dayIndex
        block.dayShiftX = root.columnX(column) - root.columnX(block.dayIndex)
        pager.track(block, scenePosition, root.edgeAt(scenePosition))
    }

    /// Saves a drop: `minutes` and `days` move the event, `length` minutes and
    /// `endDays` days stretch it.
    function commitChange(block, minutes, days, length, endDays) {
        const event = root.model.eventAt(block.index)
        // The block already kept the shift within its day and the shown days.
        const from = Settings.times.shifted(event.start, days, minutes)
        const to = Settings.times.shifted(event.end, days + (endDays || 0), minutes + length)
        mover.move(block, event, from, to)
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

    // ---- Carrying events to other days -------------------------------------
    /// The edge an event dragged to `scenePosition` is held at: -1 over the
    /// hours or past them, 1 at the right edge, else 0.
    function edgeAt(scenePosition) {
        const at = root.mapFromItem(null, scenePosition.x, scenePosition.y)
        return at.x < AppTheme.gutterWidth ? -1 : at.x > root.width - Theme.space5 ? 1 : 0
    }

    /// Where the carried event would land if dropped now: its new times, and
    /// the column (its first, when all day) and the minutes into the day it shows at.
    readonly property var carried: {
        const carry = pager.carry
        if (!carry)
            return null
        const at = grid.contentItem.mapFromItem(null, pager.point.x, pager.point.y)
        const column = root.columnAtX(at.x) - (carry.timed ? 0 : carry.grab)
        const days = Views.daysBetween(carry.origin, root.dateForColumn(column))
        let minutes = 0
        let top = 0
        if (carry.timed) {
            const latest = 24 * 60 - AppTheme.snapMinutes
            top = Math.max(0, Math.min(latest, Math.round((at.y - carry.grab) / root.hourHeight * 60
                                                          / AppTheme.snapMinutes)
                                       * AppTheme.snapMinutes))
            minutes = top - Settings.times.minutesIntoDay(carry.event.start)
        }
        return {
            "column": column,
            "minutes": top,
            "days": days,
            "from": Settings.times.shifted(carry.event.start, days, minutes),
            "to": Settings.times.shifted(carry.event.end, days, minutes)
        }
    }

    /// Notes what `item` drags, so the drag survives the page rebuilding it.
    function carryFrom(item, scenePosition) {
        const event = root.model.eventAt(item.index)
        // Kept, rather than bound to the carry, so the item stays out of the
        // drag until the page replaces it.
        item.carried = true
        if (item instanceof AllDayChip) {
            pager.carry = {
                "event": event,
                "timed": false,
                "origin": root.dateForColumn(item.firstDay),
                "grab": Math.max(0, item.grabColumn - item.firstDay),
                "span": item.daySpan
            }
        } else {
            pager.carry = {
                "event": event,
                "timed": true,
                "origin": root.dateForColumn(item.dayIndex),
                "grab": item.mapFromItem(null, scenePosition.x, scenePosition.y).y,
                "length": item.durationMinutes
            }
        }
    }

    function dropCarried() {
        const move = root.carried
        const carry = pager.carry
        if (!move || move.from.getTime() === carry.event.start.getTime()) {
            pager.clear()
            return
        }
        pager.dropped = true
        mover.move(carry.timed ? ghost : chipGhost, carry.event, move.from, move.to)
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
        onMoved: scenePosition => pager.track(null, scenePosition, root.edgeAt(scenePosition))
        onReleased: root.dropCarried()
    }

    /// An event copied from its card.
    signal eventCopied(var event)

    EventDetails {
        id: details
        source: root.model.source
        onCopied: event => root.eventCopied(event)
    }
}
