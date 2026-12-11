#pragma once

#include "greylock/cli/Paint.h"

#include "callie/CalendarSource.h"

#include <QCoreApplication>
#include <QSet>
#include <QTextStream>
#include <QTimeZone>

#include <functional>
#include <optional>

namespace callie {

class CalDavSource;
class ContactBook;
class LocalCalendars;
class Settings;
class Zoom;

namespace cli {

/// What `callie edit` was told to change; unset options stay as they are.
struct EditOptions
{
    std::optional<QString> title;
    std::optional<QString> where;
    std::optional<QString> notes;
    /// A day and time as `callie add` reads them, "2026-10-08 15:00", or a
    /// time alone for the event's own day.
    std::optional<QString> start;
    std::optional<QString> end;
    std::optional<bool> allDay;
    /// A Repeat choice: none, daily, weekdays, weekly, monthly, monthlyWeekday or yearly.
    std::optional<QString> repeat;
    std::optional<QStringList> guests;
    std::optional<QStringList> optionalGuests;
    std::optional<bool> video;
    /// A call link of the user's own, put in Where in place of the event's call.
    std::optional<QUrl> callLink;
    /// A calendar to move the event to, by name or id; it takes the whole series.
    std::optional<QString> calendar;
    /// Reminders as remindersOf() reads them: "10m, 1h", "none" or "default".
    std::optional<QString> remind;
    /// An IANA time zone, such as "Europe/Berlin", that the event's clock times move to.
    std::optional<QString> zone;
};

/// The minutes before an event that `text` names: "10m, 1h, 2d, 1w", a bare number in minutes,
/// or "none" for an empty list. Nothing for "default", which is no list, or what it cannot read.
[[nodiscard]] std::optional<QList<int>> remindersOf(const QString &text);
/// `minutes` as remindersOf() reads them back: "10m, 1h", or "none".
[[nodiscard]] QString remindersText(const QList<int> &minutes);
/// Reads a call as edit takes one into `options`: on or yes for a new call, off, no or nothing
/// for none, or the link of a call to join. False for anything else, as a link to no call.
[[nodiscard]] bool readCall(const QString &text, EditOptions &options);

/// The event commands, on any calendar source, so they can be tried on
/// sample data. Each writes what it found to `out` and problems to `err`,
/// and ends with an exit code: 0 for success, 1 for a failure, 2 for a
/// mistake in how it was asked.
class Commands
{
    Q_DECLARE_TR_FUNCTIONS(Commands)

public:
    using Done = std::function<void(int code)>;

    Commands(CalendarSource &source, Settings &settings, QTextStream &out, QTextStream &err,
             QDateTime now, QTimeZone zone);

    /// Colors for a terminal; output is plain without them.
    void setPaint(const greylock::cli::Paint &paint) { m_paint = paint; }
    /// Zoom, for --video when Zoom makes the meetings; without it, the calendar's own call.
    void setZoom(Zoom *zoom) { m_zoom = zoom; }

    /// The next `days` days, by day. With `json`, a JSON array whose ids are
    /// what the other commands take.
    int agenda(int days, bool json);
    /// The timed event on now, or else the next in a week, in one line for a status bar, or as
    /// JSON; nothing when there is none.
    int next(bool json);
    /// Events with every word of `query`, a year either side, upcoming first.
    int search(const QString &query, bool json);
    /// Invitations not answered yet, in the next 90 days.
    int invites(bool json);
    /// People to invite whose name or address matches `text`, from `book`
    /// and the guests of the events a year either side.
    int contacts(ContactBook &book, const QString &text, bool json);

    /// Creates an event from a line such as "Lunch with Alex tomorrow 12-1pm".
    void add(const QString &text, const QString &calendarId, const Done &done);
    /// Changes the event; `scope` is "this", "following" or "all".
    void edit(const QString &id, const EditOptions &options, const QString &scope,
              const Done &done);
    void remove(const QString &id, const QString &scope, const Done &done);
    /// `answer` is yes, maybe or no.
    void respond(const QString &id, const QString &answer, const QString &scope, const Done &done);
    /// A copy of the event, at `start` if given, else at the same time.
    void duplicate(const QString &id, const std::optional<QString> &start, const Done &done);

    /// The settings settings() reads and changes, by name.
    [[nodiscard]] static QStringList settingNames(const Settings &settings);
    /// With no name, every setting and its value; with a name, its value; with
    /// a value too, changes it quietly. The app reads settings when it starts.
    static int settings(Settings &settings, QTextStream &out, QTextStream &err, const QString &name,
                        const std::optional<QString> &value);
    /// Hides, shows, renames, recolors or resets the look of a calendar, given
    /// by its id or name: `action` is hide, show, rename, color or reset.
    int calendarLook(const QString &action, const QString &calendar, const QString &value);
    /// Adds the events of an .ics file to `calendar` among `calendars`, by id
    /// or name; without one, to the only calendar in `local` or a new one there
    /// named after the file.
    static int importFile(CalendarSource &calendars, LocalCalendars &local, const QString &path,
                          const QString &calendar, QTextStream &out, QTextStream &err);
    /// Removes `calendar`, by id or name: one here goes to the trash, one on a
    /// CalDAV server is deleted there, once `yes` or the answer read from
    /// `answers` says so. `answers` is null when no one is there to ask.
    static int removeCalendar(LocalCalendars &local, CalDavSource &caldav, const QString &calendar,
                              bool yes, QTextStream *answers, QTextStream &out, QTextStream &err);
    /// Writes `calendar`, by id or name, as iCalendar to `file`, or to the
    /// output when that is empty or "-".
    int exportCalendar(const QString &calendar, const QString &file);
    /// The name Callie shows for an account; empty goes back to its own.
    int renameAccount(const QString &account, const QString &name);

    /// Reads a day and time: "2026-10-08 15:00", "2026-10-08", "15:00" on
    /// `day`, or anything `callie add` understands, such as "friday 3pm".
    [[nodiscard]] std::optional<QDateTime> when(const QString &text, QDate day) const;

    /// What search() and invites() list, for the TUI to show its own way.
    [[nodiscard]] QList<Event> found(const QStringList &words) const;
    /// What search() looks through: the shown calendars' events, a year either side of now.
    [[nodiscard]] QList<Event> searchable() const;
    /// Those of `events` with every one of `words`, each repeating event once, as search() lists
    /// them.
    [[nodiscard]] static QList<Event> found(const QList<Event> &events, const QStringList &words,
                                            const QDateTime &now);
    [[nodiscard]] QList<Event> waitingInvites() const;

    /// The id the commands take: the calendar, a slash, and the event.
    [[nodiscard]] static QString reference(const Event &event);
    /// The calendar `wanted` names, by id or name, if it takes new events; with none wanted, the
    /// one new events go in.
    [[nodiscard]] QString writableCalendar(const QString &wanted) const;

private:
    /// The calendars the user hides.
    [[nodiscard]] QSet<QString> hiddenCalendarIds() const;
    /// Events between `from` and `to` in the calendars the user shows.
    [[nodiscard]] QList<Event> visibleEvents(const QDateTime &from, const QDateTime &to) const;
    [[nodiscard]] std::optional<Event> find(const QString &id);
    [[nodiscard]] std::optional<EditScope> scopeOf(const QString &scope);
    void print(const QList<Event> &events, bool json, bool byDay);
    void report(const Outcome &outcome, const Done &done);

    CalendarSource &m_source;
    Settings &m_settings;
    QTextStream &m_out;
    QTextStream &m_err;
    QDateTime m_now;
    QTimeZone m_zone;
    greylock::cli::Paint m_paint;
    Zoom *m_zoom = nullptr;
};

} // namespace cli
} // namespace callie
