pragma ComponentBehavior: Bound
import Callie.Ui

import QtQuick
import QtQuick.Controls
import QtQuick.Effects

ApplicationWindow {
    id: window

    width: 1280
    height: 840
    minimumWidth: 600
    readonly property var views: [
        {
            "id": "day",
            "label": qsTr("Day")
        },
        {
            "id": "week",
            "label": qsTr("Week")
        },
        {
            "id": "month",
            "label": qsTr("Month")
        },
        {
            "id": "agenda",
            "label": qsTr("Agenda")
        }
    ]
    /// How far the title bar folds, chosen by what fits since its parts' widths
    /// follow the month, the sync label and the language: 0 shows everything; 1
    /// folds the view switcher into a menu; 2 shortens the month and the New
    /// button; 3 drops the logo and year and moves Settings into the ? menu.
    property int squeeze: 0
    /// The width the title bar needed at each fold when last shown, to know when
    /// a wider one fits again.
    property var squeezeNeeds: [0, 0, 0, 0]

    /// Folds the title bar one step when its two ends would meet, and unfolds
    /// one when the wider layout last fitted the space there is now.
    function fitTitleBar() {
        const available = titleBar.width
        const needed = leading.anchors.leftMargin + leading.width + Theme.space5 + trailing.width
              + trailing.anchors.rightMargin
        const needs = squeezeNeeds.slice()
        needs[squeeze] = needed
        squeezeNeeds = needs
        if (needed > available && squeeze < 3)
            squeeze += 1
        else if (squeeze > 0 && needs[squeeze - 1] > 0 && needs[squeeze - 1] <= available)
            squeeze -= 1
    }
    /// The sidebar gives way to the calendar in a narrow window.
    readonly property bool showSidebar: width >= 880
    minimumHeight: 560
    visible: true
    title: Release.devel ? qsTr("Callie Devel") : qsTr("Callie")
    // Transparent where the rounded frame leaves its corners.
    color: frame.rounded ? "transparent" : Theme.bg
    // Callie draws its own title bar; see the title bar below and ResizeFrame.
    flags: Qt.Window | Qt.FramelessWindowHint

    /// How round the window's corners are, for overlays drawn outside the frame.
    readonly property int cornerRadius: frame.rounded ? frameMask.radius : 0

    /// Where events come from; set by main.cpp.
    required property CalendarSource source

    /// The day the views are on; each shows the range around it. Set once
    /// rather than bound to the clock, which would pull it back on every tick.
    property date focusDate
    readonly property string view: Settings.view

    /// The first day the current view shows, and how many days it shows.
    readonly property date rangeStart: Views.start(view, focusDate, Settings.firstDayOfWeek)
    readonly property int rangeDays: Views.days(view, focusDate, Settings.firstDayOfWeek)

    function today() {
        return Settings.times.date(Clock.now)
    }

    Component.onCompleted: focusDate = today()

    /// Moves a view's worth of days: a day, a week, a month or the agenda's span.
    function step(n) {
        focusDate = Views.step(view, focusDate, n)
    }

    function showDay(day) {
        focusDate = day
        Settings.view = "day"
    }

    // The event a reminder asked to see, shown once its day has loaded.
    property string revealUid
    property date revealStart

    function reveal() {
        if (revealUid === "")
            return
        const row = eventModel.rowOf(revealUid, revealStart)
        if (row < 0)
            return
        revealUid = ""
        if (weekLoader.item)
            (weekLoader.item as WeekView).showRow(row)
        else if (monthLoader.item)
            (monthLoader.item as MonthView).showRow(row)
        else if (agendaLoader.item)
            (agendaLoader.item as AgendaView).showRow(row)
    }

    /// Shows the event with this uid starting at `start`, with its details, in
    /// the view already chosen.
    function revealEvent(day, uid, start) {
        window.show()
        window.raise()
        window.requestActivate()
        window.revealUid = uid
        window.revealStart = start
        window.focusDate = day
        window.reveal()
    }

    Connections {
        target: Reminders
        function onOpenRequested(day, uid, start) {
            window.revealEvent(day, uid, start)
        }
    }

    InvitesModel {
        id: invites
        source: window.source
        now: Clock.now
        hiddenCalendars: Settings.hiddenCalendars
    }

    Connections {
        target: eventModel
        function onRevisionChanged() {
            window.reveal()
        }
    }

    EventModel {
        id: eventModel
        source: window.source
        rangeStart: window.rangeStart
        dayCount: window.rangeDays
        timeZoneId: Settings.timeZoneId
        use24Hour: Settings.use24Hour
        showDeclined: Settings.showDeclined
        hiddenCalendars: Settings.hiddenCalendars
    }

    TodayModel {
        id: todayModel
        source: window.source
        now: Clock.now
        timeZoneId: Settings.timeZoneId
        use24Hour: Settings.use24Hour
        hiddenCalendars: Settings.hiddenCalendars
    }

    MonthModel {
        id: monthModel
        month: window.focusDate
        firstDay: Settings.firstDayOfWeek
        // Only the week view is a run of seven days to mark.
        weekStart: window.view === "week" ? window.rangeStart : new Date(NaN)
        today: Settings.times.date(Clock.now)
    }

    // Everything the window shows, with its corners rounded unless it fills
    // the screen.
    Item {
        id: frame

        // The software renderer has no shader effects, so it keeps square corners.
        readonly property bool rounded: window.visibility === Window.Windowed && GraphicsInfo.api
                                        !== GraphicsInfo.Software

        anchors.fill: parent
        layer.enabled: rounded
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: frameMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.bg
        }

        // ---- Title bar, which is also the toolbar ----------------------------
        Rectangle {
            id: titleBar

            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
            }
            height: 58
            color: Theme.surface

            // Behind the controls: dragging the bar moves the window, double-clicking
            // maximizes it, as a desktop title bar would.
            DragHandler {
                target: null
                onActiveChanged: {
                    if (active)
                        window.startSystemMove()
                }
            }
            TapHandler {
                onDoubleTapped: window.visibility === Window.Maximized ? window.showNormal() :
                                                                         window.showMaximized()
            }

            Rectangle {
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
                height: 1
                color: Theme.border
            }

            onWidthChanged: Qt.callLater(window.fitTitleBar)

            Row {
                id: leading
                objectName: "leading"
                onWidthChanged: Qt.callLater(window.fitTitleBar)
                anchors {
                    left: parent.left
                    verticalCenter: parent.verticalCenter
                    leftMargin: WindowButtons.left.length > 0 ? Theme.space4 : Theme.space5
                }
                spacing: window.squeeze >= 3 ? Theme.space2 : Theme.space4

                WindowControls {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: buttons.length > 0
                    buttons: WindowButtons.left
                }

                // The sidebar, slid over the calendar, when the window is too narrow to keep it.
                StickerButton {
                    visible: !window.showSidebar
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: "menu"
                    Accessible.name: qsTr("Calendars and today")
                    tip: Accessible.name
                    onClicked: sidebarDrawer.open()
                }

                Logo {

                    image: "qrc:/callie/assets/logo.png"
                    visible: window.squeeze < 3
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -Theme.logoLift
                }

                // As wide as the longest month name in the user's language, so the
                // arrows stay put while paging.
                Item {
                    anchors.verticalCenter: parent.verticalCenter
                    width: monthNames.implicitWidth + (year.visible ? Theme.space3
                                                                      + yearWidth.advanceWidth : 0)
                    height: month.implicitHeight

                    Column {
                        id: monthNames
                        visible: false

                        // Both forms, since some languages inflect a month inside a date.
                        Repeater {
                            model: 24

                            Text {
                                required property int index
                                // Short names once the title bar is tight, as the title shows then.
                                readonly property int format: window.squeeze >= 2
                                                              ? Locale.ShortFormat :
                                                                Locale.LongFormat
                                text: index < 12 ? Qt.locale().standaloneMonthName(index, format) :
                                                   Qt.locale().monthName(index - 12, format)
                                font: month.font
                            }
                        }
                    }
                    TextMetrics {
                        id: yearWidth
                        font: year.font
                        text: "0000"
                    }

                    Text {
                        id: month
                        text: Qt.formatDate(window.view === "week" ? window.rangeStart :
                                                                     window.focusDate,
                                            window.squeeze >= 2 ? "MMM" : "MMMM")
                        color: Theme.text
                        font.family: Theme.displayFontFamily
                        font.pixelSize: Theme.textDisplay
                        font.weight: Theme.weightBold
                    }
                    Text {
                        id: year
                        visible: window.squeeze < 3
                        anchors {
                            left: month.right
                            leftMargin: Theme.space3
                            baseline: month.baseline
                        }
                        text: Qt.formatDate(window.view === "week" ? window.rangeStart :
                                                                     window.focusDate, "yyyy")
                        color: Theme.textMuted
                        font.family: Theme.displayFontFamily
                        font.pixelSize: Theme.textDisplay
                        font.weight: Theme.weightStrong
                    }
                }

                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.space2

                    StickerButton {
                        glyph: "chevron-left"
                        Accessible.name: ({
                                              "day": qsTr("Previous day"),
                                              "week": qsTr("Previous week"),
                                              "month": qsTr("Previous month"),
                                              "agenda": qsTr("Previous %n days", "",
                                                             window.rangeDays)
                                          })[window.view]
                        tip: window.tip(Accessible.name, "previous")
                        onClicked: window.step(-1)
                    }
                    StickerButton {
                        glyph: "chevron-right"
                        Accessible.name: ({
                                              "day": qsTr("Next day"),
                                              "week": qsTr("Next week"),
                                              "month": qsTr("Next month"),
                                              "agenda": qsTr("Next %n days", "", window.rangeDays)
                                          })[window.view]
                        tip: window.tip(Accessible.name, "next")
                        onClicked: window.step(1)
                    }
                }

                StickerButton {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Today")
                    tip: window.tip(qsTr("Go to today"), "today")
                    onClicked: window.focusDate = window.today()
                }

                // The one primary action in view, so it is the pink one.
                StickerButton {
                    id: newButton
                    anchors.verticalCenter: parent.verticalCenter
                    accent: true
                    glyph: "plus"
                    text: window.squeeze >= 2 ? "" : qsTr("New")
                    Accessible.name: qsTr("New event")
                    tip: window.tip(Accessible.name, "newEvent")
                    onClicked: quickAdd.open()

                    QuickAddPopup {
                        id: quickAdd
                        y: newButton.height + Theme.space3
                        source: window.source
                        onClosed: {
                            // The New button opens it below itself; a drawn time opens it beside.
                            x = 0
                            y = newButton.height + Theme.space3
                            const view = weekLoader.item as WeekView
                            if (view)
                                view.clearDraft()
                        }
                    }
                }
            }

            Row {
                id: trailing
                objectName: "trailing"
                onWidthChanged: Qt.callLater(window.fitTitleBar)
                anchors {
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                    rightMargin: Theme.space4
                }
                spacing: window.squeeze >= 3 ? Theme.space2 : Theme.space4

                // Invitations waiting for an answer, with their count.
                AbstractButton {
                    id: invitesButton
                    anchors.verticalCenter: parent.verticalCenter
                    // As tall as the sync chip beside it.
                    width: syncStatus.height
                    height: syncStatus.height
                    Accessible.name: invites.count > 0 ? qsTr("%1 invitations waiting").arg(
                                                             invites.count) : qsTr("Invitations")
                    onClicked: invitesTray.opened ? invitesTray.close() : invitesTray.open()

                    Tip {
                        parent: invitesButton
                        visible: invitesButton.hovered && !invitesTray.opened
                        text: window.tip(invitesButton.Accessible.name, "invites")
                        delay: Theme.durSlow * 2
                        closePolicy: Popup.NoAutoClose
                    }

                    HoverHandler {
                        cursorShape: Qt.PointingHandCursor
                    }

                    background: Rectangle {
                        radius: height / 2
                        color: invitesButton.hovered ? Theme.surfaceAlt : "transparent"
                        border.width: invitesButton.visualFocus ? 2 : 0
                        border.color: Theme.text
                    }
                    contentItem: Item {
                        Glyph {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            stroke: Theme.fineGlyphStroke
                            name: "bell"
                            color: invites.count > 0 ? Theme.text : Theme.textFaint
                        }
                        Rectangle {
                            visible: invites.count > 0
                            x: parent.width - width + 2
                            y: -2
                            width: Math.max(height, badgeText.implicitWidth + Theme.space2)
                            height: Theme.textXs + Theme.space1 * 2
                            radius: height / 2
                            color: Theme.accent

                            Text {
                                id: badgeText
                                anchors.centerIn: parent
                                text: invites.count > 99 ? "99+" : invites.count
                                color: Theme.accentText
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.textXs
                                font.weight: Theme.weightHeavy
                            }
                        }
                    }

                    InvitesTray {
                        id: invitesTray
                        y: invitesButton.height + Theme.space3
                        x: invitesButton.width - width
                        model: invites
                        source: window.source
                        onJumpRequested: (day, uid, start) => window.revealEvent(day, uid, start)
                    }
                }

                // Sync now; it turns while a sync runs.
                AbstractButton {
                    id: refreshButton
                    anchors.verticalCenter: parent.verticalCenter
                    visible: syncStatus.visible
                    width: syncStatus.height
                    height: syncStatus.height
                    enabled: !window.source.syncing
                    Accessible.name: qsTr("Sync now")
                    onClicked: window.source.refresh()

                    Tip {
                        parent: refreshButton
                        visible: refreshButton.hovered
                        text: window.tip(refreshButton.Accessible.name, "refresh")
                        delay: Theme.durSlow * 2
                        closePolicy: Popup.NoAutoClose
                    }

                    HoverHandler {
                        cursorShape: Qt.PointingHandCursor
                    }

                    background: Rectangle {
                        radius: height / 2
                        color: refreshButton.hovered ? Theme.tint(syncStatus.ink, 0.28) : Theme.tint(
                                                           syncStatus.ink, 0.16)
                        border.width: refreshButton.visualFocus ? 2 : 0
                        border.color: Theme.text
                    }
                    contentItem: Item {
                        Glyph {
                            id: refreshGlyph
                            anchors.centerIn: parent
                            width: 13
                            height: 13
                            stroke: Theme.fineGlyphStroke
                            name: "refresh"
                            color: syncStatus.ink

                            RotationAnimator on rotation {
                                running: window.source.syncing
                                from: 0
                                to: 360
                                duration: Theme.durSlow * 4
                                loops: Animation.Infinite
                                onRunningChanged: {
                                    if (!running)
                                        refreshGlyph.rotation = 0
                                }
                            }
                        }
                    }
                }

                // Sync status. When the bar is too narrow for the words it shrinks to
                // its icon, and below that it hides. Hovering it tells more.
                Rectangle {
                    id: syncStatus

                    readonly property bool failed: window.source.lastError !== "" &&
                                                   !window.source.syncing

                    readonly property bool known: window.source.syncing || failed || waiting > 0 ||
                                                  !isNaN(window.source.lastSynced.getTime())
                    // Pink is kept for today and actions, so a healthy sync stays neutral.
                    readonly property color ink: failed ? Theme.danger : window.source.syncing
                                                          ? Theme.textFaint : Theme.textMuted
                    readonly property int waiting: window.source.waitingChanges.length
                    readonly property string label: {
                        if (window.source.syncing)
                            return qsTr("Syncing...")
                        if (failed)
                            return qsTr("Sync failed")
                        if (waiting > 0)
                            return waiting === 1 ? qsTr("1 change to send") : qsTr(
                                                       "%1 changes to send").arg(waiting)
                        return qsTr("Updated %1").arg(Settings.times.time(window.source.lastSynced))
                    }
                    // Room between the left side and the rest of the right side.
                    readonly property real spare: titleBar.width - leading.x - leading.width
                                                  - trailingFixed.width - height - 4 * Theme.space4
                    readonly property real fullWidth: labelMetrics.advanceWidth + 2 * Theme.space4
                                                      + (check.visible ? check.width + Theme.space3 :
                                                                         0)
                    readonly property bool compact: spare < fullWidth + Theme.space4

                    /// The hover text: the status, then a line or more per account.
                    function details() {
                        const lines = [label]
                        let explained = false
                        for (const entry of window.source.syncReport) {
                            const when = isNaN(entry.lastSynced.getTime()) ? qsTr("not synced yet") :
                                                                             qsTr("synced %1").arg(
                                                                                 Settings.times.time(
                                                                                     entry.lastSynced))
                            const who = entry.provider === "microsoft" ? qsTr("%1 (Microsoft)").arg(
                                                                             entry.account) :
                                                                         entry.account
                            lines.push(qsTr("%1: %2").arg(who).arg(when))
                            if (entry.error)
                                lines.push("    " + entry.error)
                            for (const problem of entry.problems)
                                lines.push("    " + problem)
                            explained = explained || entry.error !== "" || entry.problems.length > 0
                        }
                        // The cache may not hold the reason, if writing it failed too.
                        if (failed && !explained)
                            lines.push(window.source.lastError)
                        if (waiting > 0) {
                            lines.push(qsTr("Waiting to be sent:"))
                            for (const change of window.source.waitingChanges)
                                lines.push("    " + change)
                        }
                        return lines.join("\n")
                    }

                    anchors.verticalCenter: parent.verticalCenter
                    visible: known && spare >= height + Theme.space4
                    Accessible.role: Accessible.StaticText
                    Accessible.name: failed ? label + ": " + window.source.lastError : label
                    height: 28
                    width: compact ? height : fullWidth
                    radius: height / 2
                    color: Theme.tint(ink, 0.16)

                    TextMetrics {
                        id: labelMetrics
                        font: syncText.font
                        text: syncStatus.label
                    }

                    Row {
                        anchors.centerIn: parent
                        spacing: Theme.space3

                        Glyph {
                            id: check
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !window.source.syncing && !syncStatus.failed
                            name: "check"
                            width: 12
                            height: 12
                            stroke: 1.8
                            color: syncStatus.ink
                        }
                        Text {
                            id: syncText
                            anchors.verticalCenter: parent.verticalCenter
                            // Compact keeps a mark for the states without a check.
                            visible: !syncStatus.compact || !check.visible
                            text: !syncStatus.compact ? syncStatus.label : syncStatus.failed ? "!" :
                                                                                               "..."

                            color: syncStatus.ink
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.textSm
                            font.weight: Theme.weightHeavy
                        }
                    }

                    HoverHandler {
                        id: syncHover
                    }
                    Tip {
                        visible: syncHover.hovered
                        text: syncStatus.details()
                    }
                }

                Row {
                    id: trailingFixed
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: window.squeeze >= 3 ? Theme.space2 : Theme.space4

                    Row {
                        visible: window.squeeze < 1
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.space2

                        Repeater {
                            model: window.views

                            PillButton {
                                required property var modelData
                                label: modelData.label
                                selected: window.view === modelData.id
                                tip: window.tip(qsTr("%1 view").arg(modelData.label), modelData.id
                                                + "View")
                                onClicked: Settings.view = modelData.id
                            }
                        }
                    }

                    // The views as a menu, when there is no room for all four.
                    StickerButton {
                        id: viewButton
                        visible: window.squeeze >= 1
                        anchors.verticalCenter: parent.verticalCenter
                        text: window.views.find(v => v.id === window.view).label
                        Accessible.name: qsTr("View: %1").arg(text)
                        onClicked: viewMenu.popup(viewButton, 0, viewButton.height + Theme.space3)

                        MenuCard {
                            id: viewMenu
                            minimumWidth: 160

                            Repeater {
                                model: window.views

                                MenuEntry {
                                    required property var modelData
                                    text: modelData.label
                                    onTriggered: Settings.view = modelData.id
                                }
                            }
                        }
                    }

                    StickerButton {
                        anchors.verticalCenter: parent.verticalCenter
                        glyph: "search"
                        glyphStroke: Theme.fineGlyphStroke
                        Accessible.name: qsTr("Search events")
                        tip: window.tip(Accessible.name, "search")
                        onClicked: searchPopup.open()
                    }

                    StickerButton {
                        visible: window.squeeze < 3
                        anchors.verticalCenter: parent.verticalCenter
                        glyph: "settings"
                        glyphStroke: Theme.fineGlyphStroke
                        Accessible.name: qsTr("Settings")
                        tip: window.tip(Accessible.name, "settings")
                        onClicked: settingsDialog.open()
                    }

                    // Help: debug info, logs and bug reports.
                    StickerButton {
                        id: helpButton
                        anchors.verticalCenter: parent.verticalCenter
                        text: "?"
                        Accessible.name: qsTr("Help")
                        // Not beside its own open menu, which leaves the button hovered.
                        tip: helpMenu.visible ? "" : qsTr("Help, shortcuts and about")
                        onClicked: helpMenu.popup(helpButton, 0, helpButton.height + Theme.space3)

                        Tip {
                            visible: copiedTip.running
                            text: qsTr("Debug info copied")
                        }

                        // A newer release is out; the menu says which.
                        Rectangle {
                            visible: Release.update !== ""
                            x: parent.width - width + 2
                            y: -2
                            width: 10
                            height: 10
                            radius: 5
                            color: Theme.accent
                            border.width: 2
                            border.color: Theme.bg
                        }

                        Timer {
                            id: copiedTip
                            interval: 2000
                        }

                        Connections {
                            target: Support
                            function onCopied() {
                                copiedTip.restart()
                            }
                        }

                        MenuCard {
                            id: helpMenu
                            minimumWidth: 200

                            MenuEntry {
                                text: qsTr("Update to Callie %1...").arg(Release.update)
                                visible: Release.update !== ""
                                height: visible ? implicitHeight : 0
                                onTriggered: updateDialog.open()
                            }
                            // Here when the title bar has no room for its own button.
                            MenuEntry {
                                text: qsTr("Settings")
                                visible: window.squeeze >= 3
                                height: visible ? implicitHeight : 0
                                onTriggered: settingsDialog.open()
                            }
                            MenuEntry {
                                text: qsTr("Copy debug info")
                                onTriggered: Support.copyDebugInfo()
                            }
                            MenuEntry {
                                text: qsTr("Open logs folder")
                                onTriggered: Support.openLogs()
                            }
                            MenuEntry {
                                text: qsTr("Report a problem...")
                                onTriggered: reportDialog.open()
                            }
                            MenuSeparator {
                                contentItem: Rectangle {
                                    implicitHeight: 1
                                    color: Theme.border
                                }
                            }
                            MenuEntry {
                                text: qsTr("Keyboard shortcuts")
                                onTriggered: keyHelp.open()
                            }
                            MenuEntry {
                                text: qsTr("What's new")
                                onTriggered: whatsNew.open()
                            }
                            MenuEntry {
                                text: qsTr("About Callie")
                                onTriggered: about.open()
                            }
                            MenuEntry {
                                text: qsTr("Support Callie on Ko-fi")
                                onTriggered: Qt.openUrlExternally(Release.support)
                            }
                            // Closing the window leaves Callie running then, so
                            // this is the way out.
                            MenuEntry {
                                text: qsTr("Quit Callie")
                                visible: Settings.keepRunning
                                height: visible ? implicitHeight : 0
                                onTriggered: Qt.quit()
                            }
                        }
                    }

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: WindowButtons.right.length > 0
                        width: 1
                        height: 26
                        color: Theme.border
                    }

                    WindowControls {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: buttons.length > 0
                        buttons: WindowButtons.right
                    }
                }
            }
        }

        // ---- Sidebar + grid ----------------------------------------------------
        Row {
            anchors {
                left: parent.left
                right: parent.right
                top: titleBar.bottom
                bottom: parent.bottom
            }
            spacing: 0

            Sidebar {
                visible: window.showSidebar
                width: Theme.sidebarWidth
                height: parent.height
                today: todayModel
                month: monthModel
                events: eventModel
                onDayPicked: day => window.focusDate = day
            }

            Item {
                width: parent.width - (window.showSidebar ? Theme.sidebarWidth : 0)
                height: parent.height

                // Only the view on screen exists, so hidden ones cost nothing.
                Loader {
                    id: weekLoader
                    anchors.fill: parent
                    active: window.view === "day" || window.view === "week"
                    onLoaded: window.reveal()
                    sourceComponent: Component {
                        WeekView {
                            model: eventModel
                            anchorDate: window.rangeStart
                            dayCount: window.view === "day" ? 1 : 7
                            onDayClicked: day => window.showDay(day)
                            onEventCopied: event => window.copyEvent(event)
                            onPageRequested: direction => window.step(direction)
                            onRangeDrawn: (day, from, to, block) => quickAdd.openFor(
                                                                        Settings.times.at(day, from),
                                                                        Settings.times.at(day, to),
                                                                        block)
                        }
                    }
                }
                Loader {
                    id: monthLoader
                    anchors.fill: parent
                    active: window.view === "month"
                    sourceComponent: Component {
                        MonthView {
                            model: eventModel
                            rangeStart: window.rangeStart
                            dayCount: window.rangeDays
                            month: window.focusDate.getMonth()
                            onDayClicked: day => window.showDay(day)
                            onEventCopied: event => window.copyEvent(event)
                            onPageRequested: direction => window.step(direction)
                        }
                    }
                }
                Loader {
                    id: agendaLoader
                    anchors.fill: parent
                    active: window.view === "agenda"
                    sourceComponent: Component {
                        AgendaView {
                            model: eventModel
                            rangeStart: window.rangeStart
                            dayCount: window.rangeDays
                            onEventCopied: event => window.copyEvent(event)
                        }
                    }
                }
            }
        }
    }

    LazyPopup {
        id: about
        sourceComponent: AboutDialog {
            onWhatsNewRequested: whatsNew.open()
        }
    }

    LazyPopup {
        id: updateDialog
        sourceComponent: UpdateDialog {
            appName: "Callie"
            version: Release.version
            update: Release.update
            updatePage: Release.updatePage
            command: "callie upgrade"
        }
    }

    LazyPopup {
        id: whatsNew
        sourceComponent: WhatsNewDialog {}
    }

    // The first start of a new version says what changed, once. It waits for
    // the first events to show, so the card does not open over a window still
    // busy loading.
    Connections {
        target: eventModel
        enabled: !whatsNewDelay.checked
        function onRevisionChanged() {
            whatsNewDelay.start()
        }
    }
    Timer {
        id: whatsNewDelay

        property bool checked: false

        interval: 400
        onTriggered: {
            checked = true
            if (Release.takeUpdateNotice())
                whatsNew.open()
        }
    }

    LazyPopup {
        id: settingsDialog
        sourceComponent: SettingsDialog {
            syncReport: window.source.syncReport
            source: window.source
            onEditColorsRequested: {
                close()
                themeEditor.open()
            }
            onImportRequested: file => window.openFiles([file])
        }
    }

    LazyPopup {
        id: themeEditor
        sourceComponent: ThemeEditor {
            onFinished: settingsDialog.open()
        }
    }

    SearchPopup {
        id: searchPopup
        source: window.source
        onJumpRequested: (day, uid, start) => window.revealEvent(day, uid, start)
    }

    UndoToast {
        id: undoToast
        source: window.source
    }

    // ---- Opening .ics files -------------------------------------------------------
    LazyPopup {
        id: importDialog
        sourceComponent: ImportDialog {}
    }

    Connections {
        target: Exporter
        function onSaved(fileName) {
            undoToast.show("", qsTr("Saved %1").arg(fileName))
        }
        function onFailed(error) {
            undoToast.show("", error)
        }
    }

    Connections {
        target: Importer
        function onPendingChanged() {
            if (Importer.pending)
                importDialog.open()
            else
                importDialog.close()
        }
        function onAdded(count, calendarName) {
            undoToast.show("", count === 1 ? qsTr("Added 1 event to %1").arg(calendarName) : qsTr(
                                                 "Added %1 events to %2").arg(count).arg(
                                                 calendarName))
        }
    }

    LazyPopup {
        id: subscribeDialog
        sourceComponent: SubscribeDialog {}
    }

    LazyPopup {
        id: reportDialog
        sourceComponent: ReportDialog {}
    }

    /// Opens the .ics files among `urls`, from a drop or the file manager, and
    /// asks about the calendar links a browser hands over.
    function openFiles(urls) {
        const link = urls.find(url => Subscribed.accepts(url))
        if (link) {
            subscribeDialog.active = true
            const dialog = subscribeDialog.popup as SubscribeDialog
            dialog.link = link.toString()
            subscribeDialog.open()
            return
        }
        if (!Importer.open(urls) && Importer.error !== "")
            undoToast.show("", Importer.error)
    }

    DropArea {
        id: fileDrop

        // An .ics file is over the window, which says it will take it.
        property bool takes: false

        anchors.fill: parent
        onEntered: drag => {
            takes = drag.hasUrls && drag.urls.some(url => Importer.accepts(url))
            drag.accepted = takes
        }
        onExited: takes = false
        onDropped: drop => {
            takes = false
            window.openFiles(drop.urls)
            drop.accept()
        }

        Scrim {
            anchors.fill: parent
            opacity: fileDrop.takes ? 1 : 0
            visible: opacity > 0

            Rectangle {
                anchors.centerIn: parent
                width: hint.implicitWidth + 2 * Theme.space7
                height: hint.implicitHeight + 2 * Theme.space7
                radius: Theme.radiusXl
                color: Theme.surface
                border.width: 2
                border.color: Theme.accent

                Column {
                    id: hint
                    anchors.centerIn: parent
                    spacing: Theme.space2

                    Glyph {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Theme.space6
                        height: Theme.space6
                        name: "plus"
                        stroke: 3
                        color: Theme.accent
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Drop to import .ics events")
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textXl
                        font.weight: Theme.weightStrong
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Choose target calendar next")
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textSm
                    }
                }
            }
        }
    }

    Connections {
        target: window.source
        function onChangeMade(id, what) {
            undoToast.show(id, what)
        }
    }

    // ---- Copying and pasting events ---------------------------------------------
    /// The event last copied, which pasting makes another copy of.
    property var copiedEvent: null

    function shownView() {
        return weekLoader.item || monthLoader.item || agendaLoader.item
    }

    function copyEvent(event) {
        copiedEvent = event
        undoToast.show("", qsTr("Copied %1").arg(event.summary))
    }

    /// Pastes under the pointer, or on the day in view at the same time of day.
    function paste() {
        const event = window.copiedEvent
        if (!event)
            return
        const view = window.shownView()
        const target = view ? view.pasteTarget(event) : null
        pasteActions.duplicate(event, target || Settings.times.at(window.focusDate,
                                                                  Settings.times.minutesIntoDay(
                                                                      event.start)),
                               Settings.defaultCalendar || Settings.newEventCalendar)
    }

    EventActions {
        id: pasteActions
        source: window.source
        onErrorChanged: {
            if (error !== "")
                undoToast.show("", error)
        }
    }

    Popup {
        id: sidebarDrawer
        objectName: "sidebarDrawer"
        x: 0
        y: titleBar.height
        width: Theme.sidebarWidth
        height: window.height - titleBar.height
        padding: 0
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Overlay.modal: Scrim {}
        // Wide enough again, the sidebar is back in its place.
        Connections {
            target: window
            function onShowSidebarChanged() {
                if (window.showSidebar)
                    sidebarDrawer.close()
            }
        }

        background: Rectangle {
            color: Theme.surface
        }
        contentItem: Sidebar {
            today: todayModel
            month: monthModel
            events: eventModel
            onDayPicked: day => {
                window.focusDate = day
                sidebarDrawer.close()
            }
        }
    }

    // ---- Keyboard ----------------------------------------------------------------
    /// Does what the keyboard asked for, by KeyRouter's action id.
    function run(id) {
        switch (id) {
        case "newEvent":
            quickAdd.open()
            break
        case "search":
            searchPopup.open()
            break
        case "undo":
            undoToast.undo()
            break
        case "paste":
            window.paste()
            break
        case "previous":
            window.step(-1)
            break
        case "next":
            window.step(1)
            break
        case "today":
            window.focusDate = window.today()
            break
        case "scrollDown":
        case "scrollUp":
        case "top":
        case "bottom":
            if (weekLoader.item)
                (weekLoader.item as WeekView).scroll(id)
            else if (agendaLoader.item)
                (agendaLoader.item as AgendaView).scroll(id)
            break
        case "dayView":
            Settings.view = "day"
            break
        case "weekView":
            Settings.view = "week"
            break
        case "monthView":
            Settings.view = "month"
            break
        case "agendaView":
            Settings.view = "agenda"
            break
        case "invites":
            invitesTray.open()
            break
        case "refresh":
            window.source.refresh()
            break
        case "settings":
            settingsDialog.open()
            break
        case "help":
            keyHelp.open()
            break
        case "quit":
            Qt.quit()
            break
        }
    }

    /// KeyRouter's actions by id, read once: the list is rebuilt on every read.
    readonly property var keyActions: {
        const byId = {}
        for (const action of keys.actions)
            byId[action.id] = action
        return byId
    }

    /// `label` with the keys that do the same, from the table the help lists.
    function tip(label, actionId) {
        const action = keyActions[actionId]
        if (!action)
            return label
        const shortcuts = action.keys.slice(0, 1)
        if (Settings.viMode && action.vi !== "")
            shortcuts.push(action.vi)
        return shortcuts.length > 0 ? qsTr("%1 (%2)").arg(label).arg(shortcuts.join(qsTr(" or "))) :
                                      label
    }

    KeyRouter {
        id: keys
        viMode: Settings.viMode
        leaderKey: Settings.leaderKey
        leaderTimeout: Settings.leaderTimeout
    }

    // Given apart from the router, inside which its own window property would be read for the
    // app's.
    Binding {
        target: keys
        property: "window"
        value: window
    }
    Connections {
        target: keys
        function onTriggered(id) {
            window.run(id)
        }
    }

    // The shortcuts that always work. Those for an open card live in the card,
    // since an open card keeps these from working.
    Instantiator {
        model: keys.actions.filter(a => !a.inCard && a.standard.length > 0)

        Shortcut {
            required property var modelData
            sequences: modelData.standard
            onActivated: window.run(modelData.id)
        }
    }

    CallCard {
        objectName: "callCard"
        anchors {
            right: parent.right
            bottom: parent.bottom
            margins: Theme.space6
        }
        z: 800
        offer: CallOffer {
            source: window.source
        }
    }

    // Dims the calendar while the leader's keys are shown, as a popup does.
    Scrim {
        anchors.fill: parent
        z: 899
        opacity: whichKey.shown ? 1 : 0
        visible: opacity > 0
    }
    WhichKey {
        id: whichKey
        router: keys
    }

    LazyPopup {
        id: keyHelp
        sourceComponent: KeyHelp {
            actions: keys.actions
        }
    }

    Rectangle {
        id: frameMask
        anchors.fill: frame
        radius: Theme.radiusMd
        visible: false
        layer.enabled: true
    }

    ResizeFrame {
        anchors.fill: parent
        z: 1000
    }
}
