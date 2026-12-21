#pragma once

#include "Commands.h"
#include "callie/CalendarSource.h"
#include "callie/ContactBook.h"
#include "callie/PlaceSearch.h"
#include "callie/QuickAdd.h"

#include <QDate>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include <chrono>
#include <functional>
#include <optional>

namespace callie {
class Settings;
}

namespace callie::cli {

class Commands;

/// What the TUI shows and how keys change it, apart from drawing it, so it can
/// be tested without a terminal. The keys follow the app's vi mode.
class TuiState : public QObject
{
    Q_OBJECT

public:
    enum class View { Day, Week, Month, Agenda };
    /// What keys go to: moving around, an event's details, a line being
    /// typed, a list of found events, the calendars, an event's fields to change,
    /// or a question before deleting or answering.
    enum class Mode { Browse, Details, Typing, Found, Calendars, Editing, Confirming };
    /// What a line being typed is for: a new event, a search, a field of the
    /// event being changed, where to move it, a command, a date to go to, or where to save the
    /// event as .ics.
    enum class Typing { NewEvent, Search, Field, Move, Command, Date, Save };
    /// The fields of an event that can be changed, in the order they are listed.
    enum class Field {
        Title,
        Where,
        Starts,
        Ends,
        AllDay,
        TimeZone,
        Calendar,
        Repeats,
        Reminders,
        Guests,
        Call,
        Notes
    };
    using Now = std::function<QDateTime()>;

    TuiState(CalendarSource &source, Settings &settings, Now now, QObject *parent = nullptr);

    [[nodiscard]] View view() const { return m_view; }
    /// Whether the day or week shown is an hour grid, as Settings chooses, rather than lists.
    [[nodiscard]] bool grid() const;
    /// The day in focus: the one shown, or inside the week or agenda shown.
    [[nodiscard]] QDate day() const { return m_day; }
    [[nodiscard]] QDate rangeStart() const;
    [[nodiscard]] int rangeDays() const;
    [[nodiscard]] QDateTime now() const { return m_now(); }
    [[nodiscard]] QDate today() const;
    /// The events shown: by day, all-day ones first, then by start.
    [[nodiscard]] const QList<Event> &events() const { return m_events; }
    /// The day `event` is listed under: its first day in the range.
    [[nodiscard]] QDate dayOf(const Event &event) const;
    /// Minutes into that day `event` starts at: 0 when it began on a day before.
    [[nodiscard]] int startMinute(const Event &event) const;
    /// The selected event's place in events(), or -1.
    [[nodiscard]] int selected() const { return m_selected; }
    [[nodiscard]] bool helpShown() const { return m_help; }
    /// After an upgrade, the notes of the release now running, shown once, as the app shows its
    /// What's new: with `version` running and `changelog` built in. Shares the app's record of
    /// the version last seen, so whichever opens first shows them.
    void offerWhatsNew(const QString &version, QByteArrayView changelog);
    /// The release whose notes are shown, or empty while none are.
    [[nodiscard]] QString whatsNewVersion() const { return m_whatsNewVersion; }
    /// Those notes, Markdown, and the first of their lines in view.
    [[nodiscard]] QString whatsNewNotes() const { return m_whatsNewNotes; }
    [[nodiscard]] int whatsNewTop() const { return m_whatsNewTop; }
    /// How far it can scroll, as the terminal's size lets its rows show.
    void setWhatsNewLastTop(int top)
    {
        m_whatsNewLastTop = std::max(0, top);
        m_whatsNewTop = std::min(m_whatsNewTop, m_whatsNewLastTop);
    }
    [[nodiscard]] Mode mode() const { return m_mode; }
    [[nodiscard]] Typing typing() const { return m_typing; }
    /// The line being typed, and where in it the cursor is.
    [[nodiscard]] QString input() const { return m_input; }
    [[nodiscard]] int cursor() const { return m_cursor; }
    /// What a search or the invitations found, and which is selected.
    [[nodiscard]] const QList<Event> &found() const { return m_found; }
    [[nodiscard]] QString foundTitle() const { return m_foundTitle; }
    [[nodiscard]] int foundSelected() const { return m_foundSelected; }
    /// The calendars, for showing or hiding them, and which is selected.
    [[nodiscard]] QList<CalendarInfo> calendars() const;
    [[nodiscard]] int calendarSelected() const { return m_calendarSelected; }
    [[nodiscard]] bool calendarShown(const CalendarInfo &calendar) const;
    /// The event whose details are open, or the selected one.
    [[nodiscard]] std::optional<Event> current() const;
    /// The event being changed, while its fields are listed, and which field is selected.
    [[nodiscard]] std::optional<Event> editing() const;
    [[nodiscard]] static QList<Field> fields();
    /// What the quick add box reads from the line typed, as `callie add` would make it.
    [[nodiscard]] EventDraft quickAddDraft() const;
    /// The name of the calendar a new event goes in.
    [[nodiscard]] QString newEventCalendar() const;
    /// The OpenStreetMap server Where asks for places, while Settings allows it; none in tests.
    void setPlaceServer(const QUrl &server);
    /// Who Guests suggests, as `callie contacts` finds them; none without a book.
    void setContacts(ContactBook *book);
    /// What the menu under the line offers, as {label, value, past}, and the one chosen, or -1:
    /// places under Where, people under Guests for the address being typed.
    [[nodiscard]] QVariantList offers() const;
    [[nodiscard]] int offerSelected() const { return m_offerSelected; }
    /// The commands `:` takes, in the order Tab offers them.
    [[nodiscard]] static QStringList commandNames();
    /// A command `:` takes: its name, what follows it if anything, and what it does.
    struct Command
    {
        QString name;
        QString argument;
        QString description;
    };
    /// Every command, in the order the menu, Tab and `?` list them.
    [[nodiscard]] static QList<Command> commands();
    /// The commands the line typed at `:` could be, for its menu: all of them before anything is
    /// typed, none once the name is followed by its words or Esc put the menu away.
    [[nodiscard]] QList<Command> commandMatches() const;
    /// The one chosen in that menu, or -1.
    [[nodiscard]] int commandSelected() const { return m_commandSelected; }
    /// Whether `?` shows the commands rather than the keys; Tab goes between them.
    [[nodiscard]] bool helpCommands() const { return m_helpCommands; }
    [[nodiscard]] Field field() const { return fields().at(m_field); }
    [[nodiscard]] static QString fieldName(Field field);
    /// How `event` repeats, in words, as "Every 2 weeks on Monday and Wednesday".
    [[nodiscard]] QString repeatWords(const Event &event) const;
    /// `field` of `event` as it is shown, and as it is typed to change it.
    [[nodiscard]] QString fieldValue(const Event &event, Field field) const;
    /// Whether the event has a call the switch can take off: the calendar's own, or a Zoom link in
    /// its place while the switch makes Zoom meetings, but not a link pasted in its notes.
    [[nodiscard]] bool hasCall(const Event &event) const;
    /// While confirming: what is asked, and whether it asks about one occurrence or the series.
    [[nodiscard]] QString question() const;
    [[nodiscard]] bool askingScope() const { return m_askScope; }
    /// Whether what is confirmed is a change, which may also go to the occurrences after this one.
    [[nodiscard]] bool askingChange() const { return m_changes.has_value(); }
    /// Whether that change is to the repeat, which only the series can take.
    [[nodiscard]] bool askingSeriesOnly() const { return m_seriesOnly; }
    /// The mode a change being confirmed came from, and goes back to.
    [[nodiscard]] Mode confirmingFrom() const { return m_confirmingFrom; }
    /// Whether `event` is one occurrence of a series, so a change may be to it or to all.
    [[nodiscard]] static bool repeats(const Event &event);
    /// What the last action did, or why it could not.
    [[nodiscard]] QString message() const { return m_message; }
    [[nodiscard]] bool messageIsError() const { return m_messageIsError; }
    /// "leader" or "g" while waiting for the key that finishes a command.
    [[nodiscard]] QString pending() const { return m_pending; }
    /// The count typed before a move, as 3 in 3j, or 0.
    [[nodiscard]] int count() const { return m_count; }
    /// How many rows of events the terminal shows, for Ctrl-D and Ctrl-U.
    void setVisibleRows(int rows) { m_visibleRows = std::max(2, rows); }
    /// The sync state in a few words, and whether it is an error.
    [[nodiscard]] QString syncStatus() const;
    [[nodiscard]] bool syncFailed() const;
    [[nodiscard]] bool quitRequested() const { return m_quit; }
    /// Whether it quit for settings.ini to be edited, which `:settings` asks.
    [[nodiscard]] bool editSettingsRequested() const { return m_editSettings; }

    /// A key typed: a character, or Left, Right, Up, Down, Home, End, Enter,
    /// Escape or Tab. Returns whether it did anything.
    bool press(const QString &key);
    /// Reads the events again, as after a sync.
    void reload();
    /// Finds the event whose fields are listed in the calendar it was moved to.
    void followMove();
    /// The event whose fields are listed, where it is now.
    [[nodiscard]] std::optional<Event> findEditing() const;
    /// Says a reminder for `event` came, in the footer.
    void remind(const callie::Event &event);
    /// Shows `event` on its day, as a click on its reminder asks.
    void showEvent(const callie::Event &event);

Q_SIGNALS:
    void changed();
    /// The user asked to open a call or a link.
    void openRequested(const QUrl &url);
    /// The user asked to copy `text`.
    void copyRequested(const QString &text);

private:
    void step(int direction);
    /// Selects the event on the day `direction` days away within the range, nearest in time to
    /// the one selected; days with none are passed over.
    void stepDay(int direction);
    void setView(View view);
    void selectFirstOf(QDate day);
    bool pressBrowsing(const QString &key);
    /// Starts typing a line for `typing`, holding `text` with the cursor at its end.
    void startTyping(Typing typing, const QString &text = {});
    /// Runs a command typed after `:`.
    void runCommand(const QString &line);
    /// Shows the day `text` names, as callie add reads a day, or says it cannot.
    void goTo(const QString &text);
    /// The search typed so far, as its results, while it is typed.
    void searchAsTyped();
    /// The next of `choices` that starts as the field does, for Tab.
    void complete(const QStringList &choices);
    /// Adds the new event typed, and lists its fields to fill in the rest.
    void addAndOpen(const QString &text);
    /// Does the action `id` of the keys' table, as its keys do in the list.
    bool run(const QString &id);
    bool pressDetails(const QString &key);
    bool pressTyping(const QString &key);
    bool pressFound(const QString &key);
    bool pressCalendars(const QString &key);
    bool pressEditing(const QString &key);
    bool pressConfirming(const QString &key);
    /// Asks before deleting `event`, or answering it with `answer`, then does it.
    void confirm(const Event &event, const QString &answer);
    /// Lists the fields of `event` to change, if it can be changed here.
    bool startEditing(const Event &event);
    /// The guests typed before the address being typed, up to its comma or space, or nothing.
    [[nodiscard]] static QString guestsBefore(const QString &line);
    /// Looks for people matching the address being typed in Guests.
    void suggestPeople();
    /// Puts the menu of places or people away until the line changes.
    void closeOffers();
    /// Saves the open event as an .ics file at `path`, as the app's Save as .ics does.
    void saveEvent(const QString &path);
    /// Changes the event being edited, or `event`, as `options` says.
    void change(const QString &id, const EditOptions &options, const QString &scope = {});
    /// Changes `event`, first asking which occurrences when it repeats; with `seriesOnly`, the
    /// change is to the repeat, so it goes to this and the following occurrences or to all.
    void changeAsking(const Event &event, const EditOptions &options, bool seriesOnly = false);
    /// A copy of the event copied with y, on the selected event's day at its own time.
    void paste();
    void submit();
    /// What `what` lists, asked of the CLI's commands so both list the same.
    [[nodiscard]] QList<Event> ask(const std::function<QList<Event>(const Commands &)> &what) const;
    void showFound(const QString &title, QList<Event> events);
    void jumpTo(const Event &event);
    /// Answers or deletes through the commands the CLI runs, so the TUI
    /// behaves as `callie respond` and `callie delete` do.
    void act(const std::function<void(Commands &, const std::function<void(int)> &)> &run);
    void say(const QString &message, bool error = false);

    QPointer<CalendarSource> m_source;
    Settings &m_settings;
    Now m_now;
    View m_view = View::Day;
    QDate m_day;
    QList<Event> m_events;
    int m_selected = -1;
    bool m_help = false;
    bool m_helpCommands = false;
    int m_commandSelected = -1;
    bool m_commandMenuClosed = false;
    QString m_whatsNewVersion;
    QString m_whatsNewNotes;
    int m_whatsNewTop = 0;
    int m_whatsNewLastTop = 0;
    /// The leader was pressed over what's new, for ? to open every release's notes.
    bool m_whatsNewLeader = false;
    bool m_quit = false;
    bool m_editSettings = false;
    PlaceSearch m_places;
    QUrl m_placeServer;
    /// The file Save as .ics found already there, which Enter again replaces.
    QString m_replacing;
    QPointer<ContactBook> m_contacts;
    /// The people suggested for the address being typed in Guests.
    QVariantList m_people;
    int m_offerSelected = -1;
    /// The menu was put away with Esc, or by taking what it offered, until the line changes.
    bool m_offersClosed = false;
    QString m_pending;
    Mode m_mode = Mode::Browse;
    Typing m_typing = Typing::NewEvent;
    QString m_input;
    int m_cursor = 0;
    int m_count = 0;
    int m_repeat = 0;
    int m_visibleRows = 20;
    int m_agendaDays = 14;
    /// Lines typed before, by what they were for, newest last; and which is shown, or -1 for the
    /// line being typed, kept in m_draft while an older one is.
    QHash<int, QStringList> m_history;
    int m_historyAt = -1;
    QString m_draft;
    /// What Tab completes from, as typed before the first Tab.
    std::optional<QString> m_completing;
    QList<Event> m_found;
    /// What a search looks through, read once as it opens rather than at each key.
    QList<Event> m_searchable;
    QString m_foundTitle;
    int m_foundSelected = -1;
    int m_calendarSelected = 0;
    QString m_message;
    /// What the last command said it did beyond what was asked, for the change it made.
    QString m_note;
    bool m_messageIsError = false;
    /// The last change made here, for undo.
    QString m_lastChange;
    /// The event whose fields are listed, by its id and calendar, as a sync can move it.
    QString m_editingId;
    QString m_editingCalendar;
    /// Where the event whose fields are listed is being moved: the calendars it goes from and
    /// to, and its title and start, by which it is known there should the move give it a new id.
    /// Kept while the fields are listed, as it can show in either until the move settles, or in
    /// neither for a moment as it is sent: the fields then show it as last seen, and when.
    struct Moving
    {
        QString from;
        QString calendarId;
        QString summary;
        QDateTime start;
        Event seen;
        QDateTime seenAt;
        /// When it was asked for, as it is forgotten once it has had time to settle.
        QDateTime asked;
    };
    std::optional<Moving> m_moving;
    /// How long an event being moved may be missing before its fields close.
    static constexpr std::chrono::seconds kMovingGrace{15};
    int m_field = 0;
    /// What Escape goes back to from the fields.
    Mode m_editingFrom = Mode::Browse;
    /// The event copied with y, for p.
    std::optional<Event> m_copied;
    /// What is being confirmed: the event, the answer ("" to delete it), and whether to ask
    /// this or all.
    std::optional<Event> m_confirming;
    QString m_answer;
    bool m_askScope = false;
    /// A change waiting for which occurrences it is for, and the mode to go back to after.
    std::optional<EditOptions> m_changes;
    bool m_seriesOnly = false;
    Mode m_confirmingFrom = Mode::Details;
};

} // namespace callie::cli
