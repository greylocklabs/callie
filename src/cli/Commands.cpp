#include "Commands.h"

#include "callie/Zoom.h"

#include "callie/CalDavSource.h"
#include "callie/ContactBook.h"
#include "callie/Ics.h"
#include "callie/LocalCalendars.h"
#include "callie/Places.h"
#include "callie/QuickAdd.h"
#include "callie/Repeat.h"
#include "callie/SearchModel.h"
#include "callie/Settings.h"
#include "callie/TimeFormat.h"
#include "callie/Times.h"

#include <QColor>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMetaEnum>
#include <QMetaProperty>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimeZone>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace callie::cli {

namespace {

constexpr int kDaysAround = 366;
constexpr int kInviteDays = 90;

bool byStart(const Event &a, const Event &b)
{
    return a.start < b.start;
}

} // namespace

Commands::Commands(CalendarSource &source, Settings &settings, QTextStream &out, QTextStream &err,
                   QDateTime now, QTimeZone zone)
    : m_source(source), m_settings(settings), m_out(out), m_err(err), m_now(std::move(now)),
      m_zone(std::move(zone))
{}

QSet<QString> Commands::hiddenCalendarIds() const
{
    QSet<QString> hidden;
    for (const CalendarInfo &calendar : m_source.calendars()) {
        if (!m_settings.isShown(calendar))
            hidden.insert(calendar.id);
    }
    return hidden;
}

QList<Event> Commands::visibleEvents(const QDateTime &from, const QDateTime &to) const
{
    const QSet<QString> hidden = hiddenCalendarIds();
    QList<Event> events = m_source.eventsBetween(from, to, m_zone);
    // Where the user works labels a day in the app; it is not an event.
    events.removeIf(
        [&hidden](const Event &e) { return e.workPlace || hidden.contains(e.calendarId); });
    return events;
}

int Commands::agenda(int days, bool json)
{
    const QDateTime from(m_now.toTimeZone(m_zone).date(), QTime(0, 0), m_zone);
    QList<Event> events = visibleEvents(from, from.addDays(std::max(1, days)));
    std::sort(events.begin(), events.end(), byStart);
    if (events.isEmpty() && !json) {
        m_err << tr("Nothing scheduled.") << "\n";
        return 0;
    }
    print(events, json, true);
    return 0;
}

int Commands::next(bool json)
{
    QList<Event> events = visibleEvents(m_now, m_now.addDays(7));
    // What a status bar shows is what is next to go to, so declined events are passed over.
    events.removeIf([this](const Event &e) { return e.allDay || e.declined || e.end <= m_now; });
    std::sort(events.begin(), events.end(), byStart);
    if (events.isEmpty()) {
        if (json)
            m_out << "{}\n";
        return 0;
    }
    const Event &event = events.first();
    const bool now = event.start <= m_now;
    const Times &times = *m_settings.times();
    if (json) {
        QJsonObject object{{u"summary"_s, event.summary},
                           {u"start"_s, event.start.toString(Qt::ISODate)},
                           {u"end"_s, event.end.toString(Qt::ISODate)},
                           {u"now"_s, now},
                           {u"location"_s, event.location},
                           {u"join"_s, event.joinUrl().toString()}};
        m_out << QJsonDocument(object).toJson(QJsonDocument::Compact) << "\n";
        return 0;
    }
    const QDate day = event.start.toTimeZone(m_zone).date();
    if (now)
        m_out << tr("Now: %1, until %2").arg(event.summary, times.time(event.end));
    else if (day == m_now.toTimeZone(m_zone).date())
        m_out << tr("%1 %2").arg(times.time(event.start), event.summary);
    else
        m_out << tr("%1 %2 %3")
                     .arg(QLocale().toString(day, u"ddd"_s), times.time(event.start),
                          event.summary);
    m_out << "\n";
    return 0;
}

QList<Event> Commands::found(const QStringList &words) const
{
    return found(searchable(), words, m_now);
}

QList<Event> Commands::searchable() const
{
    return visibleEvents(m_now.addDays(-kDaysAround), m_now.addDays(kDaysAround));
}

QList<Event> Commands::found(const QList<Event> &events, const QStringList &words,
                             const QDateTime &now)
{
    // A repeating event once: its next occurrence, or its last if all have passed.
    QHash<QString, Event> found;
    for (const Event &e : events) {
        if (!SearchModel::matches(e, words))
            continue;
        const QString key = e.calendarId + u'/' +
                            (e.detached             ? e.eventId
                             : e.seriesId.isEmpty() ? e.uid
                                                    : e.seriesId);
        const auto seen = found.constFind(key);
        const bool upcoming = e.end > now;
        if (seen == found.cend() || (upcoming ? (seen->end <= now || e.start < seen->start)
                                              : (seen->end <= now && e.start > seen->start)))
            found.insert(key, e);
    }
    QList<Event> results = found.values();
    std::sort(results.begin(), results.end(), [&now](const Event &a, const Event &b) {
        const bool aUp = a.end > now;
        const bool bUp = b.end > now;
        if (aUp != bUp)
            return aUp;
        return aUp ? a.start < b.start : a.start > b.start;
    });
    return results;
}

int Commands::search(const QString &query, bool json)
{
    const QStringList words = query.split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        m_err << tr("usage: callie search <words>") << "\n";
        return 2;
    }
    const QList<Event> results = found(words);
    if (results.isEmpty() && !json) {
        m_err << tr("No events match.") << "\n";
        return 0;
    }
    print(results, json, false);
    return 0;
}

QList<Event> Commands::waitingInvites() const
{
    QList<Event> pending;
    QSet<QString> series;
    for (const Event &e : visibleEvents(m_now, m_now.addDays(kInviteDays))) {
        if (e.responseStatus != u"needsAction" || !e.canRespond)
            continue;
        // A repeating invitation is answered once, so it is listed once; an
        // occurrence changed apart from its series is answered on its own.
        const QString key =
            e.calendarId + u'/' + (e.seriesId.isEmpty() || e.detached ? e.eventId : e.seriesId);
        if (series.contains(key))
            continue;
        series.insert(key);
        pending.append(e);
    }
    std::sort(pending.begin(), pending.end(), byStart);
    return pending;
}

int Commands::invites(bool json)
{
    const QList<Event> pending = waitingInvites();
    if (pending.isEmpty() && !json) {
        m_err << tr("No invitations waiting.") << "\n";
        return 0;
    }
    print(pending, json, false);
    return 0;
}

int Commands::contacts(ContactBook &book, const QString &text, bool json)
{
    if (text.trimmed().isEmpty()) {
        m_err << tr("usage: callie contacts <name or address>") << "\n";
        return 2;
    }
    book.learn(visibleEvents(m_now.addDays(-kDaysAround), m_now.addDays(kDaysAround)));
    const QVariantList people = book.suggest(text, {}, 20);
    if (json) {
        m_out << QJsonDocument(QJsonArray::fromVariantList(people)).toJson(QJsonDocument::Indented);
        return 0;
    }
    if (people.isEmpty())
        m_err << tr("No one matches.") << "\n";
    for (const QVariant &person : people) {
        const QVariantMap p = person.toMap();
        m_out << p.value(u"email"_s).toString();
        if (!p.value(u"name"_s).toString().isEmpty())
            m_out << "\t" << p.value(u"name"_s).toString();
        m_out << "\n";
    }
    return 0;
}

void Commands::print(const QList<Event> &events, bool json, bool byDay)
{
    const QDate today = m_now.toTimeZone(m_zone).date();
    // In the clock Settings chooses, as `callie next` and the app show it; as wide as the
    // widest, so the titles line up.
    const bool use24Hour = m_settings.times()->use24Hour();
    const auto when = [&](const Event &e) {
        return e.allDay ? u"all-day"_s
                        : formatClock(e.start.toTimeZone(m_zone).time(), use24Hour) + u"–"_s +
                              formatClock(e.end.toTimeZone(m_zone).time(), use24Hour);
    };
    qsizetype width = 0;
    for (const Event &e : events)
        width = std::max(width, when(e).size());
    QDate current;
    for (const Event &e : events) {
        const QDateTime start = e.start.toTimeZone(m_zone);
        if (json)
            continue;
        // Events already under way when the range starts are listed under today.
        const QDate day = byDay ? std::max(start.date(), today) : start.date();
        if (byDay && day != current) {
            current = day;
            const QString label =
                day == today ? tr("Today") : QLocale().toString(day, QStringLiteral("ddd d MMM"));
            m_out << "\n" << m_paint.bold(day == today ? m_paint.accent(label) : label) << "\n";
        }
        QString time = when(e).leftJustified(width);
        if (!byDay)
            time = QLocale().toString(day, u"ddd d MMM"_s).leftJustified(10) + u"  "_s + time;
        // On a terminal, each event's calendar shows as a dot in its color.
        m_out << u"  "_s;
        if (m_paint.enabled())
            m_out << m_paint.calendar(e.color, u"●"_s) << u' ';
        m_out << m_paint.dim(time) << u"  "_s
              << (e.declined ? m_paint.strike(m_paint.dim(e.summary)) : e.summary);
        if (!e.joinUrl().isEmpty())
            m_out << "  " << m_paint.accent(u"↗"_s);
        else if (!e.location.isEmpty())
            m_out << "  " << m_paint.dim(e.location);
        m_out << "\n";
    }
    if (byDay && !json)
        m_out << "\n";
    if (!json)
        return;
    QJsonArray list;
    for (const Event &e : events) {
        // An all-day event's end is its last day, as `callie edit --end` takes it.
        const auto time = [&e, this](const QDateTime &t, int lastDay) {
            return e.allDay ? t.toTimeZone(m_zone).date().addDays(lastDay).toString(Qt::ISODate)
                            : t.toTimeZone(m_zone).toString(Qt::ISODate);
        };
        list.append(QJsonObject{{u"id"_s, reference(e)},
                                {u"calendar"_s, e.calendarId},
                                {u"title"_s, e.summary},
                                {u"start"_s, time(e.start, 0)},
                                {u"end"_s, time(e.end, -1)},
                                {u"allDay"_s, e.allDay},
                                {u"location"_s, e.location},
                                {u"response"_s, e.responseStatus},
                                {u"repeats"_s, !e.seriesId.isEmpty() && !e.detached}});
    }
    m_out << QJsonDocument(list).toJson(QJsonDocument::Indented);
}

QString Commands::reference(const Event &event)
{
    return event.calendarId + u'/' + event.eventId;
}

std::optional<QDateTime> Commands::when(const QString &text, QDate day) const
{
    const QString trimmed = text.trimmed();
    for (const QString &format : {u"yyyy-MM-dd HH:mm"_s, u"yyyy-MM-dd'T'HH:mm"_s,
                                  u"yyyy-MM-dd HH:mm:ss"_s, u"yyyy-MM-dd'T'HH:mm:ss"_s}) {
        const QDateTime at = QDateTime::fromString(trimmed, format);
        if (at.isValid())
            return QDateTime(at.date(), at.time(), m_zone);
    }
    // The whole text a date, not a date with words after it.
    if (const QDate date = QDate::fromString(trimmed, u"yyyy-MM-dd"_s); date.isValid())
        return QDateTime(date, QTime(0, 0), m_zone);
    // A clock time either way Settings shows one, "9:30" or "9:30 PM", alone or after a date.
    const auto clock = [](const QString &text) {
        for (const QString &format : {u"H:mm"_s, u"h:mm AP"_s, u"h:mmAP"_s}) {
            if (const QTime time = QTime::fromString(text, format); time.isValid())
                return time;
            if (const QTime time = QLocale().toTime(text, format); time.isValid())
                return time;
        }
        return QTime();
    };
    if (const QTime time = clock(trimmed); time.isValid() && day.isValid())
        return QDateTime(day, time, m_zone);
    const QDate date = QDate::fromString(trimmed.left(10), u"yyyy-MM-dd"_s);
    if (const QTime time = clock(trimmed.mid(10).trimmed()); date.isValid() && time.isValid())
        return QDateTime(date, time, m_zone);
    // Words, as `callie add` reads them: "friday 3pm", "tomorrow".
    const EventDraft parsed = QuickAdd::parse(u"x "_s + trimmed, m_now, m_zone);
    if (!parsed.timeGuessed && parsed.start.isValid() && parsed.summary == u"x")
        return parsed.start.toTimeZone(m_zone);
    return std::nullopt;
}

std::optional<Event> Commands::find(const QString &id)
{
    // "calendar/event", as --json gives it, or the event alone when only one
    // calendar has it.
    const qsizetype slash = id.lastIndexOf(u'/');
    const QString calendar = slash < 0 ? QString() : id.left(slash);
    const QString eventId = id.mid(slash + 1);
    const QList<Event> all =
        m_source.eventsBetween(m_now.addDays(-kDaysAround), m_now.addDays(kDaysAround), m_zone);
    QList<Event> found;
    for (const Event &e : all) {
        if (e.eventId == eventId && (calendar.isEmpty() || e.calendarId == calendar))
            found.append(e);
    }
    // A copy in a hidden calendar does not make the shown one ambiguous, but
    // an event only in hidden calendars can still be named.
    const QSet<QString> hidden = hiddenCalendarIds();
    QList<Event> shown = found;
    shown.removeIf([&hidden](const Event &e) { return hidden.contains(e.calendarId); });
    if (!shown.isEmpty())
        found = shown;
    if (found.size() == 1)
        return found.first();
    if (found.isEmpty())
        m_err << tr("callie: no event with the id %1; callie agenda --json lists them").arg(id)
              << "\n";
    else
        m_err << tr("callie: %1 is in more than one calendar; give it as %2")
                     .arg(id, reference(found.first()))
              << "\n";
    return std::nullopt;
}

std::optional<EditScope> Commands::scopeOf(const QString &scope)
{
    if (scope.isEmpty() || scope == u"this")
        return EditScope::ThisEvent;
    if (scope == u"following")
        return EditScope::ThisAndFollowing;
    if (scope == u"all")
        return EditScope::AllEvents;
    m_err << tr("callie: --scope is this, following or all") << "\n";
    return std::nullopt;
}

QString Commands::writableCalendar(const QString &wanted) const
{
    const QList<CalendarInfo> calendars = m_source.calendars();
    const auto writable = [&calendars](const QString &name) -> QString {
        for (const CalendarInfo &c : calendars) {
            if (c.writable &&
                (c.id == name || c.displayName.compare(name, Qt::CaseInsensitive) == 0))
                return c.id;
        }
        return {};
    };
    if (!wanted.isEmpty())
        return writable(wanted);
    for (const QString &choice : {m_settings.defaultCalendar(), m_settings.newEventCalendar()}) {
        if (const QString id = writable(choice); !choice.isEmpty() && !id.isEmpty())
            return id;
    }
    const auto first = std::find_if(calendars.cbegin(), calendars.cend(),
                                    [](const CalendarInfo &c) { return c.writable; });
    return first == calendars.cend() ? QString() : first->id;
}

void Commands::report(const Outcome &outcome, const Done &done)
{
    if (outcome.error.isEmpty()) {
        done(0);
        return;
    }
    m_err << "callie: " << outcome.error << "\n";
    done(1);
}

void Commands::add(const QString &text, const QString &calendarId, const Done &done)
{
    EventDraft draft = QuickAdd::parse(text, m_now, m_zone);
    if (!draft.isValid()) {
        m_err << tr("callie: could not read an event from that; try \"Lunch tomorrow 12-1pm\"")
              << "\n";
        done(2);
        return;
    }
    draft.calendarId = writableCalendar(calendarId);
    if (draft.calendarId.isEmpty()) {
        m_err << (calendarId.isEmpty()
                      ? tr("callie: no calendar can take new events")
                      : tr("callie: no calendar you can add to is called %1").arg(calendarId))
              << "\n";
        done(1);
        return;
    }
    m_settings.setNewEventCalendar(draft.calendarId);
    m_source.createEvent(draft, [this, done](const Outcome &outcome) { report(outcome, done); });
}

std::optional<QList<int>> remindersOf(const QString &text)
{
    const QString trimmed = text.trimmed().toLower();
    if (trimmed == u"none")
        return QList<int>{};
    // Nine digits at most, so a week's worth of them still fits in 64 bits.
    static const QRegularExpression each(u"^(\\d{1,9})\\s*([mhdw]?)$"_s);
    QList<int> minutes;
    for (const QString &part :
         trimmed.split(QRegularExpression(u"[,\\s]+(?=\\d)"_s), Qt::SkipEmptyParts)) {
        const QRegularExpressionMatch match = each.match(part.trimmed());
        if (!match.hasMatch())
            return std::nullopt;
        const QString unit = match.captured(2);
        const qint64 scale = unit == u"h"   ? 60
                             : unit == u"d" ? 24 * 60
                             : unit == u"w" ? 7 * 24 * 60
                                            : 1;
        const qint64 total = match.captured(1).toLongLong() * scale;
        minutes.append(int(std::min<qint64>(total, std::numeric_limits<int>::max())));
    }
    if (minutes.isEmpty())
        return std::nullopt;
    return minutes;
}

QString remindersText(const QList<int> &minutes)
{
    if (minutes.isEmpty())
        return u"none"_s;
    QStringList parts;
    for (int each : minutes) {
        if (each > 0 && each % (7 * 24 * 60) == 0)
            parts.append(u"%1w"_s.arg(each / (7 * 24 * 60)));
        else if (each > 0 && each % (24 * 60) == 0)
            parts.append(u"%1d"_s.arg(each / (24 * 60)));
        else if (each > 0 && each % 60 == 0)
            parts.append(u"%1h"_s.arg(each / 60));
        else
            parts.append(u"%1m"_s.arg(each));
    }
    return parts.join(u", "_s);
}

bool readCall(const QString &text, EditOptions &options)
{
    const QString answer = text.trimmed().toLower();
    if (answer == u"on" || answer == u"yes") {
        options.video = true;
        return true;
    }
    if (answer.isEmpty() || answer == u"off" || answer == u"no") {
        options.video = false;
        return true;
    }
    // Only a link Callie knows as a call, so it reads back as one and can be taken out again.
    const QUrl link(text.trimmed());
    if (!link.isValid() || places::findCallLink(text.trimmed()) != link)
        return false;
    options.callLink = link;
    return true;
}

void Commands::edit(const QString &id, const EditOptions &options, const QString &scopeText,
                    const Done &done)
{
    const std::optional<Event> found = find(id);
    if (!found) {
        done(1);
        return;
    }
    const Event &event = *found;
    std::optional<EditScope> scope = scopeOf(scopeText);
    if (!scope) {
        done(2);
        return;
    }
    // An occurrence changed apart from its series changes alone.
    if (event.seriesId.isEmpty() || event.detached)
        scope = EditScope::ThisEvent;
    const auto mistake = [this, &done](const QString &message) {
        m_err << "callie: " << message << "\n";
        done(2);
    };

    EventEdit edit;
    edit.summary = options.title;
    edit.location = options.where;
    edit.description = options.notes;
    edit.guests = options.guests;
    edit.optionalGuests = options.optionalGuests;
    edit.videoCall = options.video;
    // A link given for the call goes in Where, as one pasted there in the app, replacing the
    // calendar's own call.
    if (options.callLink) {
        edit.location = Zoom::withMeeting(
            places::withoutCallLinks(edit.location.value_or(event.location)), *options.callLink);
        if (event.conferenceUrl.isValid())
            edit.videoCall = false;
    }

    if (options.start || options.end || options.allDay) {
        const bool allDay = options.allDay.value_or(event.allDay);
        const QDateTime wasStart = event.start.toTimeZone(m_zone);
        const QDateTime wasEnd = event.end.toTimeZone(m_zone);
        std::optional<QDateTime> start =
            options.start ? when(*options.start, wasStart.date()) : std::optional(wasStart);
        if (!start)
            return mistake(tr("could not read the start %1").arg(*options.start));
        std::optional<QDateTime> end;
        if (options.end) {
            end = when(*options.end, start->date());
            if (!end)
                return mistake(tr("could not read the end %1").arg(*options.end));
            // An all-day event's end names its last day.
            if (allDay)
                end = end->addDays(1);
        } else if (options.start) {
            // A new start keeps the length, in days for an all-day event.
            end = allDay != event.allDay ? start->addSecs(3600)
                  : allDay               ? start->addDays(wasStart.date().daysTo(wasEnd.date()))
                                         : start->addSecs(wasStart.secsTo(wasEnd));
        } else {
            end = wasEnd;
        }
        if (allDay) {
            const QDate first = start->date();
            const QDate after = end->time() == QTime(0, 0) ? end->date() : end->date().addDays(1);
            start = QDateTime(first, QTime(0, 0), m_zone);
            end = QDateTime(std::max(after, first.addDays(1)), QTime(0, 0), m_zone);
        } else if (event.allDay && !options.start) {
            // Timed now, with no start given: from nine, for an hour unless an
            // end was given.
            start = QDateTime(wasStart.date(), QTime(9, 0), m_zone);
            if (!options.end)
                end = start->addSecs(3600);
        }
        if (*end <= *start)
            return mistake(tr("the end must come after the start"));
        edit.start = *start;
        edit.end = *end;
        edit.allDay = allDay;
    }

    if (options.zone) {
        const QTimeZone zone = Times::zoneNamed(options.zone->trimmed());
        if (!zone.isValid())
            return mistake(
                tr("there is no time zone %1; try one such as Europe/Berlin").arg(*options.zone));
        if (edit.allDay.value_or(event.allDay))
            return mistake(tr("an all-day event has no time zone"));
        // The clock times stay, now in the new zone, as Google's editor does: as typed when
        // they were given, else as the event's own zone shows them.
        const QTimeZone own = Times::zoneNamed(event.zone);
        const QTimeZone was = own.isValid() ? own : m_zone;
        const bool startTyped = options.start || (event.allDay && edit.start);
        const bool endTyped = options.end || startTyped;
        const QDateTime start = startTyped ? *edit.start : event.start.toTimeZone(was);
        const QDateTime end = endTyped ? *edit.end : event.end.toTimeZone(was);
        edit.start = QDateTime(start.date(), start.time(), zone);
        edit.end = QDateTime(end.date(), end.time(), zone);
        edit.allDay = false;
    }

    if (options.remind) {
        // The calendar's own where it has them; elsewhere, Callie's default stands for them.
        if (options.remind->trimmed().compare(u"default"_s, Qt::CaseInsensitive) == 0) {
            edit.calendarReminders = true;
            edit.reminders = m_settings.reminderMinutes() < 0
                                 ? QList<int>{}
                                 : QList<int>{m_settings.reminderMinutes()};
        } else {
            const std::optional<QList<int>> minutes = remindersOf(*options.remind);
            if (!minutes)
                return mistake(tr("could not read the reminders %1; try 10m, 1h, none or default")
                                   .arg(*options.remind));
            // Google keeps five; four weeks is as far ahead as any calendar reminds.
            if (minutes->size() > 5)
                return mistake(tr("an event keeps five reminders at most"));
            if (std::ranges::any_of(*minutes, [](int m) { return m > 4 * 7 * 24 * 60; }))
                return mistake(tr("a reminder can be four weeks before at most"));
            edit.reminders = *minutes;
        }
    }

    // Said once the change is made.
    QString note;
    if (options.repeat) {
        // The repeat's days are the event's own clock's, the zone it is written in, unless it is
        // all day: as a new start or zone has it, else as the event's.
        const QTimeZone own = Times::zoneNamed(event.zone);
        const QTimeZone clock = edit.allDay.value_or(event.allDay) || !own.isValid() ? m_zone : own;
        QDate day = edit.start ? edit.start->date() : event.start.toTimeZone(clock).date();
        // A repeat counts from the start, so one on another day, such as "monthly on the 26th",
        // moves the event to the next such day, keeping its time and length.
        if (const QDate on = Repeat::dayFor(*options.repeat, day); on != day) {
            const qint64 days = day.daysTo(on);
            const auto moved = [&](const std::optional<QDateTime> &edited, const QDateTime &was) {
                return edited ? edited->addDays(days) : was.toTimeZone(clock).addDays(days);
            };
            edit.start = moved(edit.start, event.start);
            edit.end = moved(edit.end, event.end);
            note = tr("Moved to %1, where the repeat starts")
                       .arg(QLocale().toString(on, u"dddd, MMMM d"_s));
            day = on;
        }
        // A choice, or a repeat in words as the app's custom form says it.
        const std::optional<Repeat::Custom> custom = Repeat::choices().contains(*options.repeat)
                                                         ? std::nullopt
                                                         : Repeat::parse(*options.repeat, day);
        if (!Repeat::choices().contains(*options.repeat) && !custom)
            return mistake(tr("--repeat is one of %1, or a repeat such as \"every 2 weeks on mon "
                              "wed until 2027-03-01\"")
                               .arg(Repeat::choices().join(u", "_s)));
        if (event.detached)
            return mistake(
                tr("%1 was changed apart from its series, so it cannot repeat").arg(event.summary));
        if (!event.seriesId.isEmpty() && *scope == EditScope::ThisEvent)
            return mistake(tr("a repeat is for the whole series; add --scope all or following"));
        const QTimeZone zone = event.zone.isEmpty() ? m_zone : Times::zoneNamed(event.zone);
        edit.recurrence = custom ? Repeat::rule(*custom, day, edit.allDay.value_or(event.allDay),
                                                zone.isValid() ? zone : m_zone)
                                 : Repeat::rule(*options.repeat, day);
    }

    QString calendarId;
    if (options.calendar) {
        calendarId = writableCalendar(*options.calendar);
        if (calendarId.isEmpty())
            return mistake(tr("no calendar you can add to is called %1").arg(*options.calendar));
        if (calendarId == event.calendarId)
            calendarId.clear();
    }
    if (edit.isEmpty() && calendarId.isEmpty())
        return mistake(tr("nothing to change; callie edit --help lists what can be"));
    // Changed where it is, then moved, as the app does it.
    const auto finish = [this, note, done](const Outcome &outcome) {
        if (outcome.isEmpty() && !note.isEmpty())
            m_out << note << "\n";
        report(outcome, done);
    };
    const auto transfer = [this, event, calendarId, finish](const Outcome &outcome) {
        if (!outcome.isEmpty() || calendarId.isEmpty()) {
            finish(outcome);
            return;
        }
        m_source.transferEvent(event, calendarId, finish);
    };
    const auto send = [this, event, range = *scope, transfer](const EventEdit &edit) {
        if (edit.isEmpty())
            transfer({});
        else
            m_source.updateEvent(event, edit, range, transfer);
    };

    // With Zoom chosen, --video makes a Zoom meeting, its link put in Where, as the app does.
    if (edit.videoCall) {
        const QString where = edit.location.value_or(event.location);
        const bool zoom = m_zoom && m_settings.videoCallService() == u"zoom" &&
                          !m_settings.zoomAccounts().isEmpty();
        // Where that already has a Zoom meeting keeps it rather than gaining another.
        if (*edit.videoCall && zoom && Zoom::hasMeeting(where))
            edit.videoCall.reset();
        if (edit.videoCall && *edit.videoCall && zoom) {
            edit.videoCall.reset();
            const bool repeats = edit.recurrence
                                     ? !edit.recurrence->isEmpty()
                                     : !event.seriesId.isEmpty() || !event.recurrence.isEmpty();
            // Made as the Zoom account of the calendar it ends up in, as the app does.
            const QList<CalendarInfo> calendars = m_source.calendars();
            const auto calendar = std::ranges::find(
                calendars, calendarId.isEmpty() ? event.calendarId : calendarId, &CalendarInfo::id);
            m_zoom->createMeeting(
                m_zoom->accountFor(calendar == calendars.cend() ? QString() : calendar->account),
                edit.summary.value_or(event.summary), edit.start.value_or(event.start),
                edit.end.value_or(event.end), edit.allDay.value_or(event.allDay) || repeats,
                [this, edit, where, send, done](const QUrl &join, const QString &error) mutable {
                    if (!error.isEmpty()) {
                        report(Outcome(error), done);
                        return;
                    }
                    edit.location = Zoom::withMeeting(where, join);
                    send(edit);
                });
            return;
        }
        // Off takes a call link in Where too, unless a new one was just given.
        if (edit.videoCall && !*edit.videoCall && !options.callLink) {
            if (places::findCallLink(where).isValid() || (zoom && Zoom::hasMeeting(where)))
                edit.location = Zoom::withoutMeetings(places::withoutCallLinks(where));
            if (!event.conferenceUrl.isValid())
                edit.videoCall.reset();
        }
    }
    send(edit);
}

void Commands::remove(const QString &id, const QString &scopeText, const Done &done)
{
    const std::optional<Event> event = find(id);
    if (!event) {
        done(1);
        return;
    }
    const std::optional<EditScope> scope = scopeOf(scopeText);
    if (!scope || *scope == EditScope::ThisAndFollowing) {
        if (scope)
            m_err << tr("callie: delete takes --scope this or all") << "\n";
        done(2);
        return;
    }
    m_source.deleteEvent(*event, *scope == EditScope::AllEvents && !event->detached,
                         [this, done](const Outcome &outcome) { report(outcome, done); });
}

void Commands::respond(const QString &id, const QString &answer, const QString &scopeText,
                       const Done &done)
{
    static const QHash<QString, QString> kAnswers = {
        {u"yes"_s, u"accepted"_s},        {u"maybe"_s, u"tentative"_s},
        {u"no"_s, u"declined"_s},         {u"accepted"_s, u"accepted"_s},
        {u"tentative"_s, u"tentative"_s}, {u"declined"_s, u"declined"_s}};
    const QString status = kAnswers.value(answer.toLower());
    if (status.isEmpty()) {
        m_err << tr("callie: answer yes, maybe or no") << "\n";
        done(2);
        return;
    }
    const std::optional<Event> event = find(id);
    if (!event) {
        done(1);
        return;
    }
    if (!event->canRespond) {
        m_err << tr("callie: %1 has no invitation to answer").arg(event->summary) << "\n";
        done(1);
        return;
    }
    const std::optional<EditScope> scope = scopeOf(scopeText);
    if (!scope || *scope == EditScope::ThisAndFollowing) {
        if (scope)
            m_err << tr("callie: an answer takes --scope this or all") << "\n";
        done(2);
        return;
    }
    m_source.respond(*event, status, *scope == EditScope::AllEvents && !event->detached,
                     [this, done](const Outcome &outcome) { report(outcome, done); });
}

void Commands::duplicate(const QString &id, const std::optional<QString> &start, const Done &done)
{
    const std::optional<Event> event = find(id);
    if (!event) {
        done(1);
        return;
    }
    EventDraft draft;
    draft.summary = event->summary;
    draft.location = event->location;
    draft.description = event->description;
    draft.allDay = event->allDay;
    draft.start = event->start.toTimeZone(m_zone);
    draft.end = event->end.toTimeZone(m_zone);
    if (start) {
        const std::optional<QDateTime> at = when(*start, draft.start.date());
        if (!at) {
            m_err << tr("callie: could not read the start %1").arg(*start) << "\n";
            done(2);
            return;
        }
        if (draft.allDay) {
            const qint64 days = draft.start.date().daysTo(draft.end.date());
            draft.start = QDateTime(at->date(), QTime(0, 0), m_zone);
            draft.end = QDateTime(at->date().addDays(days), QTime(0, 0), m_zone);
        } else {
            draft.end = at->addSecs(draft.start.secsTo(draft.end));
            draft.start = *at;
        }
    }
    const QList<CalendarInfo> calendars = m_source.calendars();
    const bool own =
        std::any_of(calendars.cbegin(), calendars.cend(), [&event](const CalendarInfo &c) {
            return c.id == event->calendarId && c.writable;
        });
    draft.calendarId = own ? event->calendarId : writableCalendar({});
    if (draft.calendarId.isEmpty()) {
        m_err << tr("callie: no calendar can take a copy") << "\n";
        done(1);
        return;
    }
    m_source.createEvent(draft, [this, done](const Outcome &outcome) { report(outcome, done); });
}

namespace {

// Settings Callie keeps for itself rather than for the user to choose.
bool internal(const QByteArray &name)
{
    return name == "lastSeenVersion" || name == "newEventCalendar";
}

QString shown(const QMetaProperty &property, const QVariant &value)
{
    if (property.isEnumType())
        return QString::fromLatin1(property.enumerator().valueToKey(value.toInt()));
    if (value.typeId() == QMetaType::Bool)
        return value.toBool() ? u"true"_s : u"false"_s;
    return value.toString();
}

std::optional<QVariant> parsed(const QMetaProperty &property, const QString &text)
{
    if (property.isEnumType()) {
        bool ok = false;
        const int value = property.enumerator().keyToValue(text.toLatin1().constData(), &ok);
        return ok ? std::optional<QVariant>(value) : std::nullopt;
    }
    switch (property.typeId()) {
    case QMetaType::Bool: {
        static const QStringList yes = {u"true"_s, u"on"_s, u"yes"_s, u"1"_s};
        static const QStringList no = {u"false"_s, u"off"_s, u"no"_s, u"0"_s};
        if (yes.contains(text.toLower()))
            return true;
        if (no.contains(text.toLower()))
            return false;
        return std::nullopt;
    }
    case QMetaType::Int: {
        bool ok = false;
        const int value = text.toInt(&ok);
        return ok ? std::optional<QVariant>(value) : std::nullopt;
    }
    default: return QVariant(text);
    }
}

} // namespace

QStringList Commands::settingNames(const Settings &settings)
{
    const QMetaObject *meta = settings.metaObject();
    QStringList names;
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QMetaProperty property = meta->property(i);
        if (property.isWritable() && !internal(property.name()))
            names << QString::fromLatin1(property.name());
    }
    return names;
}

int Commands::settings(Settings &settings, QTextStream &out, QTextStream &err, const QString &name,
                       const std::optional<QString> &value)
{
    const QMetaObject *meta = settings.metaObject();
    QStringList names;
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QMetaProperty property = meta->property(i);
        if (!property.isWritable() || internal(property.name()))
            continue;
        names << QString::fromLatin1(property.name());
        if (name.isEmpty())
            out << property.name() << "\t" << shown(property, property.read(&settings)) << "\n";
    }
    if (name.isEmpty())
        return 0;
    if (!names.contains(name)) {
        err << tr("callie: no setting is called %1; callie settings lists them").arg(name) << "\n";
        return 2;
    }
    const QMetaProperty property = meta->property(meta->indexOfProperty(name.toLatin1()));
    if (value) {
        // Some settings move others along, as working hours do, so all are kept.
        QList<std::pair<QMetaProperty, QVariant>> before;
        for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
            if (meta->property(i).isWritable())
                before.append({meta->property(i), meta->property(i).read(&settings)});
        }
        const std::optional<QVariant> wanted = parsed(property, *value);
        // A setter that refuses, clamps or replaces a value keeps something
        // other than what was asked, so everything is put back and it is refused.
        if (!wanted || !property.write(&settings, *wanted) ||
            shown(property, property.read(&settings)) != shown(property, *wanted)) {
            // Twice, since putting one back can move another again.
            for (int pass = 0; pass < 2; ++pass) {
                for (const auto &[setting, was] : before)
                    setting.write(&settings, was);
            }
            err << tr("callie: %1 cannot be %2").arg(name, *value) << "\n";
            return 2;
        }
    }
    if (!value)
        out << name << "\t" << shown(property, property.read(&settings)) << "\n";
    return 0;
}

int Commands::importFile(CalendarSource &calendars, LocalCalendars &local, const QString &path,
                         const QString &calendar, QTextStream &out, QTextStream &err)
{
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        err << (path.isEmpty() ? tr("usage: callie import <file.ics> [--calendar <name>]")
                               : QStringLiteral("callie: %1: %2").arg(path, file.errorString()))
            << "\n";
        return path.isEmpty() ? 2 : 1;
    }
    QString error;
    const QByteArray data = file.readAll();
    if (ics::parse(data, &error).isEmpty()) {
        err << QStringLiteral("callie: %1: %2\n")
                   .arg(path, error.isEmpty() ? tr("no events in it") : error);
        return 1;
    }
    // Named, it can be anywhere; unnamed, only on this computer.
    QList<CalendarInfo> found;
    for (const CalendarInfo &each :
         calendar.isEmpty() ? local.calendars() : calendars.calendars()) {
        if (each.writable && (calendar.isEmpty() || each.id == calendar ||
                              each.displayName.compare(calendar, Qt::CaseInsensitive) == 0))
            found.append(each);
    }
    if (!calendar.isEmpty() && found.isEmpty()) {
        err << tr("callie: no calendar that takes events is called %1").arg(calendar) << "\n";
        return 1;
    }
    if (found.size() > 1) {
        QStringList names;
        for (const CalendarInfo &each : found)
            names << (calendar.isEmpty() ? each.displayName : each.id);
        err << tr("callie: which calendar? Give one with --calendar: %1").arg(names.join(u", "_s))
            << "\n";
        return 2;
    }
    QString id = found.isEmpty() ? QString() : found.first().id;
    QString name = found.isEmpty() ? QFileInfo(path).completeBaseName() : found.first().displayName;
    CalendarSource *into = &calendars;
    if (id.isEmpty()) {
        if ((id = local.create(name, {}, &error)).isEmpty()) {
            err << QStringLiteral("callie: %1\n").arg(error);
            return 1;
        }
        into = &local;
    }
    std::optional<std::pair<int, QString>> result;
    QEventLoop waiting;
    into->importEvents(id, data, [&result, &waiting](int count, const QString &failed) {
        result = {count, failed};
        waiting.quit();
    });
    if (!result)
        waiting.exec();
    const auto &[added, failed] = *result;
    if (!failed.isEmpty()) {
        if (added > 0)
            err << (added == 1 ? tr("callie: 1 event went in before this:")
                               : tr("callie: %1 events went in before this:").arg(added))
                << "\n";
        err << QStringLiteral("callie: %1\n").arg(failed);
        return 1;
    }
    out << (added == 1 ? tr("Added 1 event to %1.").arg(name)
                       : tr("Added %1 events to %2.").arg(added).arg(name))
        << "\n";
    return 0;
}

int Commands::removeCalendar(LocalCalendars &local, CalDavSource &caldav, const QString &calendar,
                             bool yes, QTextStream *answers, QTextStream &out, QTextStream &err)
{
    QList<CalendarInfo> found;
    for (const CalendarInfo &each : local.calendars() + caldav.calendars()) {
        if (each.id == calendar || each.displayName.compare(calendar, Qt::CaseInsensitive) == 0)
            found << each;
    }
    if (found.size() != 1) {
        QStringList ids;
        for (const CalendarInfo &each : std::as_const(found))
            ids << each.id;
        err << (found.isEmpty() ? tr("callie: no calendar here or on a CalDAV server is called %1")
                                      .arg(calendar)
                                : tr("callie: more than one calendar is called %1; give its id: %2")
                                      .arg(calendar, ids.join(u", "_s)))
            << "\n";
        return found.isEmpty() ? 1 : 2;
    }
    const CalendarInfo target = found.first();
    QString error;
    if (!target.id.startsWith(u"caldav:")) {
        if (!local.remove(target.id, &error)) {
            err << QStringLiteral("callie: %1\n").arg(error);
            return 1;
        }
        out << tr("Moved %1 to the trash.").arg(target.displayName) << "\n";
        return 0;
    }
    // The server keeps no copy, so someone says yes first.
    const QString question = tr("Delete %1 and its events on the server of %2? This cannot be "
                                "undone.")
                                 .arg(target.displayName, target.account);
    if (!yes && !answers) {
        err << tr("callie: %1 Run it again with --yes to go ahead.").arg(question) << "\n";
        return 1;
    }
    if (!yes) {
        err << question << tr(" [y/N] ");
        err.flush();
        const QString answer = answers->readLine().trimmed().toLower();
        if (answer != u"y" && answer != u"yes")
            return 1;
    }
    std::optional<QString> failed;
    QEventLoop waiting;
    caldav.removeCalendar(target.id, [&failed, &waiting](const QString &problem) {
        failed = problem;
        waiting.quit();
    });
    if (!failed)
        waiting.exec();
    if (!failed->isEmpty()) {
        err << QStringLiteral("callie: %1\n").arg(*failed);
        return 1;
    }
    out << tr("Deleted %1 on its server.").arg(target.displayName) << "\n";
    return 0;
}

int Commands::exportCalendar(const QString &calendar, const QString &file)
{
    if (calendar.isEmpty()) {
        m_err << tr("usage: callie export <calendar> [file.ics]") << "\n";
        return 2;
    }
    QList<CalendarInfo> found;
    for (const CalendarInfo &each : m_source.calendars()) {
        if (each.id == calendar || each.displayName.compare(calendar, Qt::CaseInsensitive) == 0)
            found.append(each);
    }
    if (found.size() != 1) {
        QStringList ids;
        for (const CalendarInfo &each : std::as_const(found))
            ids << each.id;
        m_err << (found.isEmpty() ? tr("callie: no calendar is called %1").arg(calendar)
                                  : tr("callie: more than one calendar is called %1; give its "
                                       "id: %2")
                                        .arg(calendar, ids.join(u", "_s)))
              << "\n";
        return found.isEmpty() ? 1 : 2;
    }
    QString error;
    const QByteArray data = m_source.exportEvents(found.first().id, {}, &error);
    if (data.isEmpty()) {
        m_err << QStringLiteral("callie: %1\n").arg(error);
        return 1;
    }
    if (file.isEmpty() || file == u"-") {
        m_out << QString::fromUtf8(data);
        return 0;
    }
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        m_err << QStringLiteral("callie: %1: %2\n").arg(file, out.errorString());
        return 1;
    }
    m_out << tr("Saved %1 to %2.").arg(found.first().displayName, file) << "\n";
    return 0;
}

int Commands::calendarLook(const QString &action, const QString &calendar, const QString &value)
{
    static const QStringList kActions = {u"hide"_s, u"show"_s, u"rename"_s, u"color"_s, u"reset"_s};
    const QColor color = QColor::fromString(value);
    if (!kActions.contains(action) || calendar.isEmpty()) {
        m_err << tr("usage: callie calendars [new <name> | remove <calendar> | hide | show | "
                    "reset <calendar> | rename <calendar> <name> | color <calendar> <color>]")
              << "\n";
        return 2;
    }
    if (action == u"color" && !color.isValid()) {
        m_err << tr("callie: %1 is not a color; try #e86a92").arg(value) << "\n";
        return 2;
    }
    const QList<CalendarInfo> calendars = m_source.calendars();
    // An id names one calendar; a name may be shared across accounts.
    QList<CalendarInfo> found;
    for (const CalendarInfo &c : calendars) {
        if (c.id == calendar) {
            found = {c};
            break;
        }
        if (c.displayName.compare(calendar, Qt::CaseInsensitive) == 0)
            found.append(c);
    }
    if (found.isEmpty()) {
        m_err << tr("callie: no calendar is called %1").arg(calendar) << "\n";
        return 1;
    }
    if (found.size() > 1) {
        QStringList ids;
        for (const CalendarInfo &c : found)
            ids << c.id;
        m_err << tr("callie: more than one calendar is called %1; give its id: %2")
                     .arg(calendar, ids.join(u", "_s))
              << "\n";
        return 2;
    }
    const QString id = found.first().id;
    if (action == u"hide" || action == u"show")
        m_settings.setCalendarVisible(id, action == u"show");
    else if (action == u"rename")
        m_settings.setCalendarName(id, value);
    else if (action == u"color")
        m_settings.setCalendarColor(id, color);
    else
        m_settings.resetCalendarLook(id);
    return 0;
}

int Commands::renameAccount(const QString &account, const QString &name)
{
    const QList<CalendarInfo> calendars = m_source.calendars();
    const auto known = [&calendars](const QString &key) {
        return std::ranges::any_of(calendars,
                                   [&key](const CalendarInfo &c) { return c.account == key; });
    };
    // A Microsoft account goes by its address too, unless a Google one has it.
    const QString key = known(account) ? account : u"microsoft:"_s + account;
    if (!known(key)) {
        m_err << tr("callie: no account is called %1; callie accounts lists them").arg(account)
              << "\n";
        return 1;
    }
    m_settings.setAccountName(key, name);
    return 0;
}

} // namespace callie::cli
