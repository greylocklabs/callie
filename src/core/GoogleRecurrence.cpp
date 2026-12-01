#include "callie/GoogleRecurrence.h"

#include "callie/Logging.h"
#include "callie/Times.h"

#include <KCalendarCore/ICalFormat>
#include <KCalendarCore/Recurrence>
#include <KCalendarCore/RecurrenceRule>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

using namespace Qt::StringLiterals;

namespace callie {

namespace {

/// Where an occurrence of a series originally started, for matching it with
/// the exception that cancels or moves it.
QString occurrenceKey(const QString &seriesId, const GoogleEventTime &time)
{
    return seriesId + u'|' +
           (time.isAllDay() ? time.date.toString(Qt::ISODate)
                            : time.dateTime.toUTC().toString(Qt::ISODate));
}

/// Google's id for one occurrence of a series: the series id and the
/// occurrence's original start, as a UTC basic time or a date. A series split
/// off with "this and following" has an id ending in _R and its first start,
/// but its occurrences are still named after the original series.
QString instanceId(const QString &seriesId, const QDateTime &start, bool allDay)
{
    static const QRegularExpression split(u"_R\\d{8}(T\\d{6}Z?)?$"_s);
    return QString(seriesId).remove(split) + u'_' +
           (allDay ? start.date().toString(u"yyyyMMdd"_s)
                   : start.toUTC().toString(u"yyyyMMdd'T'HHmmss'Z'"_s));
}

QString occurrenceKey(const QString &seriesId, const QDateTime &start, bool allDay)
{
    return seriesId + u'|' +
           (allDay ? start.date().toString(Qt::ISODate) : start.toUTC().toString(Qt::ISODate));
}

/// Parses the values of an RDATE or EXDATE line, with its TZID or VALUE=DATE
/// parameter, into the recurrence.
void addDates(KCalendarCore::Recurrence &recurrence, const QString &line, bool exclude,
              const QTimeZone &seriesZone)
{
    const qsizetype colon = line.indexOf(u':');
    if (colon < 0)
        return;
    const QStringList params = line.left(colon).split(u';').mid(1);
    QTimeZone zone = seriesZone;
    bool dateOnly = false;
    for (const QString &param : params) {
        if (param.startsWith(QLatin1String("TZID=")))
            zone = Times::zoneNamed(param.mid(5));
        else if (param == QLatin1String("VALUE=DATE"))
            dateOnly = true;
    }

    for (const QString &value : line.mid(colon + 1).split(u',')) {
        if (dateOnly || value.size() == 8) {
            const QDate date = QDate::fromString(value, QStringLiteral("yyyyMMdd"));
            exclude ? recurrence.addExDate(date) : recurrence.addRDate(date);
            continue;
        }
        const bool utc = value.endsWith(u'Z');
        QDateTime dateTime = QDateTime::fromString(utc ? value.chopped(1) : value,
                                                   QStringLiteral("yyyyMMdd'T'HHmmss"));
        dateTime.setTimeZone(utc || !zone.isValid() ? QTimeZone::UTC : zone);
        exclude ? recurrence.addExDateTime(dateTime) : recurrence.addRDateTime(dateTime);
    }
}

/// Builds the series' recurrence. Returns false when no line could be used.
bool buildRecurrence(KCalendarCore::Recurrence &recurrence, const GoogleEvent &series,
                     const QDateTime &start, bool allDay)
{
    KCalendarCore::ICalFormat format;
    bool usable = false;
    for (const QString &line : series.recurrence) {
        const qsizetype colon = line.indexOf(u':');
        const QString name = line.left(colon).section(u';', 0, 0).toUpper();
        if (name == QLatin1String("RRULE") || name == QLatin1String("EXRULE")) {
            auto *rule = new KCalendarCore::RecurrenceRule;
            if (!format.fromString(rule, line.mid(colon + 1))) {
                qCInfo(lcSync) << "skipping unreadable recurrence rule in" << series.id;
                delete rule;
                continue;
            }
            name == QLatin1String("RRULE") ? recurrence.addRRule(rule) : recurrence.addExRule(rule);
            usable = usable || name == QLatin1String("RRULE");
        } else if (name == QLatin1String("RDATE") || name == QLatin1String("EXDATE")) {
            addDates(recurrence, line, name == QLatin1String("EXDATE"), start.timeZone());
            usable = usable || name == QLatin1String("RDATE");
        }
    }
    // Rules take their start from the recurrence, so it is set last.
    recurrence.setStartDateTime(start, allDay);
    return usable;
}

Event toEvent(const GoogleEvent &source, const QTimeZone &viewZone)
{
    Event event;
    event.uid = source.recurringEventId.isEmpty() ? source.id : source.recurringEventId;
    event.summary = source.summary;
    event.description = source.description;
    event.location = source.location;
    event.conferenceUrl = source.conferenceUrl;
    event.webUrl = source.htmlLink;
    event.declined = source.responseStatus == u"declined";
    event.responseStatus = source.responseStatus;
    event.eventId = source.id;
    event.seriesId = source.recurringEventId;
    // Google keeps an occurrence changed on its own as an exception of its own.
    event.detached = !source.recurringEventId.isEmpty();
    bool invited = false;
    for (const QJsonValue &attendee : QJsonDocument::fromJson(source.attendees).array()) {
        // Rooms and other resources answer for themselves and are not people.
        if (attendee[u"resource"].toBool())
            continue;
        const Guest guest{
            .email = attendee[u"email"].toString(),
            .name = attendee[u"displayName"].toString(),
            .response = attendee[u"responseStatus"].toString(u"needsAction"_s),
            .organizer = attendee[u"organizer"].toBool(),
            .self = attendee[u"self"].toBool(),
            .optional = attendee[u"optional"].toBool(),
        };
        if (guest.self)
            invited = true;
        else if (!guest.email.isEmpty())
            event.attendees.append(guest.email);
        if (guest.organizer)
            event.guests.prepend(guest);
        else
            event.guests.append(guest);
    }
    // Calendar access is checked by the source; this is what the event allows.
    event.canEdit = source.attendees.isEmpty() || source.organizerSelf || source.guestsCanModify;
    event.canRespond = invited && !source.organizerSelf;
    event.workPlace = source.eventType == u"workingLocation";
    event.reminders = source.reminders;
    event.remindersKnown = true;
    event.zone = source.start.timeZone;
    event.allDay = source.start.isAllDay();
    if (event.allDay) {
        event.start = QDateTime(source.start.date, QTime(0, 0), viewZone);
        // Google's end date is exclusive; a missing one means a single day.
        const QDate end =
            source.end.date.isValid() ? source.end.date : source.start.date.addDays(1);
        event.end = QDateTime(end, QTime(0, 0), viewZone);
    } else {
        event.start = source.start.dateTime;
        event.end = source.end.dateTime.isValid() ? source.end.dateTime : source.start.dateTime;
    }
    if (!source.recurringEventId.isEmpty()) {
        event.recurrenceId = source.originalStart.isAllDay()
                                 ? QDateTime(source.originalStart.date, QTime(0, 0), viewZone)
                                 : source.originalStart.dateTime;
    }
    return event;
}

bool overlaps(const Event &event, const QDateTime &from, const QDateTime &to)
{
    if (event.start == event.end)
        return event.start >= from && event.start < to;
    return event.start < to && event.end > from;
}

} // namespace

bool buildGoogleRecurrence(KCalendarCore::Recurrence &recurrence, const GoogleEvent &series,
                           const QDateTime &start, bool allDay)
{
    return buildRecurrence(recurrence, series, start, allDay);
}

QList<Event> expandGoogleEvents(const QList<GoogleEvent> &events, const QDateTime &from,
                                const QDateTime &to, const QTimeZone &viewZone)
{
    QSet<QString> replaced;
    // A moved occurrence still repeats by its series' rule.
    QHash<QString, QStringList> rules;
    for (const GoogleEvent &event : events) {
        if (!event.recurringEventId.isEmpty())
            replaced.insert(occurrenceKey(event.recurringEventId, event.originalStart));
        else if (!event.recurrence.isEmpty())
            rules.insert(event.id, event.recurrence);
    }

    QList<Event> result;
    for (const GoogleEvent &source : events) {
        if (source.isCancelled())
            continue;
        Event base = toEvent(source, viewZone);
        base.recurrence = source.recurringEventId.isEmpty() ? source.recurrence
                                                            : rules.value(source.recurringEventId);
        if (!base.start.isValid())
            continue;

        if (source.recurrence.isEmpty() || !source.recurringEventId.isEmpty()) {
            if (overlaps(base, from, to))
                result.append(base);
            continue;
        }

        // All-day series recur on dates, so they expand in the view's zone;
        // timed series expand in the organizer's zone so DST shifts follow it.
        const QDateTime seriesStart = base.allDay ? base.start : source.start.dateTime;
        KCalendarCore::Recurrence recurrence;
        if (!buildRecurrence(recurrence, source, seriesStart, base.allDay)) {
            if (overlaps(base, from, to))
                result.append(base);
            continue;
        }

        const qint64 duration = base.start.secsTo(base.end);
        const QList<QDateTime> starts = recurrence.timesInInterval(from.addSecs(-duration), to);
        for (const QDateTime &start : starts) {
            if (replaced.contains(occurrenceKey(source.id, start, base.allDay)))
                continue;
            Event occurrence = base;
            occurrence.start = base.allDay ? QDateTime(start.date(), QTime(0, 0), viewZone) : start;
            occurrence.end = base.allDay
                                 ? QDateTime(start.date().addDays(base.start.daysTo(base.end)),
                                             QTime(0, 0), viewZone)
                                 : start.addSecs(duration);
            occurrence.recurrenceId = occurrence.start;
            occurrence.seriesId = source.id;
            occurrence.eventId = instanceId(source.id, start, base.allDay);
            if (overlaps(occurrence, from, to))
                result.append(occurrence);
        }
    }
    return result;
}

std::optional<QDateTime> seriesEnd(const GoogleEvent &series)
{
    const bool allDay = series.start.isAllDay();
    const QDateTime start =
        allDay ? QDateTime(series.start.date, QTime(0, 0), QTimeZone::UTC) : series.start.dateTime;
    const QDateTime end =
        allDay ? QDateTime(series.end.date, QTime(0, 0), QTimeZone::UTC) : series.end.dateTime;
    if (!start.isValid())
        return std::nullopt;
    KCalendarCore::Recurrence recurrence;
    if (!buildRecurrence(recurrence, series, start, allDay))
        return (end.isValid() ? end : start).toUTC();
    if (recurrence.duration() == -1)
        return std::nullopt;
    QDateTime last = recurrence.endDateTime();
    if (!last.isValid())
        return std::nullopt;
    // An UNTIL can fall between occurrences.
    if (!recurrence.recursAt(last)) {
        const QDateTime before = recurrence.getPreviousDateTime(last);
        if (before.isValid())
            last = before;
    }
    return last.addSecs(end.isValid() ? std::max<qint64>(0, start.secsTo(end)) : 0).toUTC();
}

QList<QDate> excludedDays(const GoogleEvent &series, const QTimeZone &zone)
{
    const QTimeZone own =
        series.start.timeZone.isEmpty() ? zone : QTimeZone(series.start.timeZone.toUtf8());
    KCalendarCore::Recurrence recurrence;
    for (const QString &line : series.recurrence) {
        if (line.section(u':', 0, 0).section(u';', 0, 0).toUpper() == u"EXDATE")
            addDates(recurrence, line, true, own);
    }
    QList<QDate> days = recurrence.exDates();
    for (const QDateTime &time : recurrence.exDateTimes())
        days.append(time.toTimeZone(zone).date());
    return days;
}

SplitRecurrence splitRecurrence(const GoogleEvent &series, const QDateTime &at)
{
    const bool allDay = series.start.isAllDay();
    // An all-day series' UNTIL is a date, a timed one's a UTC time.
    const QString until = allDay ? at.date().addDays(-1).toString(u"yyyyMMdd"_s)
                                 : at.addSecs(-1).toUTC().toString(u"yyyyMMdd'T'HHmmss'Z'"_s);
    // Occurrences of `rule` alone before `at`, which a count no longer has to
    // cover: a count includes those EXDATE later removed, and no RDATE.
    const auto passed = [&](const QString &rule) {
        const QTimeZone zone = series.start.timeZone.isEmpty()
                                   ? at.timeZone()
                                   : QTimeZone(series.start.timeZone.toUtf8());
        const QDateTime start = allDay ? QDateTime(series.start.date, QTime(0, 0), at.timeZone())
                                       : series.start.dateTime.toTimeZone(zone);
        GoogleEvent alone = series;
        alone.recurrence = {rule};
        KCalendarCore::Recurrence recurrence;
        buildRecurrence(recurrence, alone, start, allDay);
        return int(recurrence.timesInInterval(start, at.addSecs(-1)).size());
    };

    SplitRecurrence split;
    for (const QString &line : series.recurrence) {
        if (!line.startsWith(u"RRULE:"_s, Qt::CaseInsensitive)) {
            split.before.append(line);
            split.after.append(line);
            continue;
        }
        QStringList parts;
        int count = 0;
        QString ends;
        for (const QString &part : line.mid(6).split(u';', Qt::SkipEmptyParts)) {
            const QString name = part.section(u'=', 0, 0).toUpper();
            if (name == u"COUNT")
                count = part.section(u'=', 1).toInt();
            else if (name == u"UNTIL")
                ends = part;
            else
                parts.append(part);
        }
        const QString rule = u"RRULE:"_s + parts.join(u';');
        split.before.append(rule + u";UNTIL="_s + until);
        if (count > 0)
            split.after.append(rule + u";COUNT="_s +
                               QString::number(std::max(1, count - passed(line))));
        else if (!ends.isEmpty())
            split.after.append(rule + u';' + ends);
        else
            split.after.append(rule);
    }
    return split;
}

} // namespace callie
