#include "callie/Event.h"

#include "callie/Places.h"

#include <QJsonArray>

using namespace Qt::StringLiterals;

namespace callie {

QUrl Event::joinUrl() const
{
    // A call link typed in Where is the call that was meant, ahead of one the provider made.
    if (const QUrl typed = places::findCallLink(location); typed.isValid())
        return typed;
    // The provider's link comes from whoever sent the invitation, so only a web
    // link is opened, never a file or share.
    if (conferenceUrl.isValid() &&
        (conferenceUrl.scheme() == u"https" || conferenceUrl.scheme() == u"http"))
        return conferenceUrl;
    return places::findCallLink(description);
}

QJsonObject Event::toJson() const
{
    // In UTC with milliseconds, as JavaScript writes a date.
    const auto time = [](const QDateTime &at) {
        return at.isValid() ? QJsonValue(at.toUTC().toString(Qt::ISODateWithMs)) : QJsonValue();
    };
    QJsonArray guestList;
    for (const Guest &guest : guests)
        guestList.append(QJsonObject{{u"email"_s, guest.email},
                                     {u"name"_s, guest.name.isEmpty() ? guest.email : guest.name},
                                     {u"response"_s, guest.response},
                                     {u"organizer"_s, guest.organizer},
                                     {u"self"_s, guest.self},
                                     {u"optional"_s, guest.optional}});
    QJsonArray minutes;
    for (const int each : reminders)
        minutes.append(each);
    return {{u"uid"_s, uid},
            {u"eventId"_s, eventId},
            {u"seriesId"_s, seriesId},
            {u"calendarId"_s, calendarId},
            {u"recurrenceId"_s, time(recurrenceId)},
            {u"summary"_s, summary},
            {u"location"_s, location},
            {u"description"_s, description},
            {u"start"_s, time(start)},
            {u"end"_s, time(end)},
            {u"allDay"_s, allDay},
            {u"zone"_s, zone},
            {u"recurrence"_s, QJsonArray::fromStringList(recurrence)},
            {u"detached"_s, detached},
            {u"response"_s, responseStatus},
            {u"declined"_s, declined},
            {u"attendees"_s, QJsonArray::fromStringList(attendees)},
            {u"guests"_s, guestList},
            {u"reminders"_s, minutes},
            {u"remindersKnown"_s, remindersKnown},
            {u"conferenceUrl"_s, conferenceUrl.toString()},
            {u"joinUrl"_s, joinUrl().toString()},
            {u"webUrl"_s, webUrl.toString()},
            {u"calendarColor"_s, color.isValid() ? color.name() : QString()},
            {u"canEdit"_s, canEdit},
            {u"canRespond"_s, canRespond}};
}

} // namespace callie
