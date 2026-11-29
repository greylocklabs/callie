#pragma once

#include "Event.h"
#include "EventEdit.h"
#include "Outcome.h"
#include "QuickAdd.h"

#include <QDate>
#include <QDateTime>
#include <QFuture>
#include <QObject>
#include <QString>
#include <QTimeZone>

#include <functional>

namespace callie {

/// Metadata for one calendar within a source (e.g. one of several Google
/// calendars on an account).
struct CalendarInfo
{
    QString id;
    QString displayName;
    QColor color;
    bool writable = false;
    /// Shown by the provider's own choice, such as Google's "show in my list";
    /// Callie only uses it to decide whether a calendar starts shown.
    bool enabled = true;
    /// The account the calendar belongs to, for grouping; empty if there is one.
    QString account = {};
    /// Whether its events can be given a video call, as Google's can.
    bool videoCalls = false;
    /// The service that call is made on: "meet" or "teams".
    QString videoCallService = {};
    /// Whether guests added to its events are sent invitations, by Callie or
    /// the server; a calendar only on this computer cannot send any.
    bool invites = false;
    /// How many reminders an event in it keeps, as Outlook keeps one; 0 for any number.
    int reminderLimit = 0;
};

/// What a source holds for a range, read at one moment: its calendars and the
/// occurrences in the range.
struct SourceSnapshot
{
    QList<Event> events;
    QList<CalendarInfo> calendars;
};

/// Backend-agnostic interface for anything that can supply events: Google
/// Calendar API, CalDAV, or a local ICS file. Implementations own their own
/// caching and are expected to answer `eventsBetween` from local state.
class CalendarSource : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool syncing READ syncing NOTIFY statusChanged)
    Q_PROPERTY(QDateTime lastSynced READ lastSynced NOTIFY statusChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY statusChanged)
    /// Per account: {account, lastSynced, error, problems}, where
    /// problems lists the calendars whose last sync failed, with the reason.
    Q_PROPERTY(QVariantList syncReport READ syncReport NOTIFY statusChanged)
    /// Changes made in Callie that have not reached the server yet, described.
    Q_PROPERTY(QStringList waitingChanges READ waitingChanges NOTIFY statusChanged)

public:
    using QObject::QObject;
    ~CalendarSource() override = default;

    [[nodiscard]] virtual QString sourceId() const = 0;
    [[nodiscard]] virtual QList<CalendarInfo> calendars() const = 0;

    /// Occurrences overlapping [from, to), expanded from recurrence rules and
    /// converted into `tz`. Must not block on the network.
    [[nodiscard]] virtual QList<Event> eventsBetween(const QDateTime &from, const QDateTime &to,
                                                     const QTimeZone &tz) const = 0;

    /// calendars() and eventsBetween() together, without blocking the caller.
    /// Sources that read from disk answer from another thread; the default
    /// answers at once.
    [[nodiscard]] virtual QFuture<SourceSnapshot> load(const QDateTime &from, const QDateTime &to,
                                                       const QTimeZone &tz) const
    {
        return QtFuture::makeReadyValueFuture(
            SourceSnapshot{eventsBetween(from, to, tz), calendars()});
    }

    /// Kick off a background refresh. Emits `changed` when new data lands.
    Q_INVOKABLE virtual void refresh() = 0;

    /// Called once a change finishes; its error is empty on success.
    using Created = std::function<void(const Outcome &outcome)>;

    /// Creates `draft` in its calendar and emits `changed` once it shows.
    virtual void createEvent(const EventDraft &draft, Created done)
    {
        Q_UNUSED(draft)
        done(tr("These calendars cannot take new events."));
    }

    /// Called once an import finishes, with how many events went in, or an error.
    using Imported = std::function<void(int count, const QString &error)>;
    /// Adds the events of iCalendar `data` to the calendar. Events already
    /// there with the same UIDs, as from importing a file twice, are replaced.
    virtual void importEvents(const QString &calendarId, const QByteArray &data, Imported done)
    {
        Q_UNUSED(calendarId)
        Q_UNUSED(data)
        done(0, tr("That calendar cannot take events from a file."));
    }

    /// The calendar's events as an iCalendar file, or with `uid` only that
    /// event, its whole series if it repeats. Empty, with `error` set, when the
    /// calendar cannot be read so.
    [[nodiscard]] virtual QByteArray exportEvents(const QString &calendarId, const QString &uid,
                                                  QString *error) const
    {
        Q_UNUSED(calendarId)
        Q_UNUSED(uid)
        *error = tr("That calendar cannot be saved as a file.");
        return {};
    }

    /// Answers an invitation with "accepted", "tentative" or "declined", for
    /// this occurrence or, with `wholeSeries`, every occurrence.
    virtual void respond(const Event &event, const QString &status, bool wholeSeries, Created done)
    {
        Q_UNUSED(event)
        Q_UNUSED(status)
        Q_UNUSED(wholeSeries)
        done(tr("These calendars cannot take answers."));
    }

    /// Deletes this occurrence or, with `wholeSeries`, the whole series.
    virtual void deleteEvent(const Event &event, bool wholeSeries, Created done)
    {
        Q_UNUSED(event)
        Q_UNUSED(wholeSeries)
        done(tr("These calendars cannot delete events."));
    }

    /// Moves this occurrence, or with `wholeSeries` every occurrence by the
    /// same shift, to run from `start` to `end`.
    virtual void moveEvent(const Event &event, const QDateTime &start, const QDateTime &end,
                           bool wholeSeries, Created done)
    {
        Q_UNUSED(event)
        Q_UNUSED(start)
        Q_UNUSED(end)
        Q_UNUSED(wholeSeries)
        done(tr("These calendars cannot move events."));
    }

    /// Moves the event, its whole series if it repeats, to the calendar
    /// `calendarId`. By default as copyThenDelete() does it, within this source.
    virtual void transferEvent(const Event &event, const QString &calendarId, Created done)
    {
        copyThenDelete(*this, *this, event, calendarId, std::move(done));
    }

    /// Moves an event from `from` to `calendarId` in `to` by copying its series
    /// there as a file and deleting the original. An event with guests is
    /// refused, as the copy would not invite them.
    static void copyThenDelete(CalendarSource &from, CalendarSource &to, const Event &event,
                               const QString &calendarId, Created done);

    /// Changes the event, its occurrence, or the occurrences `scope` names.
    virtual void updateEvent(const Event &event, const EventEdit &edit, EditScope scope,
                             Created done)
    {
        Q_UNUSED(event)
        Q_UNUSED(edit)
        Q_UNUSED(scope)
        done(tr("These calendars cannot change events."));
    }

    /// Sync status for the title bar. Sources that never sync keep the defaults.
    [[nodiscard]] virtual bool syncing() const { return false; }
    [[nodiscard]] virtual QDateTime lastSynced() const { return {}; }
    [[nodiscard]] virtual QString lastError() const { return {}; }
    [[nodiscard]] virtual QVariantList syncReport() const { return {}; }
    [[nodiscard]] virtual QStringList waitingChanges() const { return {}; }

    /// Takes back the change `id`, named by changeMade, if it has not gone out
    /// yet. False when it has, or the source cannot.
    Q_INVOKABLE virtual bool undoChange(const QString &id)
    {
        Q_UNUSED(id)
        return false;
    }

Q_SIGNALS:
    void changed();
    void errorOccurred(const QString &message);
    void statusChanged();
    /// A change was made that undoChange(id) can take back for a little while;
    /// `what` says what was done, such as "Moved Standup".
    void changeMade(const QString &id, const QString &what);
};

} // namespace callie
