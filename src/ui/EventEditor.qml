pragma ComponentBehavior: Bound
import Callie.Ui
import QtQuick
import QtQuick.Controls

/// The event card turned into a form: title, day and times, all day, repeat,
/// place, video call, guests and notes, with the time zone under More options.
/// Only what changes is saved; a repeating event asks which occurrences.
Column {
    id: root

    /// The event as EventModel::eventAt gives it.
    property var event: ({})
    required property EventActions actions

    /// Leaves the form, after saving or not.
    signal finished(bool saved)

    // The form's state, loaded from the event by load().
    property string zone
    property string title
    property string place
    property string notes
    property bool allDay
    property date startDay
    property int startMinutes
    property date endDay
    property int endMinutes
    property string repeat: "none"
    /// With repeat "custom": the rule as the custom form holds it, empty when the
    /// form cannot say it, and the rule's lines as they stand.
    property var custom: ({})
    property var customLines: []
    /// The start the custom rule's weekdays were last moved to.
    property date customDay
    /// The custom rule was changed here, rather than only read.
    property bool customTouched: false
    /// The rule's lines were typed in developer mode, so they are saved as typed.
    property bool customTyped: false
    readonly property bool customReadable: Object.keys(custom).length > 0
    property var guests: []
    /// The guests who need not come.
    property var optionalGuests: []
    property bool videoCall
    /// Minutes before the start to remind, when `remindersDefault` is off.
    property var reminders: []
    /// The calendar's own reminders, or Callie's default where it has none.
    property bool remindersDefault: true
    /// The reminders the Add menu offers, in minutes.
    readonly property var reminderChoices: [0, 5, 10, 15, 30, 60, 120, 1440, 2880, 10080]
    readonly property int reminderLimit: actions ? actions.reminderLimit(calendar) : 0
    /// The calendar the event is to be in; another one moves it, whole series and all.
    property string calendar
    /// The calendars it can move to, read whenever an event is opened.
    property var calendarChoices: []
    /// The event had a call when opened: its calendar's own, or, with Zoom chosen, a Zoom link
    /// in Where.
    property bool hadCall
    /// The switch makes Zoom meetings rather than the calendar's own.
    readonly property bool zoomCalls: Settings.videoCallService === "zoom"
                                      && Settings.zoomAccounts.length > 0
    property bool moreOptions: false
    /// Waiting to ask which occurrences a repeating event's change is for.
    property bool asking: false
    /// Asks which occurrences a change is for; a detached one changes alone.
    readonly property bool repeating: (event.seriesId || "") !== "" && !event.detached
    /// The widest label of the repeat rows, so their controls line up.
    readonly property real labelWidth: Math.ceil(Math.max(repeatsMetrics.advanceWidth,
                                                          everyMetrics.advanceWidth,
                                                          onMetrics.advanceWidth,
                                                          endsMetrics.advanceWidth))

    // A custom rule follows the start, weekdays and day of the month alike, so
    // the form shows what is saved.
    onStartDayChanged: {
        const shift = root.actions.daysBetween(customDay, startDay)
        customDay = startDay
        if (shift === 0 || customTyped || !customReadable)
            return
        custom = root.actions.shiftCustom(custom, shift)
        customLines = customRule()
    }

    function load(e) {
        event = e
        // Before the start changes, so the last event's rule does not move with it.
        custom = {}
        zone = e.zone || Settings.timeZoneId
        title = e.summary || ""
        place = e.location || ""
        notes = e.description || ""
        allDay = e.allDay === true
        startDay = root.actions.dayOf(e.start, zone)
        startMinutes = root.actions.minutesOf(e.start, zone)
        // An all-day event ends at the start of the day after its last.
        const last = allDay ? new Date(e.end.getTime() - 1) : e.end
        endDay = root.actions.dayOf(last, zone)
        endMinutes = root.actions.minutesOf(e.end, zone)
        repeat = root.actions.repeatChoice(e.recurrence || [], startDay)
        customLines = repeat === "custom" ? (e.recurrence || []) : []
        custom = repeat === "custom" ? root.actions.customRepeat(customLines, startDay, zone) : {}
        customDay = startDay
        customTouched = false
        customTyped = false
        guests = (e.attendees || []).slice()
        optionalGuests = optionalOf(e.guests)
        calendar = e.calendarId || ""
        calendarChoices = root.actions.calendarChoices()
        // A Zoom link in Where is the event's call only while the switch makes Zoom meetings.
        const zoomInWhere = zoomCalls && root.actions.hasZoomMeeting(e.location || "")
        hadCall = (e.conferenceUrl || "").toString() !== "" || zoomInWhere
        videoCall = hadCall
        remindersDefault = e.remindersKnown !== true
        reminders = remindersDefault ? [] : (e.reminders || []).slice()
        moreOptions = false
        asking = false
        root.actions.clearError()
    }

    /// What the video call switch makes, by name.
    function callLabel() {
        // With more than one Zoom account, which one makes it, as the calendar decides.
        if (zoomCalls && Settings.zoomAccounts.length > 1)
            return qsTr("Add a Zoom meeting (%1)").arg(actions.zoomAccountFor(calendar))
        if (zoomCalls)
            return qsTr("Add a Zoom meeting")
        const service = actions.callServiceFor(event.calendarId || "")
        if (service === "meet")
            return qsTr("Add a Google Meet")
        if (service === "teams")
            return qsTr("Add a Teams meeting")
        return qsTr("Add a video call")
    }

    /// The addresses of the guests in `list` who need not come.
    function optionalOf(list) {
        return (list || []).filter(g => g.optional && !g.self).map(g => g.email)
    }

    function toggleOptional(email) {
        optionalGuests = optionalGuests.indexOf(email) >= 0 ? optionalGuests.filter(g => g !== email) :
                                                              optionalGuests.concat([email])
    }

    /// Only the fields that differ from the event, for the occurrences `scope`
    /// names: "this" or "all".
    function changes(scope) {
        const c = {}
        if (title.trim() !== (event.summary || ""))
            c.summary = title
        if (place.trim() !== (event.location || ""))
            c.location = place
        if (notes !== (event.description || ""))
            c.description = notes
        const start = allDay ? root.actions.at(startDay, 0, zone) : root.actions.at(startDay,
                                                                                    startMinutes,
                                                                                    zone)
        const end = allDay ? root.actions.at(endDay, 24 * 60, zone) : root.actions.at(endDay,
                                                                                      endMinutes,
                                                                                      zone)
        if (allDay !== (event.allDay === true) || start.getTime() !== event.start.getTime() || end.getTime(
                    ) !== event.end.getTime() || zone !== (event.zone || Settings.timeZoneId)) {
            c.start = start
            c.end = end
            c.allDay = allDay
            c.zone = zone
        }
        const day = root.actions.dayOf(event.start, zone)
        const was = root.actions.repeatChoice(event.recurrence || [], day)
        // A rule names its day, so moving the series to another day rewrites it.
        const moved = scope !== "this" && root.actions.daysBetween(day, startDay) !== 0
        const rule = root.actions.repeatRule(repeat, startDay)
        const same = JSON.stringify(rule) === JSON.stringify(event.recurrence || [])
        if (repeat !== "custom" && (repeat !== was || moved) && !same)
            c.recurrence = rule
        // A custom rule goes only when changed here, or moved with its series,
        // so one Google wrote its own way is not rewritten for nothing.
        if (repeat === "custom" && (customTouched || moved)) {
            const lines = customReadable && !customTyped ? customRule() : customLines
            if (JSON.stringify(lines) !== JSON.stringify(event.recurrence || []))
                c.recurrence = lines
        }
        if (JSON.stringify(guests) !== JSON.stringify(event.attendees || []))
            c.guests = guests
        // Only those still invited, in a fixed order, so a removed guest is no change of its own.
        const optional = optionalGuests.filter(g => guests.indexOf(g) >= 0).sort()
        if (JSON.stringify(optional) !== JSON.stringify(optionalOf(event.guests).sort()))
            c.optionalGuests = optional
        if (videoCall !== hadCall)
            c.videoCall = videoCall
        const hadDefault = event.remindersKnown !== true
        if (remindersDefault && !hadDefault)
            c.calendarReminders = true
        else if (!remindersDefault && (hadDefault || JSON.stringify(reminders) !== JSON.stringify(
                                           event.reminders || [])))
            c.reminders = reminders
        if (calendar !== (event.calendarId || ""))
            c.calendarId = calendar
        return c
    }

    /// A new start time, with the end keeping its distance on the clock, into
    /// the next day if it has to.
    function moveStart(minutes) {
        const day = 24 * 60
        const length = Math.max(AppTheme.snapMinutes, root.actions.daysBetween(startDay, endDay) * day
                                + endMinutes - startMinutes)
        const end = minutes + length
        startMinutes = minutes
        endDay = root.actions.addDays(startDay, Math.floor(end / day))
        endMinutes = end % day
    }

    /// The end comes after the start.
    function valid() {
        const days = root.actions.daysBetween(startDay, endDay)
        return days > 0 || (days === 0 && (allDay || endMinutes > startMinutes))
    }

    function save() {
        if (title.trim() === "" || !valid())
            return
        // A repeating event saves through saveFor(), once asked which occurrences, unless
        // all that changes is its calendar, which takes the whole series.
        const keys = Object.keys(changes("all"))
        if (repeating && keys.length === 1 && keys[0] === "calendarId") {
            saveFor("all")
            return
        }
        if (repeating) {
            asking = true
            return
        }
        actions.update(event, changes("this"), "this")
    }

    function saveFor(scope) {
        asking = false
        actions.update(event, changes(scope), scope)
    }

    /// The rule the repeat button describes.
    function repeatLines() {
        return repeat === "custom" ? customLines : root.actions.repeatRule(repeat, startDay)
    }

    /// Opens the custom form, starting from the repeat chosen so far.
    function startCustom() {
        if (repeat !== "custom") {
            const lines = repeat === "none" ? ["RRULE:FREQ=WEEKLY"] : root.actions.repeatRule(repeat,
                                                                                              startDay)

            custom = root.actions.customRepeat(lines, startDay, zone)
            repeat = "custom"
            setCustom({})
        }
    }

    /// The lines kept beside a rule written from the form, such as deleted
    /// days: those of the rule as it stands, typed ones included.
    function customPrevious() {
        return customLines.length > 0 ? customLines : (event.recurrence || [])
    }

    /// The custom form's rule for the start as it stands.
    function customRule() {
        return root.actions.customRule(custom, startDay, allDay, zone, customPrevious())
    }

    /// Changes some of the custom rule, and the lines that follow from it.
    function setCustom(changed) {
        custom = Object.assign({}, custom, changed)
        customLines = customRule()
        customTouched = true
        customTyped = false
    }

    function addGuest(text) {
        const address = text.trim()
        if (address === "" || guests.indexOf(address) >= 0)
            return
        guests = guests.concat([address])
    }

    Connections {
        target: root.actions
        function onUpdated(eventId) {
            if (eventId === root.event.eventId)
                root.finished(true)
        }
    }

    spacing: Theme.space3

    Field {
        width: parent.width
        text: root.title
        placeholderText: qsTr("Title")
        font.pixelSize: Theme.textLg
        font.weight: Theme.weightBold
        Accessible.name: qsTr("Title")
        onTextEdited: root.title = text
        onAccepted: root.save()
    }

    // When: the day, then the times or the last day.
    Flow {
        width: parent.width
        spacing: Theme.space2

        DatePicker {

            firstDay: Settings.firstDayOfWeek

            today: Settings.times.date(Clock.now)
            day: root.startDay
            onPicked: day => {
                // The end keeps its distance from the start.
                const shift = root.actions.daysBetween(root.startDay, day)
                root.startDay = day
                root.endDay = root.actions.addDays(root.endDay, shift)
            }
        }
        TimePicker {
            visible: !root.allDay
            minutes: root.startMinutes
            onPicked: minutes => root.moveStart(minutes)
        }
        Text {
            height: Theme.listRowHeight + Theme.space2
            verticalAlignment: Text.AlignVCenter
            text: qsTr("to")
            color: Theme.textMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textMd
        }
        TimePicker {
            visible: !root.allDay
            minutes: root.endMinutes
            from: root.startDay.getTime() === root.endDay.getTime() ? root.startMinutes + AppTheme.snapMinutes :
                                                                      0
            showLength: root.startDay.getTime() === root.endDay.getTime()
            since: root.startMinutes
            onPicked: minutes => root.endMinutes = minutes
        }
        DatePicker {
            firstDay: Settings.firstDayOfWeek
            today: Settings.times.date(Clock.now)
            visible: root.allDay || root.endDay.getTime() !== root.startDay.getTime()
            day: root.endDay
            onPicked: day => root.endDay = day < root.startDay ? root.startDay : day
        }
    }

    Toggle {
        width: parent.width
        text: qsTr("All day")
        checked: root.allDay
        onToggled: {
            root.allDay = checked
            // An all-day event's times are both midnight; give it an hour.
            if (!checked && !root.valid()) {
                root.startMinutes = 9 * 60
                root.endMinutes = 10 * 60
            }
        }
    }

    // Repeat, from the choices for the start day.
    // Google keeps one repeat rule per series, so a detached occurrence has none to change.
    FormRow {
        visible: !root.event.detached
        width: parent.width
        label: qsTr("Repeats")
        labelWidth: root.labelWidth

        StickerButton {
            text: root.actions.describeRepeat(root.repeatLines(), root.startDay, root.zone)
            onClicked: repeatMenu.open()

            MenuCard {
                id: repeatMenu
                y: parent.height + Theme.space1
                minimumWidth: 240

                Repeater {
                    model: root.actions.repeatChoices(root.startDay)

                    MenuEntry {
                        required property var modelData
                        text: modelData.label
                        onTriggered: root.repeat = modelData.id
                    }
                }
                MenuEntry {
                    text: qsTr("Custom...")
                    onTriggered: root.startCustom()
                }
            }
        }
    }

    CustomRepeat {
        visible: root.repeat === "custom" && !root.event.detached
        width: parent.width
        editor: root
    }

    Field {
        id: placeField

        property int highlighted: 0
        /// A suggestion was picked with the arrows, so Enter takes it.
        property bool picking: false
        readonly property var picked: picking ? Places.results[highlighted] : undefined

        function take(label) {
            root.place = label
            Places.clear()
        }

        width: parent.width
        text: root.place
        placeholderText: qsTr("Where")
        Accessible.name: qsTr("Where")
        onTextEdited: {
            root.place = text
            Places.search(text)
            highlighted = 0
            picking = false
        }
        onActiveFocusChanged: {
            if (!activeFocus)
                Places.clear()
        }
        Component.onDestruction: Places.clear()
        Keys.onDownPressed: event => {
            event.accepted = Places.results.length > 0
            if (!event.accepted)
                return
            highlighted = Math.min(Places.results.length - 1, highlighted + 1)
            picking = true
        }
        Keys.onUpPressed: event => {
            event.accepted = Places.results.length > 0
            if (!event.accepted)
                return
            highlighted = Math.max(0, highlighted - 1)
            picking = true
        }
        Keys.onReturnPressed: event => {
            event.accepted = !!picked
            if (picked)
                take(picked.label)
        }
        Keys.onTabPressed: event => {
            event.accepted = !!picked
            if (picked)
                take(picked.label)
        }
        Keys.onEscapePressed: event => {
            // The card shows while searching too, and Escape closes it before the editor.
            event.accepted = Places.results.length > 0 || Places.searching
            Places.clear()
        }

        // Places matching what is typed: the user's own first, then OpenStreetMap's.
        SuggestionPopup {
            wanted: placeField.activeFocus
            items: Places.results.map(r => ({
                "text": r.label,
                "strong": r.past
            }))
            highlighted: placeField.picking ? placeField.highlighted : -1
            busy: Places.searching
            busyText: qsTr("Searching OpenStreetMap...")
            // OpenStreetMap's data asks to be credited where it is shown.
            footer: Places.results.some(r => !r.past) ? qsTr("Places from OpenStreetMap") : ""
            onPicked: index => placeField.take(Places.results[index].label)
        }
    }

    Toggle {
        id: callToggle

        // Says what it makes: a Zoom meeting, or a new one on the calendar's own service.
        visible: root.zoomCalls || root.actions.canAddCall(root.event.calendarId || "")
        width: parent.width
        text: root.callLabel()
        checked: root.videoCall
        onToggled: root.videoCall = checked
    }

    Text {
        // A call link typed in Where is a call of its own, and Join opens it.
        visible: callToggle.visible && callToggle.checked && root.actions.hasCallLink(
                     placeField.text) && (root.event.conferenceUrl || "").toString() === ""
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr(
                  "Where already has a call link. This makes a separate meeting, and Join opens the link in Where.")
        color: Theme.textMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textSm
    }

    // Guests as chips, each with a way to take them off, then a box to add more.
    Flow {
        visible: root.guests.length > 0
        width: parent.width
        spacing: Theme.space2

        Repeater {
            model: root.guests

            Rectangle {
                id: chip
                required property string modelData
                readonly property bool optional: root.optionalGuests.indexOf(modelData) >= 0
                width: chipRow.implicitWidth + 2 * Theme.space3
                height: Theme.listRowHeight
                radius: height / 2
                color: Theme.surfaceAlt

                Row {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: Theme.space2

                    // The address marks the guest optional or required again.
                    AbstractButton {
                        id: need
                        anchors.verticalCenter: parent.verticalCenter
                        implicitWidth: needRow.implicitWidth
                        implicitHeight: needRow.implicitHeight
                        Accessible.name: chip.optional ? qsTr("%1, optional").arg(chip.modelData) :
                                                         chip.modelData
                        onClicked: root.toggleOptional(chip.modelData)

                        HoverHandler {
                            id: needHover
                            cursorShape: Qt.PointingHandCursor
                        }
                        Loader {
                            active: needHover.hovered
                            sourceComponent: Tip {
                                parent: need
                                text: chip.optional ? qsTr("Make required") : qsTr("Make optional")
                                delay: Theme.durSlow * 2
                                closePolicy: Popup.NoAutoClose
                            }
                        }
                        contentItem: Row {
                            id: needRow
                            spacing: Theme.space2

                            Text {
                                text: chip.modelData
                                textFormat: Text.PlainText
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.textSm
                                font.weight: Theme.weightStrong
                            }
                            Text {
                                visible: chip.optional
                                text: qsTr("optional")
                                color: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.textSm
                            }
                        }
                    }
                    AbstractButton {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Theme.smallGlyphSize + Theme.space1
                        height: width
                        Accessible.name: qsTr("Remove %1").arg(chip.modelData)
                        onClicked: {
                            root.guests = root.guests.filter(g => g !== chip.modelData)
                            root.optionalGuests = root.optionalGuests.filter(g => g
                                                                                  !== chip.modelData)
                        }

                        HoverHandler {
                            cursorShape: Qt.PointingHandCursor
                        }
                        contentItem: Glyph {
                            name: "close"
                            stroke: Theme.smallGlyphStroke
                            color: Theme.textMuted
                        }
                    }
                }
            }
        }
    }
    Field {
        id: guestField

        /// People matching what is typed, as Contacts.suggest gives them.
        property var suggestions: []
        property int highlighted: 0
        /// A suggestion was picked with the arrows, so Enter takes it over a typed address.
        property bool picking: false

        function take(email) {
            root.addGuest(email)
            text = ""
            suggestions = []
        }
        // A typed address goes in as typed unless a suggestion was picked.
        function accept() {
            const typed = text.trim()
            if (suggestions.length > 0 && (picking || typed.indexOf("@") < 0))
                take(suggestions[highlighted].email)
            else
                // A name that matches no one stays to be corrected, rather than
                // going in as an address.
                if (typed.indexOf("@") > 0)
                    take(typed)
        }

        width: parent.width
        placeholderText: qsTr("Add guests by name or email")
        Accessible.name: qsTr("Add a guest")
        onTextEdited: {
            suggestions = Contacts.suggest(text, root.guests)
            highlighted = 0
            picking = false
        }
        onAccepted: accept()
        Keys.onDownPressed: {
            highlighted = Math.min(suggestions.length - 1, highlighted + 1)
            picking = true
        }
        Keys.onUpPressed: {
            highlighted = Math.max(0, highlighted - 1)
            picking = true
        }
        Keys.onTabPressed: event => {
            event.accepted = suggestions.length > 0
            if (event.accepted)
                take(suggestions[highlighted].email)
        }
        Keys.onEscapePressed: event => {
            event.accepted = suggestions.length > 0
            suggestions = []
        }

        // The people matching, best first.
        SuggestionPopup {
            wanted: guestField.activeFocus
            items: guestField.suggestions.map(p => ({
                "text": p.name || p.email,
                "detail": p.name ? p.email : "",
                "strong": !!p.name
            }))
            highlighted: guestField.highlighted
            onPicked: index => guestField.take(guestField.suggestions[index].email)
        }
    }

    Text {
        visible: root.guests.length > 0 && text !== ""
        width: parent.width
        wrapMode: Text.Wrap
        text: root.actions.noInvites(root.event.calendarId || "")
        color: Theme.textMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textSm
    }

    TextArea {
        width: parent.width
        text: root.notes
        placeholderText: qsTr("Notes")
        placeholderTextColor: Theme.textFaint
        wrapMode: TextArea.Wrap
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textMd
        leftPadding: Theme.space4
        rightPadding: Theme.space4
        topPadding: Theme.space3
        bottomPadding: Theme.space3
        Accessible.name: qsTr("Notes")
        onTextChanged: root.notes = text

        background: Rectangle {
            radius: Theme.radiusLg
            color: Theme.surfaceAlt
            border.width: parent.activeFocus ? 2 : 1
            border.color: parent.activeFocus ? Theme.accent : Theme.border
        }
    }

    Text {
        text: root.moreOptions ? qsTr("Fewer options") : qsTr("More options")
        color: Theme.accent
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textSm
        font.weight: Theme.weightHeavy

        TapHandler {
            onTapped: root.moreOptions = !root.moreOptions
        }
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
    }
    Row {
        visible: root.moreOptions
        spacing: Theme.space3

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Time zone")
            color: Theme.textFaint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textSm
            font.weight: Theme.weightHeavy
        }
        ZonePicker {
            zoneId: root.zone
            onPicked: id => root.zone = id
        }
    }
    // The calendar's own reminders, or those set here, each taken off with a click.
    Column {
        visible: root.moreOptions
        width: parent.width
        spacing: Theme.space2

        Row {
            spacing: Theme.space3

            Text {
                id: remindersLabel
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Reminders")
                color: Theme.textFaint
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textSm
                font.weight: Theme.weightHeavy
            }
            PillButton {
                objectName: "defaultReminders"
                anchors.verticalCenter: parent.verticalCenter
                label: qsTr("Default")
                tip: qsTr("The calendar's own reminders, or Callie's where it has none")
                selected: root.remindersDefault
                onClicked: {
                    root.remindersDefault = true
                    root.reminders = []
                }
            }
            Dropdown {
                objectName: "addReminder"
                // Only as many as the calendar keeps, where it has a limit.
                visible: root.reminderLimit <= 0 || root.remindersDefault || root.reminders.length
                         < root.reminderLimit
                minimumWidth: 0
                maximumWidth: root.width - remindersLabel.width - 2 * parent.spacing - 120
                model: [
                    {
                        "id": -1,
                        "name": qsTr("Add a reminder")
                    }
                ].concat(root.reminderChoices.filter(m => root.reminders.indexOf(m) < 0).map(m => ({
                    "id": m,
                    "name": root.actions.reminderLabel(m)
                })))
                currentValue: -1
                Accessible.name: qsTr("Add a reminder")
                onActivated: value => {
                    if (value < 0)
                        return
                    root.remindersDefault = false
                    root.reminders = root.reminders.concat([value]).sort((a, b) => a - b)
                }
            }
        }
        Flow {
            visible: !root.remindersDefault
            width: parent.width
            spacing: Theme.space2

            Text {
                visible: root.reminders.length === 0
                text: qsTr("None")
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textSm
            }
            Repeater {
                model: root.reminders

                StickerButton {
                    required property int modelData
                    text: root.actions.reminderLabel(modelData)
                    glyph: "close"
                    tip: qsTr("Take this reminder off")
                    onClicked: root.reminders = root.reminders.filter(m => m !== modelData)
                }
            }
        }
        Text {
            // Moved to a calendar that keeps fewer.
            visible: !root.remindersDefault && root.reminderLimit > 0 && root.reminders.length
                     > root.reminderLimit
            width: parent.width
            wrapMode: Text.Wrap
            text: root.reminderLimit === 1 ? qsTr("This calendar keeps only the first.") : qsTr(
                                                 "This calendar keeps only the first %1.").arg(
                                                 root.reminderLimit)
            color: Theme.textMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textSm
        }
    }
    Row {
        visible: root.moreOptions && root.calendarChoices.length > 1
        spacing: Theme.space3

        Text {
            id: calendarLabel
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Calendar")
            color: Theme.textFaint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textSm
            font.weight: Theme.weightHeavy
        }
        Dropdown {
            objectName: "calendarChoice"
            model: root.calendarChoices
            currentValue: root.calendar
            maximumWidth: root.width - calendarLabel.width - parent.spacing
            Accessible.name: qsTr("Calendar")
            onActivated: value => root.calendar = value
        }
    }

    Text {
        visible: root.actions.error !== "" && root.actions.errorEventId === root.event.eventId
        width: parent.width
        wrapMode: Text.Wrap
        text: root.actions.error
        color: Theme.danger
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textSm
    }

    // Which occurrences of a repeating event the change is for.
    Column {
        visible: root.asking
        width: parent.width
        spacing: Theme.space2

        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("Change this event, the ones after it too, or every one in the series?")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textSm
            font.weight: Theme.weightBold
        }
        Flow {
            width: parent.width
            spacing: Theme.space2

            StickerButton {
                // A rule belongs to the series, not one occurrence.
                visible: root.asking && root.changes("this").recurrence === undefined
                text: qsTr("This event")
                onClicked: root.saveFor("this")
            }
            StickerButton {
                text: qsTr("This and following")
                onClicked: root.saveFor("following")
            }
            StickerButton {
                text: qsTr("All events")
                onClicked: root.saveFor("all")
            }
            StickerButton {
                text: qsTr("Cancel")
                onClicked: root.asking = false
            }
        }
    }

    Row {
        visible: !root.asking
        spacing: Theme.space2

        StickerButton {
            accent: true
            text: qsTr("Save")
            enabled: root.title.trim() !== "" && root.valid() && !root.actions.busy
            onClicked: root.save()
        }
        StickerButton {
            text: qsTr("Cancel")
            onClicked: root.finished(false)
        }
    }

    LabelMetrics {
        id: repeatsMetrics
        text: qsTr("Repeats")
    }
    LabelMetrics {
        id: everyMetrics
        text: qsTr("Every")
    }
    LabelMetrics {
        id: onMetrics
        text: qsTr("On")
    }
    LabelMetrics {
        id: endsMetrics
        text: qsTr("Ends")
    }

    component LabelMetrics: TextMetrics {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textSm
        font.weight: Theme.weightHeavy
    }
}
