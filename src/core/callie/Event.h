#pragma once

#include <QColor>
#include <QDateTime>
#include <QJsonObject>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace callie {

/// Someone invited to an event, with their answer: "accepted", "tentative",
/// "declined" or "needsAction".
struct Guest
{
    QString email;
    QString name;
    QString response;
    bool organizer = false;
    bool self = false;
    /// Invited without being needed there.
    bool optional = false;

    friend bool operator==(const Guest &, const Guest &) = default;
};

/// One occurrence of a calendar entry, already expanded from any recurrence
/// rule. `recurrenceId` distinguishes occurrences sharing a `uid`.
struct Event
{
    Q_GADGET
    Q_PROPERTY(QString uid MEMBER uid)
    Q_PROPERTY(QString summary MEMBER summary)
    Q_PROPERTY(QDateTime start MEMBER start)
    Q_PROPERTY(QDateTime end MEMBER end)
    Q_PROPERTY(bool allDay MEMBER allDay)
    Q_PROPERTY(QString location MEMBER location)
    Q_PROPERTY(QUrl conferenceUrl MEMBER conferenceUrl)
    Q_PROPERTY(QUrl joinUrl READ joinUrl)
    Q_PROPERTY(QUrl webUrl MEMBER webUrl)
    Q_PROPERTY(QColor color MEMBER color)
    Q_PROPERTY(bool declined MEMBER declined)

public:
    QString uid;
    QDateTime recurrenceId;
    QString calendarId;
    QString summary;
    QString description;
    QString location;
    /// The provider's own video call, which the editor's "Video call" turns on and off.
    QUrl conferenceUrl;
    /// The event's page on its provider's website, such as Google Calendar's, where it has one.
    QUrl webUrl;
    QDateTime start;
    QDateTime end;
    bool allDay = false;
    /// The IANA zone the event was written in, whatever zone `start` is shown
    /// in; a repeating event repeats on its clock. Empty when unknown.
    QString zone;
    QColor color;
    /// The user was invited and said no.
    bool declined = false;
    /// The user's answer: "accepted", "tentative", "declined", "needsAction",
    /// or empty when they are not an invited guest.
    QString responseStatus;
    /// The other guests' email addresses.
    QStringList attendees;
    /// Everyone invited, the user included, organizer first.
    QList<Guest> guests;
    /// The repeat rule of the series it belongs to, as RFC 5545 lines; empty
    /// for an event that does not repeat.
    QStringList recurrence;
    /// The source's id for this one occurrence, and for the series it belongs
    /// to (empty for a one-off event), which actions on it need.
    QString eventId;
    QString seriesId;
    /// An occurrence changed on its own, apart from its series: what is done to
    /// it is done to it alone, never to the series.
    bool detached = false;
    /// Whether the user may change or delete it, and answer the invitation.
    bool canEdit = false;
    bool canRespond = false;
    /// Minutes before the start to remind. Only when `remindersKnown` is the
    /// list the source's own, so an empty one means no reminders; otherwise
    /// Callie's default applies.
    QList<int> reminders;
    bool remindersKnown = false;
    /// Where the user works that day, such as Google's "Home" or "Office",
    /// rather than an event: shown with the day, not in it.
    bool workPlace = false;

    /// The call Join opens: the provider's own web link, else the first call
    /// link in the place or notes, such as a Zoom link pasted into an invitation.
    [[nodiscard]] QUrl joinUrl() const;
    /// Its own fields, under the names the app's event model gives them, for debugging.
    [[nodiscard]] QJsonObject toJson() const;

    /// Where an overlapping event sits, filled in by the view model: in column
    /// `lane` of the `laneCount` its overlapping events share, stepped in by
    /// `depth` over earlier events of that column whose titles show above it.
    int depth = 0;
    int lane = 0;
    int laneCount = 1;
    /// Minutes from the start until the next event that would sit under this one begins, which a
    /// block drawn taller than its event may grow into; -1 when nothing follows. An event that
    /// starts as the one above it ends has no more room than its own length.
    int roomMinutes = -1;

    [[nodiscard]] bool isValid() const { return !uid.isEmpty() && start.isValid(); }
};

} // namespace callie

Q_DECLARE_METATYPE(callie::Event)
