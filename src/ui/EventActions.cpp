#include "EventActions.h"

#include "EventModelForeign.h"
#include "callie/Settings.h"

#include "callie/Places.h"
#include "callie/Repeat.h"
#include "callie/Times.h"

#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace callie {

Event EventActions::toEvent(const QVariantMap &event)
{
    Event e;
    e.uid = event.value(u"uid"_s).toString();
    e.calendarId = event.value(u"calendarId"_s).toString();
    e.eventId = event.value(u"eventId"_s).toString();
    e.seriesId = event.value(u"seriesId"_s).toString();
    e.detached = event.value(u"detached"_s).toBool();
    e.summary = event.value(u"summary"_s).toString();
    e.allDay = event.value(u"allDay"_s).toBool();
    e.start = event.value(u"start"_s).toDateTime();
    e.end = event.value(u"end"_s).toDateTime();
    e.recurrenceId = event.value(u"recurrenceId"_s).toDateTime();
    e.zone = event.value(u"zone"_s).toString();
    return e;
}

void EventActions::respond(const QVariantMap &event, const QString &status, bool wholeSeries)
{
    if (!m_source || m_busy)
        return;
    start();
    const QPointer<EventActions> self(this);
    const QString eventId = event.value(u"eventId"_s).toString();
    m_source->respond(toEvent(event), status, wholeSeries,
                      [this, self, eventId, status](const QString &error) {
                          if (!self)
                              return;
                          finish(eventId, error);
                          if (error.isEmpty())
                              Q_EMIT responded(eventId, status);
                      });
}

void EventActions::remove(const QVariantMap &event, bool wholeSeries)
{
    if (!m_source || m_busy)
        return;
    start();
    const QPointer<EventActions> self(this);
    const QString eventId = event.value(u"eventId"_s).toString();
    m_source->deleteEvent(toEvent(event), wholeSeries, [this, self, eventId](const QString &error) {
        if (!self)
            return;
        finish(eventId, error);
        if (error.isEmpty())
            Q_EMIT removed(eventId);
    });
}

void EventActions::move(const QVariantMap &event, const QDateTime &from, const QDateTime &to,
                        bool wholeSeries)
{
    if (!m_source || m_busy)
        return;
    start();
    const QPointer<EventActions> self(this);
    const QString eventId = event.value(u"eventId"_s).toString();
    m_source->moveEvent(toEvent(event), from, to, wholeSeries,
                        [this, self, eventId](const QString &error) {
                            if (!self)
                                return;
                            finish(eventId, error);
                            if (error.isEmpty())
                                Q_EMIT moved(eventId);
                        });
}

namespace {

QTimeZone zoneNamed(const QString &zone)
{
    const QTimeZone named(zone.toUtf8());
    return named.isValid() ? named : QTimeZone::systemTimeZone();
}

} // namespace

QDateTime EventActions::at(const QDateTime &day, int minutes, const QString &zone)
{
    const QTimeZone tz = zoneNamed(zone);
    return Times::shiftWallClock(QDateTime(day.date(), QTime(0, 0), tz), tz, 0,
                                 qint64(minutes) * 60);
}

QDateTime EventActions::dayOf(const QDateTime &time, const QString &zone)
{
    return time.toTimeZone(zoneNamed(zone)).date().startOfDay();
}

int EventActions::minutesOf(const QDateTime &time, const QString &zone)
{
    const QTime clock = time.toTimeZone(zoneNamed(zone)).time();
    return clock.hour() * 60 + clock.minute();
}

int EventActions::daysBetween(const QDateTime &from, const QDateTime &to)
{
    return int(from.date().daysTo(to.date()));
}

QDateTime EventActions::addDays(const QDateTime &day, int days)
{
    return day.date().addDays(days).startOfDay();
}

QVariantList EventActions::repeatChoices(const QDateTime &day)
{
    QVariantList list;
    for (const QString &choice : Repeat::choices())
        list.append(
            QVariantMap{{u"id"_s, choice}, {u"label"_s, Repeat::describe(choice, day.date())}});
    return list;
}

QString EventActions::repeatChoice(const QStringList &recurrence, const QDateTime &day)
{
    return Repeat::choiceOf(recurrence, day.date());
}

QStringList EventActions::repeatRule(const QString &choice, const QDateTime &day)
{
    return Repeat::rule(choice, day.date());
}

QVariantMap EventActions::customRepeat(const QStringList &recurrence, const QDateTime &day,
                                       const QString &zone)
{
    const std::optional<Repeat::Custom> custom =
        Repeat::custom(recurrence, day.date(), zoneNamed(zone));
    if (!custom)
        return {};
    // The start's own weekday when the rule names none, so switching to
    // weekly shows the day it would save.
    QVariantList weekdays;
    for (int weekday : custom->weekdays)
        weekdays << weekday;
    if (weekdays.isEmpty())
        weekdays << day.date().dayOfWeek();
    return {{u"frequency"_s, custom->frequency},
            {u"interval"_s, custom->interval},
            {u"weekdays"_s, weekdays},
            {u"onWeekday"_s, custom->onWeekday},
            {u"until"_s, custom->until.isValid() ? custom->until.startOfDay() : QDateTime()},
            {u"count"_s, custom->count},
            {u"weekStart"_s, custom->weekStart}};
}

QStringList EventActions::customRule(const QVariantMap &custom, const QDateTime &day, bool allDay,
                                     const QString &zone, const QStringList &previous)
{
    Repeat::Custom c;
    c.frequency = custom.value(u"frequency"_s).toString();
    c.interval = std::max(1, custom.value(u"interval"_s).toInt());
    for (const QVariant &weekday : custom.value(u"weekdays"_s).toList())
        c.weekdays << weekday.toInt();
    c.onWeekday = custom.value(u"onWeekday"_s).toBool();
    c.until = custom.value(u"until"_s).toDateTime().date();
    c.count = std::max(0, custom.value(u"count"_s).toInt());
    c.weekStart = custom.value(u"weekStart"_s).toString();
    QStringList lines = Repeat::rule(c, day.date(), allDay, zoneNamed(zone));
    for (const QString &line : previous) {
        if (!line.startsWith(u"RRULE:"_s, Qt::CaseInsensitive))
            lines << line;
    }
    return lines;
}

QVariantMap EventActions::shiftCustom(const QVariantMap &custom, int days)
{
    Repeat::Custom c;
    for (const QVariant &weekday : custom.value(u"weekdays"_s).toList())
        c.weekdays << weekday.toInt();
    QVariantList weekdays;
    for (int weekday : Repeat::shifted(c, days).weekdays)
        weekdays << weekday;
    QVariantMap shifted = custom;
    shifted.insert(u"weekdays"_s, weekdays);
    return shifted;
}

QUrl EventActions::mapUrl(const QString &app, const QString &location)
{
    return places::mapUrl(app, location);
}

QString EventActions::describeRepeat(const QStringList &recurrence, const QDateTime &day,
                                     const QString &zone)
{
    const QString choice = Repeat::choiceOf(recurrence, day.date());
    if (choice != u"custom")
        return Repeat::describe(choice, day.date());
    if (const auto custom = Repeat::custom(recurrence, day.date(), zoneNamed(zone)))
        return Repeat::describe(*custom, day.date());
    return Repeat::describe(choice, day.date());
}

EventEdit EventActions::toEdit(const QVariantMap &changes)
{
    EventEdit edit;
    const auto has = [&changes](const QString &key) { return changes.contains(key); };
    if (has(u"summary"_s))
        edit.summary = changes.value(u"summary"_s).toString().trimmed();
    if (has(u"location"_s))
        edit.location = changes.value(u"location"_s).toString().trimmed();
    if (has(u"description"_s))
        edit.description = changes.value(u"description"_s).toString();
    // Times arrive in the system zone; they are written in the event's own.
    const QTimeZone zone = Times::zoneNamed(changes.value(u"zone"_s).toString());
    const auto inZone = [&zone](const QDateTime &time) {
        return zone.isValid() ? time.toTimeZone(zone) : time;
    };
    // An all-day day comes as midnight where it was picked, here or in the
    // event's zone, and is written as that midnight in the event's zone.
    const bool allDay = changes.value(u"allDay"_s).toBool();
    const auto when = [&](const QString &key) {
        const QDateTime given = changes.value(key).toDateTime();
        const QDateTime time = inZone(given);
        if (!allDay)
            return time;
        const QDate day = given.time() == QTime(0, 0) ? given.date() : time.date();
        return QDateTime(day, QTime(0, 0), time.timeZone());
    };
    if (has(u"start"_s))
        edit.start = when(u"start"_s);
    if (has(u"end"_s))
        edit.end = when(u"end"_s);
    if (has(u"allDay"_s))
        edit.allDay = allDay;
    if (has(u"recurrence"_s))
        edit.recurrence = changes.value(u"recurrence"_s).toStringList();
    if (has(u"guests"_s)) {
        QStringList guests;
        for (const QString &guest : changes.value(u"guests"_s).toStringList()) {
            if (!guest.trimmed().isEmpty())
                guests.append(guest.trimmed());
        }
        edit.guests = guests;
    }
    if (has(u"optionalGuests"_s))
        edit.optionalGuests = changes.value(u"optionalGuests"_s).toStringList();
    if (has(u"videoCall"_s))
        edit.videoCall = changes.value(u"videoCall"_s).toBool();
    if (changes.value(u"calendarReminders"_s).toBool()) {
        // Calendars without reminders of their own take Callie's default instead.
        edit.calendarReminders = true;
        const Settings *settings = SettingsForeign::create(nullptr, nullptr);
        const int minutes = settings ? settings->reminderMinutes() : -1;
        edit.reminders = minutes < 0 ? QList<int>{} : QList<int>{minutes};
    } else if (has(u"reminders"_s)) {
        QList<int> minutes;
        for (const QVariant &each : changes.value(u"reminders"_s).toList())
            minutes.append(each.toInt());
        edit.reminders = minutes;
    }
    return edit;
}

void EventActions::update(const QVariantMap &event, const QVariantMap &changes,
                          const QString &scope)
{
    if (!m_source || m_busy)
        return;
    EventEdit edit = toEdit(changes);
    const QString eventId = event.value(u"eventId"_s).toString();
    const QString calendarId = changes.value(u"calendarId"_s).toString();
    const bool transfer =
        !calendarId.isEmpty() && calendarId != event.value(u"calendarId"_s).toString();
    if (edit.isEmpty() && !transfer) {
        Q_EMIT updated(eventId);
        return;
    }
    start();
    const EditScope range = scope == u"all"         ? EditScope::AllEvents
                            : scope == u"following" ? EditScope::ThisAndFollowing
                                                    : EditScope::ThisEvent;
    const QPointer<EventActions> self(this);
    const Event edited = toEvent(event);
    // The event changes where it is, then moves; a failed change does not move it.
    const auto changed = [this, self, eventId, edited, calendarId, transfer](const QString &error) {
        if (!self)
            return;
        if (error.isEmpty() && transfer && m_source) {
            m_source->transferEvent(edited, calendarId,
                                    [this, self, eventId](const QString &error) {
                                        if (!self)
                                            return;
                                        finish(eventId, error);
                                        if (error.isEmpty())
                                            Q_EMIT updated(eventId);
                                    });
            return;
        }
        finish(eventId, error);
        if (error.isEmpty())
            Q_EMIT updated(eventId);
    };
    const auto send = [this, self, edited, range, changed](const EventEdit &edit) {
        if (!self)
            return;
        if (edit.isEmpty() || !m_source)
            changed({});
        else
            m_source->updateEvent(edited, edit, range, changed);
    };

    // With Zoom chosen, the switch makes a Zoom meeting, and its link goes in Where.
    if (edit.videoCall) {
        const QString where = edit.location.value_or(event.value(u"location"_s).toString());
        Zoom *zoom = ZoomForeign::s_instance;
        const Settings *settings = SettingsForeign::create(nullptr, nullptr);
        const bool zoomCalls =
            zoom && settings->videoCallService() == u"zoom" && !settings->zoomAccounts().isEmpty();
        // Where that already has a Zoom meeting keeps it rather than gaining another.
        if (*edit.videoCall && zoomCalls && Zoom::hasMeeting(where))
            edit.videoCall.reset();
        if (edit.videoCall && *edit.videoCall && zoomCalls) {
            edit.videoCall.reset();
            const bool repeats = edit.recurrence
                                     ? !edit.recurrence->isEmpty()
                                     : !edited.seriesId.isEmpty() ||
                                           !event.value(u"recurrence"_s).toStringList().isEmpty();
            // Made as the Zoom account of the calendar it ends up in.
            zoom->createMeeting(zoomAccountFor(transfer ? calendarId : edited.calendarId),
                                edit.summary.value_or(edited.summary),
                                edit.start.value_or(edited.start), edit.end.value_or(edited.end),
                                edit.allDay.value_or(edited.allDay) || repeats,
                                [this, self, eventId, edit, where,
                                 send](const QUrl &join, const QString &error) mutable {
                                    if (!self)
                                        return;
                                    if (!error.isEmpty()) {
                                        finish(eventId, error);
                                        return;
                                    }
                                    edit.location = Zoom::withMeeting(where, join);
                                    send(edit);
                                });
            return;
        }
        // Turned off with Zoom chosen, a Zoom link leaves Where, and the calendar's own call goes
        // if it has one. Otherwise a link typed in Where is left as it is.
        if (edit.videoCall && !*edit.videoCall && zoomCalls && hasZoomMeeting(where)) {
            edit.location = Zoom::withoutMeetings(where);
            if (event.value(u"conferenceUrl"_s).toUrl().isEmpty())
                edit.videoCall.reset();
        }
    }
    send(edit);
}

QString EventActions::zoomAccountFor(const QString &calendarId) const
{
    if (!m_source)
        return {};
    // Which account is the settings' to say, so a Zoom made only for that does.
    Zoom *zoom = ZoomForeign::create(nullptr, nullptr);
    const QList<CalendarInfo> calendars = m_source->calendars();
    const auto calendar = std::ranges::find(calendars, calendarId, &CalendarInfo::id);
    return zoom->accountFor(calendar == calendars.cend() ? QString() : calendar->account);
}

bool EventActions::hasZoomMeeting(const QString &text)
{
    return Zoom::hasMeeting(text);
}

EventDraft EventActions::toCopy(const QVariantMap &event, const QDateTime &start)
{
    EventDraft draft;
    draft.summary = event.value(u"summary"_s).toString();
    draft.location = event.value(u"location"_s).toString();
    draft.description = event.value(u"description"_s).toString();
    draft.allDay = event.value(u"allDay"_s).toBool();
    draft.calendarId = event.value(u"calendarId"_s).toString();
    draft.start = event.value(u"start"_s).toDateTime();
    draft.end = event.value(u"end"_s).toDateTime();
    if (!start.isValid())
        return draft;
    if (draft.allDay) {
        // Whole days, from midnight on the day picked.
        const qint64 days = draft.start.date().daysTo(draft.end.date());
        draft.start = QDateTime(start.date(), QTime(0, 0), draft.start.timeZone());
        draft.end = QDateTime(start.date().addDays(days), QTime(0, 0), draft.start.timeZone());
    } else {
        draft.end = start.addSecs(draft.start.secsTo(draft.end));
        draft.start = start;
    }
    return draft;
}

QString EventActions::noInvites(const QString &calendarId) const
{
    const QList<CalendarInfo> calendars = m_source ? m_source->calendars() : QList<CalendarInfo>();
    const auto found = std::ranges::find(calendars, calendarId, &CalendarInfo::id);
    if (found != calendars.cend() && found->invites)
        return {};
    // A CalDAV account whose server never said the user's address.
    if (found != calendars.cend() && !found->account.isEmpty())
        return tr("Callie does not know this account's email address, so guests are kept with "
                  "the event but not sent invitations.");
    return tr("This calendar is only on this computer, so guests are kept with the event but "
              "not sent invitations.");
}

QVariantList EventActions::calendarChoices() const
{
    QVariantList choices;
    if (!m_source)
        return choices;
    const QStringList hidden = SettingsForeign::create(nullptr, nullptr)->hiddenCalendars();
    for (const CalendarInfo &calendar : m_source->calendars()) {
        if (calendar.writable && !hidden.contains(calendar.id))
            choices << QVariantMap{{u"id"_s, calendar.id},
                                   {u"name"_s, calendar.displayName},
                                   {u"color"_s, calendar.color}};
    }
    return choices;
}

bool EventActions::canAddCall(const QString &calendarId) const
{
    if (!m_source)
        return false;
    const QList<CalendarInfo> calendars = m_source->calendars();
    return std::ranges::any_of(calendars, [&calendarId](const CalendarInfo &c) {
        return c.id == calendarId && c.videoCalls;
    });
}

int EventActions::reminderLimit(const QString &calendarId) const
{
    const QList<CalendarInfo> calendars = m_source ? m_source->calendars() : QList<CalendarInfo>();
    const auto found = std::ranges::find(calendars, calendarId, &CalendarInfo::id);
    return found != calendars.cend() ? found->reminderLimit : 0;
}

QString EventActions::reminderLabel(int minutes)
{
    if (minutes <= 0)
        return tr("At the start");
    // The singulars spelled out, so they read right before any translation is loaded.
    const auto in = [](int count, const QString &one, const QString &many) {
        return count == 1 ? one : many.arg(count);
    };
    if (minutes % (7 * 24 * 60) == 0)
        return in(minutes / (7 * 24 * 60), tr("1 week before"), tr("%1 weeks before"));
    if (minutes % (24 * 60) == 0)
        return in(minutes / (24 * 60), tr("1 day before"), tr("%1 days before"));
    if (minutes % 60 == 0)
        return in(minutes / 60, tr("1 hour before"), tr("%1 hours before"));
    return in(minutes, tr("1 minute before"), tr("%1 minutes before"));
}

QString EventActions::callServiceFor(const QString &calendarId) const
{
    const QList<CalendarInfo> calendars = m_source ? m_source->calendars() : QList<CalendarInfo>();
    const auto found = std::ranges::find(calendars, calendarId, &CalendarInfo::id);
    return found != calendars.cend() ? found->videoCallService : QString();
}

bool EventActions::hasCallLink(const QString &text)
{
    return places::findCallLink(text).isValid();
}

QString EventActions::webSite(const QUrl &url)
{
    if (!url.isValid() || url.scheme() != u"https"_s)
        return {};
    // Only the providers' own sites, so a link can never send the browser elsewhere.
    static const QStringList google = {u"calendar.google.com"_s, u"www.google.com"_s};
    static const QStringList outlook = {u"outlook.office.com"_s, u"outlook.office365.com"_s,
                                        u"outlook.live.com"_s};
    const QString host = url.host().toLower();
    if (google.contains(host))
        return u"google"_s;
    if (outlook.contains(host))
        return u"outlook"_s;
    return {};
}

void EventActions::duplicate(const QVariantMap &event, const QDateTime &at,
                             const QString &fallbackCalendar)
{
    if (!m_source || m_busy)
        return;
    EventDraft draft = toCopy(event, at);
    const QList<CalendarInfo> calendars = m_source->calendars();
    const auto writable = [&calendars](const QString &id) {
        return std::any_of(calendars.cbegin(), calendars.cend(),
                           [&id](const CalendarInfo &c) { return c.id == id && c.writable; });
    };
    if (!writable(draft.calendarId)) {
        const auto first = std::find_if(calendars.cbegin(), calendars.cend(),
                                        [](const CalendarInfo &c) { return c.writable; });
        draft.calendarId = writable(fallbackCalendar)  ? fallbackCalendar
                           : first != calendars.cend() ? first->id
                                                       : QString();
    }
    const QString eventId = event.value(u"eventId"_s).toString();
    if (draft.calendarId.isEmpty()) {
        finish(eventId, tr("No calendar can take a copy."));
        return;
    }
    start();
    const QPointer<EventActions> self(this);
    m_source->createEvent(draft, [this, self, eventId](const QString &error) {
        if (!self)
            return;
        finish(eventId, error);
        if (error.isEmpty())
            Q_EMIT duplicated();
    });
}

QUrl EventActions::mailGuests(const QVariantMap &event)
{
    const QStringList guests = event.value(u"attendees"_s).toStringList();
    if (guests.isEmpty())
        return {};
    QUrl url;
    url.setScheme(u"mailto"_s);
    url.setPath(guests.join(u','));
    QUrlQuery query;
    query.addQueryItem(u"subject"_s, QString::fromUtf8(QUrl::toPercentEncoding(
                                         event.value(u"summary"_s).toString())));
    url.setQuery(query.query(QUrl::FullyEncoded), QUrl::StrictMode);
    return url;
}

void EventActions::clearError()
{
    if (m_error.isEmpty())
        return;
    m_error.clear();
    m_errorEventId.clear();
    Q_EMIT errorChanged();
}

void EventActions::start()
{
    m_busy = true;
    Q_EMIT busyChanged();
    clearError();
}

void EventActions::finish(const QString &eventId, const QString &error)
{
    m_busy = false;
    Q_EMIT busyChanged();
    if (!error.isEmpty()) {
        m_error = error;
        m_errorEventId = eventId;
        Q_EMIT errorChanged();
    }
}

} // namespace callie
