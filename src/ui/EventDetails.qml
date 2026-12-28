pragma ComponentBehavior: Bound
import Callie.Ui
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

/// The card that opens when an event is clicked: a header in the event's
/// calendar colors, the user's answer when invited, a join button for calls,
/// where, which calendar and the notes, then writing to guests and deleting.
/// Escape or a click outside closes it.
Popup {
    id: root

    /// The event as one of EventModel's row maps.
    property var event: ({})
    /// Where answers and deletions go.
    property CalendarSource source
    /// The user's answer, kept here so the card follows a change at once.
    property string response
    /// An answer ("accepted", "tentative", "declined") or "delete" waiting for
    /// its this-event-or-all choice, which repeating events ask for.
    property string pending
    readonly property bool repeats: (event.seriesId || "") !== "" && !event.detached

    property string summary
    property string when
    property string location
    property url joinUrl
    property url webUrl
    /// From EventModel.callService: empty when the link should not be opened.
    property string callService
    property string calendarName
    property color calendarColor
    property string description

    readonly property color fill: AppTheme.calendarColor(calendarColor, AppTheme.calendar)
    readonly property color ink: AppTheme.calendarInk(calendarColor, AppTheme.calendar)
    /// Fills the card from one of EventModel.eventsOn()'s maps and opens it.
    /// The card has turned into a form to change the event.
    property bool editing: false

    function show(event, service) {
        editing = false
        const day = Qt.formatDate(Settings.times.date(event.start), "dddd, MMMM d")
        summary = event.summary
        when = event.allDay ? day : qsTr("%1, %2").arg(day).arg(qsTr("%1 to %2").arg(Settings.times.time(
                                                                                         event.start)).arg(
                                                                    Settings.times.time(event.end)))
        location = event.location
        joinUrl = event.joinUrl
        webUrl = event.webUrl || ""
        callService = service
        calendarName = event.calendarName
        calendarColor = event.calendarColor
        description = event.description
        root.event = event
        response = event.response || ""
        pending = ""
        deleteButton.armed = false
        eventActions.clearError()
        open()
    }

    /// Answers or deletes now, or first asks which occurrences when it repeats.
    function act(action) {
        if (repeats && pending !== action) {
            pending = action
            return
        }
        perform(action, false)
    }

    function perform(action, wholeSeries) {
        pending = ""
        if (action === "delete")
            eventActions.remove(event, wholeSeries)
        else
            eventActions.respond(event, action, wholeSeries)
    }

    EventActions {
        id: eventActions
        source: root.source
        onResponded: (eventId, status) => {
            if (eventId === root.event.eventId)
                root.response = status
        }
        onRemoved: eventId => {
            if (eventId === root.event.eventId)
                root.close()
        }
        onDuplicated: root.close()
    }

    /// Copies the event to the same time, in a calendar that can take it.
    function duplicate() {
        eventActions.duplicate(event, new Date(NaN), Settings.defaultCalendar
                               || Settings.newEventCalendar)
    }

    /// The event was copied, to be pasted elsewhere.
    signal copied(var event)

    // In the card, since an open card keeps the window's shortcuts from working,
    // with the keys from the table the help lists.
    KeyRouter {
        id: keyTable
    }
    /// The key actions by id, read once: the list is rebuilt on every read.
    readonly property var keyActions: {
        const byId = {}
        for (const action of keyTable.actions)
            byId[action.id] = action
        return byId
    }
    function keysFor(id) {
        return keyActions[id].standard
    }
    /// `label` with the first key that does the same.
    function tip(label, id) {
        const keys = keyActions[id].keys
        return keys.length > 0 ? qsTr("%1 (%2)").arg(label).arg(keys[0]) : label
    }
    Shortcut {
        sequences: root.keysFor("copy")
        enabled: root.opened && !root.editing
        onActivated: root.copied(root.event)
    }
    Shortcut {
        sequences: root.keysFor("duplicate")
        enabled: root.opened && !root.editing && !eventActions.busy
        onActivated: root.duplicate()
    }

    /// show(), then places the card centered near the top of the parent view,
    /// for when there is no event under the pointer to place it by.
    function showCentered(event, service) {
        show(event, service)
        x = (parent.width - width) / 2
        y = Theme.space7
    }

    /// show(), then places the card by `item`: to its right if there is room,
    /// else to its left, else below it, always inside the parent view.
    function showNear(event, service, item) {
        show(event, service)
        const area = parent
        const gap = Theme.space3
        const right = item.mapToItem(area, item.width + gap, 0)
        const left = item.mapToItem(area, -gap - width, 0)
        if (right.x + width <= area.width || left.x >= 0) {
            x = right.x + width <= area.width ? right.x : left.x
            y = Math.min(Math.max(0, right.y), area.height - height - gap)
            return
        }
        const below = item.mapToItem(area, 0, item.height + gap)
        x = Math.min(Math.max(0, below.x + Theme.space7), area.width - width - gap)
        y = below.y + height <= area.height ? below.y : Math.max(0, below.y - item.height - height
                                                                 - 2 * gap)
    }

    readonly property bool hasCall: callService !== ""
    readonly property string callName: ({
                                            "zoom": qsTr("Join Zoom call"),
                                            "meet": qsTr("Join Google Meet"),
                                            "teams": qsTr("Join Teams call")
                                        })[callService] || qsTr("Join call")

    // Wider while it is a form, which has more to hold.
    width: editing ? 400 : 320
    // Keeps the whole card inside the window, wherever its event sits.
    margins: Theme.space3
    padding: 0
    // A click elsewhere only closes the card, rather than landing on what is under it.
    modal: true
    focus: true
    // A click elsewhere would lose what is being typed, so the form needs Cancel or Escape.
    closePolicy: editing ? Popup.CloseOnEscape : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onClosed: editing = false

    enter: Transition {
        NumberAnimation {
            property: "scale"
            from: 0.94
            to: 1
            duration: Theme.durMed
            easing.type: Theme.easingBounce
            easing.overshoot: Theme.bounce
        }
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: Theme.durFast
        }
    }

    Overlay.modal: Scrim {}

    background: Rectangle {
        radius: Theme.radiusXl
        color: Theme.surface
        border.color: Theme.border

        SoftShadow {
            anchors.fill: parent
            radius: parent.radius
        }
    }

    // Scrolls, by the wheel or its bar, when the notes or guests make the card taller than the
    // window. Dragging is left to selecting text.
    contentItem: Flickable {
        id: scroller

        implicitWidth: content.implicitWidth
        implicitHeight: content.implicitHeight
        contentWidth: width
        contentHeight: content.height
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {
            policy: scroller.contentHeight > scroller.height ? ScrollBar.AsNeeded :
                                                               ScrollBar.AlwaysOff
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: event => scroller.contentY = Math.max(0, Math.min(scroller.contentHeight
                                                                       - scroller.height,
                                                                       scroller.contentY
                                                                       - event.angleDelta.y / 2))
        }

        Column {
            id: content

            // The form, in place of everything else while editing.
            Column {
                visible: root.editing
                width: root.width
                padding: Theme.space5

                EventEditor {
                    id: editor
                    width: parent.width - 2 * parent.padding
                    actions: eventActions
                    onFinished: saved => {
                        root.editing = false
                        if (saved)
                            root.close()
                    }
                }
            }

            // Header: the event's own colors.
            Rectangle {
                visible: !root.editing
                width: root.width
                height: header.implicitHeight + 2 * Theme.space4
                topLeftRadius: Theme.radiusXl
                topRightRadius: Theme.radiusXl
                color: root.fill

                Row {
                    id: header
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        leftMargin: Theme.space5
                        rightMargin: Theme.space4
                    }
                    spacing: Theme.space3

                    Column {
                        width: header.width - closeButton.width - header.spacing
                        spacing: Theme.space1

                        SelectableText {
                            width: parent.width
                            text: root.summary
                            color: root.ink
                            font.family: Theme.displayFontFamily
                            font.pixelSize: Theme.textXl
                            font.weight: Theme.weightBold
                        }
                        SelectableText {
                            width: parent.width
                            text: root.when
                            color: root.ink
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.textMd
                            font.weight: Theme.weightBold
                        }
                    }

                    AbstractButton {
                        id: closeButton
                        width: 30
                        height: 30
                        Accessible.name: qsTr("Close")
                        onClicked: root.close()

                        HoverHandler {
                            cursorShape: Qt.PointingHandCursor
                        }

                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: closeButton.hovered ? Theme.tint(root.ink, 0.12) : "transparent"
                        }
                        contentItem: Item {
                            Glyph {
                                anchors.centerIn: parent
                                width: 12
                                height: 12
                                stroke: 1.8
                                name: "close"
                                color: root.ink
                            }
                        }
                    }
                }
            }

            // The user's answer, right under the header, when they were invited.
            Rectangle {
                visible: root.event.canRespond === true && !root.editing
                width: root.width
                height: answers.implicitHeight + 2 * Theme.space3
                color: Theme.surfaceAlt

                Row {
                    id: answers
                    anchors {
                        left: parent.left
                        leftMargin: Theme.space5
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: Theme.space2

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        rightPadding: Theme.space2
                        text: qsTr("Going?")
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textSm
                        font.weight: Theme.weightHeavy
                    }
                    Repeater {
                        model: [
                            {
                                "status": "accepted",
                                "label": qsTr("Yes")
                            },
                            {
                                "status": "tentative",
                                "label": qsTr("Maybe")
                            },
                            {
                                "status": "declined",
                                "label": qsTr("No")
                            }
                        ]

                        PillButton {
                            id: answer
                            required property var modelData
                            label: answer.modelData.label
                            selected: root.response === answer.modelData.status
                            hoverColor: AppTheme.answerHover
                            enabled: !eventActions.busy
                            onClicked: root.act(answer.modelData.status)
                        }
                    }
                }
            }

            Column {
                visible: !root.editing
                width: root.width
                padding: Theme.space5
                spacing: Theme.space4

                StickerButton {
                    visible: root.hasCall
                    width: parent.width - 2 * parent.padding
                    height: 40
                    accent: true
                    glyph: "video"
                    glyphStroke: Theme.fineGlyphStroke
                    text: root.callName
                    onClicked: Qt.openUrlExternally(root.joinUrl)
                }

                // A place opens in the map app chosen in Settings.
                Detail {
                    width: parent.width - 2 * parent.padding
                    label: qsTr("Where")
                    value: root.location
                    linked: true
                    onActivated: {
                        if (!Qt.openUrlExternally(eventActions.mapUrl(Settings.mapApp,
                                                                      root.location)))
                            Qt.openUrlExternally(eventActions.mapUrl("osm", root.location))
                    }
                }
                Detail {
                    width: parent.width - 2 * parent.padding
                    label: qsTr("Calendar")
                    value: root.calendarName
                }
                Guests {
                    width: parent.width - 2 * parent.padding
                    guests: root.event.guests || []
                    ownResponse: root.response
                }
                Detail {
                    width: parent.width - 2 * parent.padding
                    label: qsTr("Notes")
                    value: root.description
                }

                // For debugging, with developer mode on: the event's ids and all of it as JSON.
                Column {
                    visible: Settings.developerMode
                    width: parent.width - 2 * parent.padding
                    spacing: Theme.space2

                    IdRow {
                        width: parent.width
                        label: qsTr("Event")
                        value: root.event.eventId || ""
                    }
                    IdRow {
                        width: parent.width
                        label: qsTr("Series")
                        value: root.event.seriesId || ""
                    }
                    IdRow {
                        width: parent.width
                        label: qsTr("Calendar")
                        value: root.event.calendarId || ""
                    }
                    IdRow {
                        width: parent.width
                        label: qsTr("UID")
                        value: root.event.uid || ""
                    }
                    StickerButton {
                        text: qsTr("Copy as JSON")
                        onClicked: Support.copyText(JSON.stringify(root.event, null, 2))
                    }
                }

                // Which occurrences a repeating event's answer or deletion is for.
                Column {
                    visible: root.pending !== ""
                    width: parent.width - 2 * parent.padding
                    spacing: Theme.space2

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: root.pending === "delete" ? qsTr(
                                                              "Delete this event, or every one in the series?") :
                                                          qsTr("Answer for this event, or every one in the series?")
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textSm
                        font.weight: Theme.weightBold
                    }
                    Flow {
                        width: parent.width
                        spacing: Theme.space2

                        // Red when the choice deletes, since it is the confirming click.
                        StickerButton {
                            destructive: root.pending === "delete"
                            armed: destructive
                            text: qsTr("This event")
                            onClicked: root.perform(root.pending, false)
                        }
                        StickerButton {
                            destructive: root.pending === "delete"
                            armed: destructive
                            text: qsTr("All events")
                            onClicked: root.perform(root.pending, true)
                        }
                        StickerButton {
                            text: qsTr("Cancel")
                            onClicked: root.pending = ""
                        }
                    }
                }

                Flow {
                    width: parent.width - 2 * parent.padding
                    spacing: Theme.space2

                    StickerButton {
                        visible: root.event.canEdit === true
                        text: qsTr("Edit")
                        onClicked: {
                            editor.load(root.event)
                            root.editing = true
                        }
                    }
                    StickerButton {
                        text: qsTr("Duplicate")
                        tip: root.tip(qsTr("Duplicate this event"), "duplicate")
                        enabled: !eventActions.busy
                        onClicked: root.duplicate()
                    }
                    StickerButton {
                        visible: (root.event.attendees || []).length > 0
                        text: qsTr("Email guests")
                        onClicked: Qt.openUrlExternally(eventActions.mailGuests(root.event))
                    }
                    // The event's page on Google Calendar or Outlook on the web.
                    StickerButton {
                        readonly property string site: eventActions.webSite(root.webUrl)

                        visible: site !== ""
                        text: site === "google" ? qsTr("Open in Google Calendar") : qsTr(
                                                      "Open in Outlook")
                        onClicked: Qt.openUrlExternally(root.webUrl)
                    }
                    StickerButton {
                        text: qsTr("Save as .ics")
                        onClicked: {
                            saveDialog.selectedFile = Exporter.suggestedFile(root.summary)
                            saveDialog.open()
                        }
                    }
                    // A one-off event takes a second click to delete; a repeating
                    // one asks which occurrences instead.
                    DangerButton {
                        id: deleteButton
                        visible: root.event.canEdit === true
                        enabled: !eventActions.busy
                        label: qsTr("Delete")
                        armedLabel: qsTr("Click again to delete")
                        confirms: !root.repeats
                        onConfirmed: root.repeats ? root.act("delete") : root.perform("delete",
                                                                                      false)
                    }
                }

                Text {
                    visible: eventActions.error !== "" && eventActions.errorEventId
                             === root.event.eventId
                    width: parent.width - 2 * parent.padding
                    text: eventActions.error
                    wrapMode: Text.Wrap
                    color: Theme.danger
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textSm
                }
            }
        }
    }

    /// Who is invited and how each answered, organizer first. Long lists show
    /// the first few until asked for the rest.
    component Guests: Row {
        id: list

        property var guests: []
        /// The user's own answer as just given, which the list may not have yet.
        property string ownResponse
        property bool expanded: false
        readonly property int shownCount: expanded ? guests.length : Math.min(guests.length, 6)

        function answerOf(guest) {
            return guest.self && ownResponse !== "" ? ownResponse : guest.response
        }
        function answerLabel(answer) {
            switch (answer) {
            case "accepted":
                return qsTr("going")
            case "tentative":
                return qsTr("maybe")
            case "declined":
                return qsTr("not going")
            default:
                return qsTr("no answer yet")
            }
        }
        function count(response) {
            return guests.filter(g => answerOf(g) === response).length
        }

        visible: guests.length > 0
        spacing: Theme.space4
        onGuestsChanged: expanded = false

        Text {
            width: 64
            text: qsTr("Guests")
            color: Theme.textFaint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textSm
            font.weight: Theme.weightHeavy
        }
        Column {
            width: list.width - 64 - list.spacing
            spacing: Theme.space2

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: {
                    const parts = [list.guests.length === 1 ? qsTr("1 guest") : qsTr("%1 guests").arg(
                                                                  list.guests.length)]
                    const yes = list.count("accepted"), maybe = list.count("tentative")
                    const no = list.count("declined"), waiting = list.count("needsAction")
                    if (yes)
                        parts.push(qsTr("%1 yes").arg(yes))
                    if (maybe)
                        parts.push(qsTr("%1 maybe").arg(maybe))
                    if (no)
                        parts.push(qsTr("%1 no").arg(no))
                    if (waiting)
                        parts.push(qsTr("%1 waiting").arg(waiting))
                    return parts.join(", ")
                }
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textSm
                font.weight: Theme.weightBold
            }

            Repeater {
                model: list.guests.slice(0, list.shownCount)

                Row {
                    id: guestRow

                    required property var modelData
                    readonly property string answer: list.answerOf(modelData)

                    width: parent.width
                    spacing: Theme.space2

                    AnswerMark {
                        anchors.verticalCenter: parent.verticalCenter
                        answer: guestRow.answer
                    }
                    SelectableText {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - Theme.textBase - parent.spacing
                        text: {
                            let name = guestRow.modelData.name
                            if (guestRow.modelData.self)
                                name = qsTr("%1 (you)").arg(name)
                            if (guestRow.modelData.organizer)
                                return qsTr("%1, organizer").arg(name)
                            return guestRow.modelData.optional ? qsTr("%1, optional").arg(name) :
                                                                 name
                        }
                        color: guestRow.answer === "declined" ? Theme.textFaint : Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textMd
                        font.weight: Theme.weightStrong
                        font.strikeout: guestRow.answer === "declined"
                        Accessible.name: qsTr("%1: %2").arg(text).arg(list.answerLabel(
                                                                          guestRow.answer))
                    }
                }
            }

            Text {
                visible: list.guests.length > list.shownCount
                text: qsTr("Show all %1").arg(list.guests.length)
                color: Theme.accent
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textSm
                font.weight: Theme.weightHeavy

                TapHandler {
                    onTapped: list.expanded = true
                }
                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
            }
        }
    }

    /// A guest's answer as a small sign: a tick for yes, a cross for no, a
    /// question mark for maybe, and an empty ring while they have not answered.
    component AnswerMark: Item {
        id: mark

        property string answer

        width: Theme.textBase
        height: Theme.textBase

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: mark.answer === "accepted" ? Theme.accent : "transparent"
            border.width: mark.answer === "accepted" ? 0 : AppTheme.markRing
            border.color: mark.answer === "declined" ? Theme.textFaint : Theme.textMuted
        }
        Glyph {
            anchors.centerIn: parent
            visible: mark.answer === "accepted" || mark.answer === "declined"
            width: parent.width - 6
            height: width
            stroke: Theme.smallGlyphStroke
            name: mark.answer === "accepted" ? "check" : "close"
            color: mark.answer === "accepted" ? Theme.accentText : Theme.textFaint
        }
        // Maybe: half filled, between yes and waiting.
        Item {
            visible: mark.answer === "tentative"
            width: parent.width / 2
            height: parent.height
            clip: true

            Rectangle {
                width: mark.width
                height: mark.height
                radius: width / 2
                color: Theme.textMuted
            }
        }
    }

    /// An id, small and monospaced, with a button to copy it.
    component IdRow: Row {
        id: idRow

        property string label
        property string value

        visible: value !== ""
        spacing: Theme.space4

        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: 64
            text: idRow.label
            color: Theme.textFaint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textSm
            font.weight: Theme.weightHeavy
        }
        SelectableText {
            anchors.verticalCenter: parent.verticalCenter
            width: idRow.width - 64 - copy.width - 2 * idRow.spacing
            text: idRow.value
            wrapMode: TextEdit.WrapAnywhere
            color: Theme.textMuted
            font.family: Theme.monoFontFamily
            font.pixelSize: Theme.textXs
        }
        PillButton {
            id: copy
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Copy")
            Accessible.name: qsTr("Copy the %1 id").arg(idRow.label)
            onClicked: Support.copyText(idRow.value)
        }
    }

    component Detail: Row {
        id: detail

        property string label
        property string value
        /// The value opens something when clicked.
        property bool linked: false

        signal activated

        visible: value !== ""
        spacing: Theme.space4

        Text {
            width: 64
            text: detail.label
            color: Theme.textFaint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textSm
            font.weight: Theme.weightHeavy
        }
        // All of it, however long: the card scrolls instead.
        SelectableText {
            id: valueText
            width: detail.width - 64 - detail.spacing
            text: detail.value
            color: detail.linked ? Theme.accent : Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textMd
            font.weight: Theme.weightStrong
            font.underline: detail.linked && link.hovered
            Accessible.role: detail.linked ? Accessible.Link : Accessible.StaticText
            Accessible.name: detail.value

            HoverHandler {
                id: link
                enabled: detail.linked
                cursorShape: Qt.PointingHandCursor
            }
            // A double click selects a word instead, so the link opens only once the clicks turn
            // out to be a single one that selected nothing.
            TapHandler {
                id: linkTap
                enabled: detail.linked
                onTapped: linkTap.tapCount === 1 ? opening.restart() : opening.stop()
            }
            Timer {
                id: opening
                interval: Application.styleHints.mouseDoubleClickInterval
                onTriggered: {
                    if (valueText.selectedText === "")
                        detail.activated()
                }
            }
        }
    }

    // A repeating event goes as its whole series.
    FileDialog {
        id: saveDialog
        title: qsTr("Save the event")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "ics"
        nameFilters: [qsTr("Calendar files (*.ics)")]
        onAccepted: Exporter.save(root.event.calendarId, root.event.seriesId || root.event.uid,
                                  selectedFile)
    }
}
