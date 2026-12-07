#pragma once

#include "Event.h"
#include "EventEdit.h"
#include "QuickAdd.h"

#include <KCalendarCore/Event>

#include <QByteArray>
#include <QByteArrayView>
#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QTimeZone>

#include <optional>

/// iCalendar (RFC 5545) events, as kept in .ics files: reading and writing
/// them, expanding a series into occurrences, and making the changes Callie
/// offers to one. A "group" is one UID's events: the series, or a one-off,
/// and the occurrences changed on their own.
namespace callie {
struct GoogleEvent;
}

namespace callie::ics {

using Group = QList<KCalendarCore::Event::Ptr>;

/// An event's page on its provider's website, kept on events from Microsoft, which
/// Event::webUrl takes it from on calendars whose webLinks is set.
inline const QByteArray kWebLinkProperty = QByteArrayLiteral("X-CALLIE-WEB-LINK");
/// Marks an event whose alarms are all its reminders, as one Outlook told or one whose reminders
/// were set here, so a provider that keeps its own default is told even when there are none.
inline const QByteArray kRemindersProperty = QByteArrayLiteral("X-CALLIE-REMINDERS");

/// A file name for saving `name` as .ics, such as "book-club.ics": letters in any script stay and
/// the rest become dashes.
[[nodiscard]] QString fileNameFor(const QString &name);

/// The VEVENTs in iCalendar text, or empty with `error` set when it cannot
/// be read. Other components, such as to-dos, are left out.
[[nodiscard]] Group parse(QByteArrayView text, QString *error = nullptr);

/// One VCALENDAR holding `events`, with the time zones they use.
[[nodiscard]] QByteArray write(const Group &events);

/// `file` with the events of `uid` swapped for `events`, keeping everything
/// else in it, such as other events and to-dos. Empty when nothing is left.
[[nodiscard]] QByteArray replaced(QByteArrayView file, const QString &uid, const Group &events);

/// `events` split by UID, keeping their order.
[[nodiscard]] QList<Group> byUid(const Group &events);

/// Google's events as iCalendar ones, for export: a canceled occurrence
/// becomes an EXDATE of its series, a changed one keeps its RECURRENCE-ID.
[[nodiscard]] Group fromGoogle(const QList<GoogleEvent> &events);

/// One event as Google's events.import takes it, with the occurrences of its
/// series the file changes. Google takes no RECURRENCE-ID, so each of those is
/// patched once the series is in, found by the start it would have had.
struct GoogleImport
{
    struct Occurrence
    {
        QDateTime start;
        bool allDay = false;
        QJsonObject fields;
    };
    QJsonObject event;
    QList<Occurrence> changed;
};

/// `events` as Google's events.import takes them. A canceled occurrence is
/// an EXDATE; a changed one whose series is not in the file goes as an event
/// of its own.
[[nodiscard]] QList<GoogleImport> toGoogle(const Group &events);

/// What expanding a calendar's events needs to know about the calendar.
struct Calendar
{
    QString id;
    QColor color;
    bool writable = false;
    /// The user's address, which picks out their own answer to invitations.
    QString self = {};
    /// Whether its events' kWebLinkProperty is to be trusted; see VdirSource::Folder.
    bool webLinks = false;
};

/// The occurrences of one group overlapping [from, to), with all-day events
/// starting at midnight in `viewZone`.
[[nodiscard]] QList<Event> expand(const Group &group, const Calendar &calendar,
                                  const QDateTime &from, const QDateTime &to,
                                  const QTimeZone &viewZone);

/// A new event from a draft, with `uid` as its UID.
[[nodiscard]] KCalendarCore::Event::Ptr fromDraft(const EventDraft &draft, const QString &uid);

/// The group after a change, or nothing when the change cannot be made, with
/// `error` saying why. An empty group means the event is gone.
struct Changed
{
    Group group;
    /// A new series split off by a change to this and following occurrences.
    Group split = {};
};

[[nodiscard]] std::optional<Changed> remove(const Group &group, const Event &occurrence,
                                            bool wholeSeries, QString *error);
[[nodiscard]] std::optional<Changed> move(const Group &group, const Event &occurrence,
                                          const QDateTime &start, const QDateTime &end,
                                          bool wholeSeries, QString *error);
/// `newUid` names the series a ThisAndFollowing change splits off.
[[nodiscard]] std::optional<Changed> update(const Group &group, const Event &occurrence,
                                            const EventEdit &edit, EditScope scope,
                                            const QString &newUid, QString *error);
/// Makes `self` the organizer of each event in `group` given guests not in
/// `before` and with no organizer yet, and one of its guests, as a CalDAV
/// server needs before it sends the others invitations.
void takeOrganizer(Group &group, const Group &before, const QString &self);

/// Sets the user's answer, "accepted", "tentative" or "declined", as the
/// guest `self`.
[[nodiscard]] std::optional<Changed> respond(const Group &group, const Event &occurrence,
                                             const QString &status, bool wholeSeries,
                                             const QString &self, QString *error);

} // namespace callie::ics
