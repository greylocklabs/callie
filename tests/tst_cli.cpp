#include "Commands.h"
#include "FakeCalDavServer.h"
#include "FakeTokenStore.h"

#include "FakeHttpServer.h"
#include "FakeTokenStore.h"
#include "callie/CalDavSource.h"
#include "callie/CombinedSource.h"
#include "callie/ContactBook.h"
#include "callie/Ics.h"
#include "callie/LocalCalendars.h"
#include "callie/SampleSource.h"
#include "callie/Settings.h"
#include "callie/Zoom.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <utility>

using namespace callie;
using namespace callie::cli;
using namespace greylock::cli;
using namespace Qt::StringLiterals;

namespace {

/// SampleSource that also notes whether answers and deletions were for the whole series.
class RecordingSource : public SampleSource
{
public:
    QList<bool> wholeSeries;

    void respond(const Event &event, const QString &status, bool whole, Created done) override
    {
        wholeSeries.append(whole);
        SampleSource::respond(event, status, whole, std::move(done));
    }
    void deleteEvent(const Event &event, bool whole, Created done) override
    {
        wholeSeries.append(whole);
        SampleSource::deleteEvent(event, whole, std::move(done));
    }
};

/// The sample, with Dentist and the vendor call also in a second calendar
/// under the same ids, as events both calendars were invited to would be.
class SharedSource : public SampleSource
{
public:
    QList<Event> eventsBetween(const QDateTime &from, const QDateTime &to,
                               const QTimeZone &tz) const override
    {
        QList<Event> events = SampleSource::eventsBetween(from, to, tz);
        const qsizetype count = events.size();
        for (qsizetype i = 0; i < count; ++i) {
            if (events.at(i).summary == u"Dentist" || events.at(i).summary == u"Vendor call") {
                Event copy = events.at(i);
                copy.calendarId = copy.calendarId == u"work" ? u"personal"_s : u"work"_s;
                events.append(copy);
            }
        }
        return events;
    }
};

/// The sample, with the vendor call also in a calendar Google does not show.
class HiddenCopySource : public SampleSource
{
public:
    QList<CalendarInfo> calendars() const override
    {
        QList<CalendarInfo> calendars = SampleSource::calendars();
        CalendarInfo unticked;
        unticked.id = u"unticked"_s;
        unticked.displayName = u"Unticked"_s;
        unticked.enabled = false;
        calendars << unticked;
        return calendars;
    }
    QList<Event> eventsBetween(const QDateTime &from, const QDateTime &to,
                               const QTimeZone &tz) const override
    {
        QList<Event> events = SampleSource::eventsBetween(from, to, tz);
        const qsizetype count = events.size();
        for (qsizetype i = 0; i < count; ++i) {
            if (events.at(i).summary == u"Vendor call") {
                Event copy = events.at(i);
                copy.calendarId = u"unticked"_s;
                events.append(copy);
            }
        }
        return events;
    }
};

const QDateTime kNow(QDate(2026, 10, 7), QTime(13, 40), QTimeZone::UTC);

QDateTime at(int day, int hour, int minute = 0)
{
    return QDateTime(QDate(2026, 10, day), QTime(hour, minute), QTimeZone::UTC);
}

} // namespace

/// Sample calendars that take files a moment later, as a server would.
class TakingSource : public SampleSource
{
public:
    void importEvents(const QString &calendarId, const QByteArray &, Imported done) override
    {
        into = calendarId;
        QTimer::singleShot(0, this, [this, done] { done(taken, error); });
    }
    QString into;
    int taken = 1;
    QString error;
};

class TestCli : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void agendaGivesIdsToScripts();
    void nextIsOneLineForAStatusBar();
    void agendaMarksCallsInNotes();
    void agendaTakesTheClockSetting();
    void agendaLeavesOutWorkPlaces();
    void agendaTakesTheThemesColors();
    void hiddenCalendarsStayHidden();
    void searchListsASeriesOnce();
    void invitesWaitingAnswerOnce();
    void detachedOccurrencesStandAlone();
    void addGoesInTheDefaultCalendar();
    void editMovesAndKeepsTheLength();
    void editMarksOptionalGuests();
    void editSetsRemindersAndATimeZone();
    void editMovesToAnotherCalendar();
    void editVideoMakesAZoomMeetingWhenChosen();
    void callsAreReadAsEditTakesThem();
    void editVideoTakesACallsLink();
    void editAllDayEndsOnItsLastDay();
    void repeatIsForTheWholeSeries();
    void aRepeatOnAnotherDayMovesTheEvent();
    void aRepeatMovesTheEventOnItsOwnClock();
    void mistakesAreReportedNotMade();
    void respondAndDelete();
    void duplicateKeepsTheLength();
    void whenReadsDaysAndTimes();
    void contactsFindGuestsAndContacts();
    void idsNameTheirCalendar();
    void allDayKeepsItsDaysAcrossAClockChange();
    void timedKeepsTheEndGiven();
    void sharedIdsNeedTheirCalendar();
    void hiddenCopiesLeaveIdsAlone();
    void settingsReadAndChange();
    void calendarsAndAccountsTakeNewLooks();
    void importPicksItsCalendar();
    void importReachesCalendarsElsewhere();
    void aMicrosoftAccountIsRenamedByItsAddress();
    void removingAServerCalendarAsksFirst();
    void exportWritesTheCalendar();

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<RecordingSource> m_source;
    QString m_out;
    QString m_err;
    std::unique_ptr<QTextStream> m_outStream;
    std::unique_ptr<QTextStream> m_errStream;
    std::unique_ptr<Commands> m_commands;

    /// Runs a command that answers through `done`, and gives its exit code.
    int run(const std::function<void(const Commands::Done &)> &command)
    {
        int code = -1;
        command([&code](int c) { code = c; });
        m_outStream->flush();
        m_errStream->flush();
        return code;
    }

    Event named(const QString &summary, QDate day)
    {
        const QDateTime from(day, QTime(0, 0), QTimeZone::UTC);
        for (const Event &e : m_source->eventsBetween(from, from.addDays(1), QTimeZone::UTC)) {
            if (e.summary == summary)
                return e;
        }
        return {};
    }
};

void TestCli::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_settings = std::make_unique<Settings>(m_dir->filePath(u"settings.ini"_s));
    m_source = std::make_unique<RecordingSource>();
    m_out.clear();
    m_err.clear();
    m_outStream = std::make_unique<QTextStream>(&m_out);
    m_errStream = std::make_unique<QTextStream>(&m_err);
    m_commands = std::make_unique<Commands>(*m_source, *m_settings, *m_outStream, *m_errStream,
                                            kNow, QTimeZone::UTC);
}

void TestCli::nextIsOneLineForAStatusBar()
{
    // At 13:40 on the Wednesday, the Dentist at four is next.
    QCOMPARE(m_commands->next(false), 0);
    m_outStream->flush();
    QCOMPARE(m_out.count(u'\n'), 1);
    QVERIFY2(m_out.contains(u"Dentist"_s) && !m_out.startsWith(u"Now"_s), qPrintable(m_out));
    m_out.clear();
    QCOMPARE(m_commands->next(true), 0);
    m_outStream->flush();
    const QJsonObject json = QJsonDocument::fromJson(m_out.toUtf8()).object();
    QCOMPARE(json.value(u"summary"_s).toString(), u"Dentist"_s);
    QVERIFY(!json.value(u"now"_s).toBool());

    // A declined event is passed over for the one after it.
    m_source->respond(named(u"Dentist"_s, QDate(2026, 10, 7)), u"declined"_s, false,
                      [](const QString &) {});
    m_out.clear();
    QCOMPARE(m_commands->next(false), 0);
    m_outStream->flush();
    QVERIFY2(!m_out.isEmpty() && !m_out.contains(u"Dentist"_s), qPrintable(m_out));

    // An event on now comes first, with when it ends.
    EventDraft draft;
    draft.calendarId = m_source->calendars().first().id;
    draft.summary = u"Pairing"_s;
    draft.start = at(7, 13);
    draft.end = at(7, 14);
    m_source->createEvent(draft, [](const QString &) {});
    m_out.clear();
    QCOMPARE(m_commands->next(false), 0);
    m_outStream->flush();
    QVERIFY2(m_out.startsWith(u"Now: Pairing, until "_s), qPrintable(m_out));
}

void TestCli::agendaMarksCallsInNotes()
{
    EventDraft draft;
    draft.calendarId = m_source->calendars().first().id;
    draft.summary = u"Pairing"_s;
    draft.description = u"Join at https://acme.zoom.us/j/123"_s;
    draft.start = at(7, 18);
    draft.end = at(7, 19);
    m_source->createEvent(draft, [](const QString &) {});
    QCOMPARE(m_commands->agenda(1, false), 0);
    m_outStream->flush();
    const QString line = m_out.split(u'\n').filter(u"Pairing"_s).value(0);
    QVERIFY2(line.contains(u"↗"_s), qPrintable(m_out));
}

void TestCli::agendaTakesTheClockSetting()
{
    EventDraft draft;
    draft.calendarId = m_source->calendars().first().id;
    draft.summary = u"Pairing"_s;
    draft.start = at(7, 18);
    draft.end = at(7, 19);
    m_source->createEvent(draft, [](const QString &) {});
    const auto pairing = [this] {
        m_out.clear();
        m_commands->agenda(1, false);
        m_outStream->flush();
        return m_out.split(u'\n').filter(u"Pairing"_s).value(0);
    };
    // As `callie next` and the app show times, by the clock Settings chooses.
    m_settings->setTimeFormat(Settings::TimeFormat::TwelveHour);
    QVERIFY2(pairing().contains(u"6:00 PM–7:00 PM"_s), qPrintable(m_out));
    m_settings->setTimeFormat(Settings::TimeFormat::TwentyFourHour);
    QVERIFY2(pairing().contains(u"18:00–19:00"_s), qPrintable(m_out));
    // A morning hour has no leading zero, as `callie next` and the app write it.
    draft.summary = u"Early"_s;
    draft.start = at(7, 9);
    draft.end = at(7, 10);
    m_source->createEvent(draft, [](const QString &) {});
    m_out.clear();
    m_commands->agenda(1, false);
    m_outStream->flush();
    QVERIFY2(m_out.split(u'\n').filter(u"Early"_s).value(0).contains(u" 9:00–10:00"_s),
             qPrintable(m_out));
}

void TestCli::agendaTakesTheThemesColors()
{
    const Palette palette = Palette::forTheme({});
    m_commands->setPaint(Paint(Paint::Depth::True, palette));
    QCOMPARE(m_commands->agenda(1, false), 0);
    m_outStream->flush();
    // Today in the accent, and each event's calendar as a dot in its sticker color.
    QVERIFY(m_out.contains(Paint::foreground(palette.colors().accent, Paint::Depth::True) +
                           u"Today"_s));
    const Event dentist = named(u"Dentist"_s, QDate(2026, 10, 7));
    const QString line = m_out.split(u'\n').filter(u"Dentist"_s).value(0);
    QVERIFY2(
        line.contains(Paint::foreground(palette.fill(dentist.color), Paint::Depth::True) + u"●"_s),
        qPrintable(line));

    // Declined events are struck through.
    m_source->respond(named(u"Vendor call"_s, QDate(2026, 10, 7)), u"declined"_s, false,
                      [](const QString &) {});
    m_out.clear();
    QCOMPARE(m_commands->agenda(1, false), 0);
    m_outStream->flush();
    QVERIFY2(m_out.contains(u"\033[9m\033[2mVendor call"_s), qPrintable(m_out));

    // Plain without, as when piped.
    m_out.clear();
    m_commands->setPaint(Paint());
    QCOMPARE(m_commands->agenda(1, false), 0);
    m_outStream->flush();
    QVERIFY(!m_out.contains(u'\033'));
    QVERIFY(!m_out.contains(u"●"_s));
}

void TestCli::agendaLeavesOutWorkPlaces()
{
    // The sample, working from home on the day of the agenda.
    class WorkingSource : public SampleSource
    {
    public:
        QList<Event> eventsBetween(const QDateTime &from, const QDateTime &to,
                                   const QTimeZone &tz) const override
        {
            QList<Event> events = SampleSource::eventsBetween(from, to, tz);
            Event home;
            home.uid = home.eventId = u"home"_s;
            home.calendarId = calendars().first().id;
            home.summary = u"Home"_s;
            home.allDay = true;
            home.workPlace = true;
            home.start = from;
            home.end = from.addDays(1);
            events.append(home);
            return events;
        }
    } source;
    Commands commands(source, *m_settings, *m_outStream, *m_errStream, kNow, QTimeZone::UTC);
    QCOMPARE(commands.agenda(1, true), 0);
    m_outStream->flush();
    QVERIFY(m_out.contains(u"\"Standup\""_s));
    QVERIFY(!m_out.contains(u"\"Home\""_s));
}

void TestCli::agendaGivesIdsToScripts()
{
    QCOMPARE(m_commands->agenda(1, true), 0);
    m_outStream->flush();
    const QJsonArray events = QJsonDocument::fromJson(m_out.toUtf8()).array();
    QVERIFY(!events.isEmpty());
    bool dentist = false;
    for (const QJsonValue &e : events) {
        // Only today's.
        QVERIFY(e[u"start"].toString().startsWith(u"2026-10-07"_s));
        if (e[u"title"].toString() == u"Dentist") {
            dentist = true;
            QCOMPARE(e[u"id"].toString(), u"personal/sample-3-16-0-2026-10-07"_s);
            QCOMPARE(e[u"start"].toString(), u"2026-10-07T16:00:00Z"_s);
            QVERIFY(!e[u"repeats"].toBool());
        }
    }
    QVERIFY(dentist);
}

void TestCli::hiddenCalendarsStayHidden()
{
    // Google does not show the focus calendar, and Callie has not seen it yet.
    class GoogleHidesFocus : public SampleSource
    {
    public:
        QList<CalendarInfo> calendars() const override
        {
            QList<CalendarInfo> list = SampleSource::calendars();
            for (CalendarInfo &c : list)
                c.enabled = c.id != u"focus";
            return list;
        }
    } source;
    Commands commands(source, *m_settings, *m_outStream, *m_errStream, kNow, QTimeZone::UTC);
    QCOMPARE(commands.agenda(7, true), 0);
    m_outStream->flush();
    QVERIFY(!m_out.isEmpty());
    for (const QJsonValue &e : QJsonDocument::fromJson(m_out.toUtf8()).array())
        QVERIFY(e[u"calendar"].toString() != u"focus");
    m_out.clear();
    QCOMPARE(commands.search(u"focus"_s, true), 0);
    m_outStream->flush();
    QCOMPARE(QJsonDocument::fromJson(m_out.toUtf8()).array().size(), 0);
    // Reading is not seeing: nothing was remembered or hidden for it.
    QVERIFY(m_settings->hiddenCalendars().isEmpty());

    // A calendar the user hides in Callie is left out too.
    m_out.clear();
    m_settings->setCalendarVisible(u"personal"_s, false);
    QCOMPARE(m_commands->agenda(1, true), 0);
    m_outStream->flush();
    for (const QJsonValue &e : QJsonDocument::fromJson(m_out.toUtf8()).array())
        QVERIFY(e[u"calendar"].toString() != u"personal");
    QVERIFY(!m_out.contains(u"Dentist"_s));
}

void TestCli::searchListsASeriesOnce()
{
    QCOMPARE(m_commands->search(u"standup"_s, true), 0);
    m_outStream->flush();
    const QJsonArray found = QJsonDocument::fromJson(m_out.toUtf8()).array();
    // The standups are one series, listed once by the next of them.
    QCOMPARE(found.size(), 1);
    QCOMPARE(found.first()[u"start"].toString(), u"2026-10-08T09:30:00Z"_s);

    // Finding nothing is not an error, and says so off stdout.
    m_out.clear();
    QCOMPARE(m_commands->search(u"standup nowhere"_s, false), 0);
    m_outStream->flush();
    QVERIFY(m_out.isEmpty());
    QCOMPARE(m_commands->search(u" "_s, false), 2);
}

void TestCli::invitesWaitingAnswerOnce()
{
    QCOMPARE(m_commands->invites(false), 0);
    m_outStream->flush();
    QCOMPARE(m_out.count(u"Vendor call"_s), 1);
    QCOMPARE(m_out.count(u"Berlin sync"_s), 1);
    QVERIFY(!m_out.contains(u"Retro"_s));
}

void TestCli::detachedOccurrencesStandAlone()
{
    // Next week's Berlin sync, renamed on its own, leaves its series.
    const QString id = named(u"Berlin sync"_s, QDate(2026, 10, 13)).eventId;
    QVERIFY(!id.isEmpty());
    EditOptions rename;
    rename.title = u"Berlin sync (moved room)"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, rename, u"this"_s, done); }), 0);
    QCOMPARE(named(u"Berlin sync"_s, QDate(2026, 10, 20)).summary, u"Berlin sync"_s);

    // So it waits for an answer of its own, beside the series.
    QCOMPARE(m_commands->invites(true), 0);
    m_outStream->flush();
    const QJsonArray invites = QJsonDocument::fromJson(m_out.toUtf8()).array();
    QJsonObject detached;
    int series = 0;
    for (const QJsonValue &invite : invites) {
        if (invite[u"title"] == u"Berlin sync (moved room)"_s)
            detached = invite.toObject();
        else if (invite[u"title"] == u"Berlin sync"_s)
            ++series;
    }
    QCOMPARE(series, 1);
    QVERIFY(!detached.isEmpty());
    QCOMPARE(detached[u"repeats"].toBool(), false);

    // And search finds it beside its series, not folded into it.
    m_out.clear();
    QCOMPARE(m_commands->search(u"berlin sync"_s, true), 0);
    m_outStream->flush();
    QStringList titles;
    for (const QJsonValue &found : QJsonDocument::fromJson(m_out.toUtf8()).array())
        titles.append(found[u"title"].toString());
    titles.sort();
    QCOMPARE(titles, (QStringList{u"Berlin sync"_s, u"Berlin sync (moved room)"_s}));

    // Changed, answered or given a repeat for all, it stays alone.
    rename.where = u"Room 4"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, rename, u"all"_s, done); }), 0);
    QCOMPARE(named(u"Berlin sync (moved room)"_s, QDate(2026, 10, 13)).location, u"Room 4"_s);
    QVERIFY(named(u"Berlin sync"_s, QDate(2026, 10, 20)).location.isEmpty());
    QCOMPARE(run([&](auto done) { m_commands->respond(id, u"yes"_s, u"all"_s, done); }), 0);
    QCOMPARE(named(u"Berlin sync (moved room)"_s, QDate(2026, 10, 13)).responseStatus,
             u"accepted"_s);
    QCOMPARE(named(u"Berlin sync"_s, QDate(2026, 10, 20)).responseStatus, u"needsAction"_s);
    EditOptions repeat;
    repeat.repeat = u"weekly"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, repeat, u"all"_s, done); }), 2);
    QVERIFY(m_err.contains(u"apart from its series"_s));
    QCOMPARE(run([&](auto done) { m_commands->remove(id, u"all"_s, done); }), 0);
    QCOMPARE(m_source->wholeSeries, (QList<bool>{false, false}));
}

void TestCli::addGoesInTheDefaultCalendar()
{
    m_settings->setDefaultCalendar(u"personal"_s);
    QCOMPARE(run([this](auto done) { m_commands->add(u"Pottery friday 6-8pm"_s, {}, done); }), 0);
    const Event pottery = named(u"Pottery"_s, QDate(2026, 10, 9));
    QCOMPARE(pottery.calendarId, u"personal"_s);
    QCOMPARE(pottery.start, at(9, 18));
    // Quiet on success.
    QVERIFY(m_out.isEmpty());

    // A calendar by name, and one that is not there.
    QCOMPARE(run([this](auto done) { m_commands->add(u"Gym saturday 9am"_s, u"focus"_s, done); }),
             0);
    QCOMPARE(named(u"Gym"_s, QDate(2026, 10, 10)).calendarId, u"focus"_s);
    QCOMPARE(run([this](auto done) { m_commands->add(u"Gym sunday 9am"_s, u"Nope"_s, done); }), 1);
    QVERIFY(m_err.contains(u"Nope"_s));
}

void TestCli::editMovesAndKeepsTheLength()
{
    const QString id = u"sample-3-16-0-2026-10-07"_s;
    EditOptions options;
    options.start = u"friday 3pm"_s;
    options.where = u"New clinic"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 0);
    const Event moved = named(u"Dentist"_s, QDate(2026, 10, 9));
    QCOMPARE(moved.start, at(9, 15));
    QCOMPARE(moved.end, at(9, 16));
    QCOMPARE(moved.location, u"New clinic"_s);
}

void TestCli::editMarksOptionalGuests()
{
    EditOptions options;
    options.optionalGuests = QStringList{u"priya@example.com"_s};
    QCOMPARE(
        run([&](auto done) { m_commands->edit(u"sample-1-9-30-2026-10-05"_s, options, {}, done); }),
        0);
    QList<Guest> guests = named(u"Standup"_s, QDate(2026, 10, 5)).guests;
    QCOMPARE(guests.size(), 3);
    QVERIFY(guests.at(0).optional);
    QVERIFY(!guests.at(1).optional);
}

void TestCli::editSetsRemindersAndATimeZone()
{
    const QString id = u"sample-3-16-0-2026-10-07"_s;
    const auto edited = [&](EditOptions options) {
        return run([&](auto done) { m_commands->edit(id, options, {}, done); });
    };
    const auto dentist = [this] { return named(u"Dentist"_s, QDate(2026, 10, 7)); };
    EditOptions options;
    options.remind = u"10m, 1h"_s;
    QCOMPARE(edited(options), 0);
    QVERIFY(dentist().remindersKnown);
    QCOMPARE(dentist().reminders, (QList<int>{10, 60}));
    options.remind = u"none"_s;
    QCOMPARE(edited(options), 0);
    QVERIFY(dentist().remindersKnown && dentist().reminders.isEmpty());
    // The calendar's own come back; till its next sync, Callie's default.
    options.remind = u"default"_s;
    QCOMPARE(edited(options), 0);
    QVERIFY(!dentist().remindersKnown);
    // What it cannot keep, or read, is refused.
    options.remind = u"soon"_s;
    QCOMPARE(edited(options), 2);
    options.remind = u"1m,2m,3m,4m,5m,6m"_s;
    QCOMPARE(edited(options), 2);
    options.remind = u"5w"_s;
    QCOMPARE(edited(options), 2);
    options.remind = u"99999999999"_s;
    QCOMPARE(edited(options), 2);
    options.remind = u"99999999w"_s;
    QCOMPARE(edited(options), 2);

    // A new zone keeps the clock times, so the event moves to that hour there.
    EditOptions zone;
    zone.zone = u"Asia/Tokyo"_s;
    QCOMPARE(edited(zone), 0);
    const Event moved = dentist();
    QCOMPARE(moved.zone, u"Asia/Tokyo"_s);
    QCOMPARE(moved.start.toTimeZone(QTimeZone("Asia/Tokyo")).time(), QTime(16, 0));
    QCOMPARE(moved.end.toTimeZone(QTimeZone("Asia/Tokyo")).time(), QTime(17, 0));
    // Only the end given, the start keeps the event's own zone's clock time, not Callie's.
    zone.zone = u"Europe/Berlin"_s;
    zone.end = u"18:00"_s;
    QCOMPARE(edited(zone), 0);
    const QTimeZone berlin("Europe/Berlin");
    QCOMPARE(dentist().start.toTimeZone(berlin).time(), QTime(16, 0));
    QCOMPARE(dentist().end.toTimeZone(berlin).time(), QTime(18, 0));
    zone.end.reset();
    zone.zone = u"Mars/Base"_s;
    QCOMPARE(edited(zone), 2);

    // Reminders read and written back as typed.
    QCOMPARE(remindersOf(u"1h 30"_s), (QList<int>{60, 30}));
    QCOMPARE(remindersOf(u"2d,1w"_s), (QList<int>{2880, 10080}));
    QVERIFY(!remindersOf(u"default"_s));
    QCOMPARE(remindersText({10, 60, 1440, 10080, 90}), u"10m, 1h, 1d, 1w, 90m"_s);
    QCOMPARE(remindersText({}), u"none"_s);
}

void TestCli::editMovesToAnotherCalendar()
{
    const QString id = u"sample-3-16-0-2026-10-07"_s;
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).calendarId, u"personal"_s);
    EditOptions options;
    options.calendar = u"Work"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 0);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).calendarId, u"work"_s);

    // Only a calendar that takes events, and moving to where it is changes nothing.
    options.calendar = u"Nope"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 2);
    QVERIFY(m_err.contains(u"Nope"_s));
    options.calendar = u"work"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 2);
}

void TestCli::editVideoMakesAZoomMeetingWhenChosen()
{
    FakeHttpServer server;
    server.handler = [](const FakeHttpServer::Request &request) {
        if (request.target.startsWith("/oauth/token"))
            return FakeHttpServer::Response(
                200, R"({"access_token":"at","refresh_token":"rt2","expires_in":3600})");
        return FakeHttpServer::Response(201, R"({"join_url":"https://zoom.us/j/7"})");
    };
    FakeTokenStore tokens;
    tokens.secrets.insert(u"sam@example.com"_s, u"rt1"_s);
    Zoom zoom(ZoomClientConfig{u"app"_s}, tokens, *m_settings);
    zoom.setEndpoints(server.url(u"/v2/"_s), server.url(u"/oauth/authorize"_s),
                      server.url(u"/oauth/token"_s));
    m_commands->setZoom(&zoom);
    m_settings->addZoomAccount(u"sam@example.com"_s);
    m_settings->setVideoCallService(u"zoom"_s);

    const QString id = u"sample-3-16-0-2026-10-07"_s;
    const QString where = named(u"Dentist"_s, QDate(2026, 10, 7)).location;
    // Zoom answers over the network, so the command ends a moment later.
    const auto edit = [this, &id](const EditOptions &options) {
        int code = -1;
        m_commands->edit(id, options, {}, [&code](int c) { code = c; });
        return QTest::qWaitFor([&code] { return code != -1; }, 5000) ? code : -1;
    };
    EditOptions options;
    options.video = true;
    QCOMPARE(edit(options), 0);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).location, where + u" https://zoom.us/j/7"_s);
    // Asked again, it keeps the meeting it has.
    QCOMPARE(edit(options), 0);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).location, where + u" https://zoom.us/j/7"_s);
    const auto meetings = std::ranges::count_if(
        server.requests, [](const auto &request) { return request.target.contains("/meetings"); });
    QCOMPARE(meetings, 1);
    options.video = false;
    QCOMPARE(edit(options), 0);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).location, where);
    m_commands->setZoom(nullptr);
}

void TestCli::callsAreReadAsEditTakesThem()
{
    const auto read = [](const QString &text) {
        EditOptions options;
        return readCall(text, options) ? std::optional(options) : std::nullopt;
    };
    QCOMPARE(read(u"on"_s)->video, true);
    QCOMPARE(read(u"Yes"_s)->video, true);
    QCOMPARE(read(u"off"_s)->video, false);
    QCOMPARE(read(QString())->video, false);
    QCOMPARE(read(u" https://zoom.us/j/1 "_s)->callLink, QUrl(u"https://zoom.us/j/1"_s));
    // A link that is not a call would not read back as one, so it is not taken.
    QVERIFY(!read(u"https://example.com/room"_s));
    QVERIFY(!read(u"https://zoom.us/j/1 and more"_s));
    QVERIFY(!read(u"maybe"_s));
}

void TestCli::editVideoTakesACallsLink()
{
    // A link of one's own goes in Where, replacing the one there, and off takes it out.
    const QString id = u"sample-3-16-0-2026-10-07"_s;
    const QString where = named(u"Dentist"_s, QDate(2026, 10, 7)).location;
    EditOptions options;
    options.callLink = QUrl(u"https://zoom.us/j/1"_s);
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 0);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).location, where + u" https://zoom.us/j/1"_s);
    options.callLink = QUrl(u"https://meet.jit.si/OurRoom"_s);
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 0);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).location,
             where + u" https://meet.jit.si/OurRoom"_s);
    EditOptions off;
    off.video = false;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, off, {}, done); }), 0);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).location, where);
}

void TestCli::editAllDayEndsOnItsLastDay()
{
    EditOptions options;
    options.allDay = true;
    options.start = u"2026-10-08"_s;
    options.end = u"2026-10-09"_s;
    QCOMPARE(
        run([&](auto done) { m_commands->edit(u"sample-3-16-0-2026-10-07"_s, options, {}, done); }),
        0);
    const Event trip = named(u"Dentist"_s, QDate(2026, 10, 8));
    QVERIFY(trip.allDay);
    // --json gives the last day back, as --end took it.
    QCOMPARE(m_commands->agenda(3, true), 0);
    m_outStream->flush();
    bool listed = false;
    for (const QJsonValue &e : QJsonDocument::fromJson(m_out.toUtf8()).array()) {
        if (e[u"title"].toString() == u"Dentist" && e[u"allDay"].toBool()) {
            listed = true;
            QCOMPARE(e[u"start"].toString(), u"2026-10-08"_s);
            QCOMPARE(e[u"end"].toString(), u"2026-10-09"_s);
        }
    }
    QVERIFY(listed);
    QCOMPARE(trip.start.date(), QDate(2026, 10, 8));
    QCOMPARE(trip.end.date(), QDate(2026, 10, 10));
}

void TestCli::repeatIsForTheWholeSeries()
{
    // The Wednesday standup is a call, so a series.
    const QString id = u"sample-3-9-30-2026-10-07"_s;
    EditOptions options;
    options.repeat = u"daily"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 2);
    QVERIFY(m_err.contains(u"--scope"_s));
    options.repeat = u"fortnightly"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, u"all"_s, done); }), 2);

    EditOptions rename;
    rename.title = u"Daily"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, rename, u"all"_s, done); }), 0);
    QCOMPARE(named(u"Daily"_s, QDate(2026, 10, 14)).summary, u"Daily"_s);
}

void TestCli::aRepeatOnAnotherDayMovesTheEvent()
{
    const auto restore = qScopeGuard([was = QLocale()] { QLocale::setDefault(was); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    // The Dentist at four on Wednesday, October 7th, made to repeat on the 10th.
    const QString id = u"sample-3-16-0-2026-10-07"_s;
    const Event before = named(u"Dentist"_s, QDate(2026, 10, 7));
    EditOptions options;
    options.repeat = u"monthly on the 10th"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, options, {}, done); }), 0);
    QVERIFY2(m_out.contains(u"Moved to Saturday, October 10"_s), qPrintable(m_out));
    const Event after = named(u"Dentist"_s, QDate(2026, 10, 10));
    QCOMPARE(after.start, before.start.addDays(3));
    QCOMPARE(after.end, before.end.addDays(3));
}

void TestCli::aRepeatMovesTheEventOnItsOwnClock()
{
    // An event on another zone's clock moves on that clock: at four in Berlin, though Berlin's
    // summer time ends on October 25th.
    const QString id = u"sample-3-16-0-2026-10-07"_s;
    EditOptions berlin;
    berlin.zone = u"Europe/Berlin"_s;
    berlin.start = u"2026-10-07 16:00"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, berlin, {}, done); }), 0);
    EditOptions later;
    later.repeat = u"monthly on the 31st"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, later, {}, done); }), 0);
    // Found by its id over the month.
    const QDateTime from(QDate(2026, 10, 1), QTime(0, 0), QTimeZone::UTC);
    const QList<Event> month = m_source->eventsBetween(from, from.addMonths(1), QTimeZone::UTC);
    const auto found = std::ranges::find(month, id, &Event::eventId);
    QVERIFY(found != month.cend());
    const Event moved = *found;
    QCOMPARE(moved.start.toTimeZone(QTimeZone("Europe/Berlin")).date(), QDate(2026, 10, 31));
    QCOMPARE(moved.zone, u"Europe/Berlin"_s);
    QCOMPARE(moved.start.toTimeZone(QTimeZone("Europe/Berlin")).time(), QTime(16, 0));

    // Its day is that clock's too: half past midnight in Berlin is still the day before here.
    EditOptions early;
    early.start = u"2026-10-07 00:30"_s;
    early.zone = u"Europe/Berlin"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, early, {}, done); }), 0);
    EditOptions ninth;
    ninth.repeat = u"monthly on the 9th"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, ninth, u"all"_s, done); }), 0);
    const QList<Event> after = m_source->eventsBetween(from, from.addMonths(1), QTimeZone::UTC);
    const auto again = std::ranges::find(after, id, &Event::eventId);
    QVERIFY(again != after.cend());
    QCOMPARE(again->start.toTimeZone(QTimeZone("Europe/Berlin")),
             QDateTime(QDate(2026, 10, 9), QTime(0, 30), QTimeZone("Europe/Berlin")));
    QVERIFY2(again->recurrence.join(u' ').contains(u"BYMONTHDAY=9"_s),
             qPrintable(again->recurrence.join(u' ')));
}

void TestCli::mistakesAreReportedNotMade()
{
    QCOMPARE(run([this](auto done) { m_commands->edit(u"nope"_s, {}, {}, done); }), 1);
    QVERIFY(m_err.contains(u"--json"_s));
    const QString id = u"sample-3-16-0-2026-10-07"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, {}, {}, done); }), 2);
    EditOptions backwards;
    backwards.start = u"17:00"_s;
    backwards.end = u"16:00"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, backwards, {}, done); }), 2);
    EditOptions unreadable;
    unreadable.start = u"someday"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, unreadable, {}, done); }), 2);
    QCOMPARE(run([&](auto done) { m_commands->edit(id, {}, u"sometimes"_s, done); }), 2);
    QCOMPARE(named(u"Dentist"_s, QDate(2026, 10, 7)).start, at(7, 16));
}

void TestCli::respondAndDelete()
{
    const QString vendor = u"sample-3-10-30-2026-10-07"_s;
    QCOMPARE(run([&](auto done) { m_commands->respond(vendor, u"maybe"_s, {}, done); }), 0);
    QCOMPARE(named(u"Vendor call"_s, QDate(2026, 10, 7)).responseStatus, u"tentative"_s);
    QCOMPARE(run([&](auto done) { m_commands->respond(vendor, u"perhaps"_s, {}, done); }), 2);
    // Not an invitation.
    QCOMPARE(run([&](auto done) {
                 m_commands->respond(u"sample-3-16-0-2026-10-07"_s, u"yes"_s, {}, done);
             }),
             1);

    QCOMPARE(run([&](auto done) { m_commands->remove(vendor, {}, done); }), 0);
    QVERIFY(named(u"Vendor call"_s, QDate(2026, 10, 7)).summary.isEmpty());
    QCOMPARE(run([&](auto done) {
                 m_commands->remove(u"sample-3-16-0-2026-10-07"_s, u"following"_s, done);
             }),
             2);
}

void TestCli::duplicateKeepsTheLength()
{
    QCOMPARE(run([this](auto done) {
                 m_commands->duplicate(u"sample-3-16-0-2026-10-07"_s, u"2026-10-08 10:00"_s, done);
             }),
             0);
    const Event copy = named(u"Dentist"_s, QDate(2026, 10, 8));
    QCOMPARE(copy.start, at(8, 10));
    QCOMPARE(copy.end, at(8, 11));
    QCOMPARE(copy.location, u"Clinic"_s);
}

void TestCli::whenReadsDaysAndTimes()
{
    const QDate day(2026, 10, 7);
    QCOMPARE(*m_commands->when(u"2026-10-08 15:00"_s, day), at(8, 15));
    QCOMPARE(*m_commands->when(u"2026-10-08T15:30"_s, day), at(8, 15, 30));
    QCOMPARE(*m_commands->when(u"2026-10-08"_s, day), at(8, 0));
    QCOMPARE(*m_commands->when(u"9:15"_s, day), at(7, 9, 15));
    QCOMPARE(*m_commands->when(u"tomorrow 3pm"_s, day), at(8, 15));
    QVERIFY(!m_commands->when(u"someday"_s, day));
    QCOMPARE(*m_commands->when(u"2026-10-08T15:00:00"_s, day), at(8, 15));
    // A date with words after it is read as words, not cut to midnight.
    QCOMPARE(*m_commands->when(u"2026-10-08 3pm"_s, day), at(8, 15));
}

void TestCli::idsNameTheirCalendar()
{
    EditOptions rename;
    rename.title = u"Orthodontist"_s;
    QCOMPARE(run([&](auto done) {
                 m_commands->edit(u"work/sample-3-16-0-2026-10-07"_s, rename, {}, done);
             }),
             1);
    QCOMPARE(run([&](auto done) {
                 m_commands->edit(u"personal/sample-3-16-0-2026-10-07"_s, rename, {}, done);
             }),
             0);
    QCOMPARE(named(u"Orthodontist"_s, QDate(2026, 10, 7)).calendarId, u"personal"_s);
}

void TestCli::allDayKeepsItsDaysAcrossAClockChange()
{
    // New York springs forward on 8 March 2026, a 23-hour day.
    const QTimeZone york("America/New_York");
    Commands commands(*m_source, *m_settings, *m_outStream, *m_errStream,
                      QDateTime(QDate(2026, 3, 1), QTime(12, 0), york), york);
    QCOMPARE(run([&](auto done) { commands.add(u"Trip 2026-03-05"_s, {}, done); }), 0);
    const QDateTime from(QDate(2026, 3, 5), QTime(0, 0), york);
    QString id;
    for (const Event &e : m_source->eventsBetween(from, from.addDays(1), york)) {
        if (e.summary == u"Trip")
            id = e.calendarId + u'/' + e.eventId;
    }
    QVERIFY(!id.isEmpty());
    EditOptions options;
    options.start = u"2026-03-08"_s;
    QCOMPARE(run([&](auto done) { commands.edit(id, options, {}, done); }), 0);
    const QDateTime moved(QDate(2026, 3, 8), QTime(0, 0), york);
    for (const Event &e : m_source->eventsBetween(moved, moved.addDays(1), york)) {
        if (e.summary == u"Trip") {
            QCOMPARE(e.start.date(), QDate(2026, 3, 8));
            QCOMPARE(e.end.toTimeZone(york).date(), QDate(2026, 3, 9));
            return;
        }
    }
    QFAIL("the trip did not move");
}

void TestCli::timedKeepsTheEndGiven()
{
    // Dentist made all day, then given times again with only an end.
    const QString id = u"personal/sample-3-16-0-2026-10-07"_s;
    EditOptions allDay;
    allDay.allDay = true;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, allDay, {}, done); }), 0);
    EditOptions timed;
    timed.allDay = false;
    timed.end = u"11:30"_s;
    QCOMPARE(run([&](auto done) { m_commands->edit(id, timed, {}, done); }), 0);
    const Event dentist = named(u"Dentist"_s, QDate(2026, 10, 7));
    QVERIFY(!dentist.allDay);
    QCOMPARE(dentist.start, at(7, 9));
    QCOMPARE(dentist.end, at(7, 11, 30));
}

void TestCli::sharedIdsNeedTheirCalendar()
{
    SharedSource shared;
    Commands commands(shared, *m_settings, *m_outStream, *m_errStream, kNow, QTimeZone::UTC);
    QCOMPARE(run([&](auto done) { commands.remove(u"sample-3-16-0-2026-10-07"_s, {}, done); }), 1);
    QVERIFY(m_err.contains(u"more than one calendar"_s));

    // An invitation in two calendars is listed in each, so either can be answered.
    m_out.clear();
    QCOMPARE(commands.invites(true), 0);
    m_outStream->flush();
    QCOMPARE(m_out.count(u"\"Vendor call\""_s), 2);

    QCOMPARE(run([&](auto done) { commands.remove(u"work/sample-3-16-0-2026-10-07"_s, {}, done); }),
             0);
}

void TestCli::hiddenCopiesLeaveIdsAlone()
{
    HiddenCopySource source;
    Commands commands(source, *m_settings, *m_outStream, *m_errStream, kNow, QTimeZone::UTC);
    // Only the shown copy is listed, so its id alone names it.
    QCOMPARE(commands.invites(true), 0);
    m_outStream->flush();
    QCOMPARE(m_out.count(u"\"Vendor call\""_s), 1);
    QCOMPARE(run([&](auto done) { commands.remove(u"sample-3-10-30-2026-10-07"_s, {}, done); }), 0);
    QVERIFY(m_err.isEmpty());
}

void TestCli::settingsReadAndChange()
{
    QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, {}, {}), 0);
    m_outStream->flush();
    QVERIFY(m_out.contains(u"viMode\tfalse\n"_s));
    QVERIFY(m_out.contains(u"timeFormat\tLocale\n"_s));
    // Callie's own bookkeeping is not for the user.
    QVERIFY(!m_out.contains(u"lastSeenVersion"_s));

    m_out.clear();
    QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, u"viMode"_s, u"on"_s), 0);
    QVERIFY(m_settings->viMode());
    m_outStream->flush();
    QVERIFY(m_out.isEmpty());
    QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, u"timeFormat"_s,
                                u"TwelveHour"_s),
             0);
    QCOMPARE(m_settings->timeFormat(), Settings::TimeFormat::TwelveHour);
    QCOMPARE(
        Commands::settings(*m_settings, *m_outStream, *m_errStream, u"leaderTimeout"_s, u"1500"_s),
        0);
    QCOMPARE(m_settings->leaderTimeout(), 1500);

    // What a setting refuses, or cannot read, is a mistake.
    for (const auto &[name, value] :
         {std::pair(u"leaderKey"_s, u"x"_s), std::pair(u"viMode"_s, u"maybe"_s),
          std::pair(u"timeFormat"_s, u"Sundial"_s), std::pair(u"lastSeenVersion"_s, u"9"_s),
          std::pair(u"nope"_s, u"1"_s)})
        QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, name, value), 2);
    QCOMPARE(m_settings->leaderKey(), u","_s);

    // A zone or time a setting would change into something else is refused,
    // and what was there stays.
    m_settings->setTimeZoneId(u"Europe/Berlin"_s);
    QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, u"timeZoneId"_s,
                                u"Nowhere/Nope"_s),
             2);
    QCOMPARE(m_settings->timeZoneId(), u"Europe/Berlin"_s);
    QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, u"workStart"_s, u"5000"_s),
             2);
    QCOMPARE(m_settings->workStart(), 9 * 60);
    QCOMPARE(m_settings->workEnd(), 17 * 60);
    QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, u"workEnd"_s, u"0"_s), 2);
    QCOMPARE(m_settings->workStart(), 9 * 60);
    QCOMPARE(m_settings->workEnd(), 17 * 60);
    // An empty zone means the system's, and is taken.
    QCOMPARE(Commands::settings(*m_settings, *m_outStream, *m_errStream, u"timeZoneId"_s,
                                std::optional(QString())),
             0);
    QVERIFY(m_settings->timeZoneId().isEmpty());
}

void TestCli::calendarsAndAccountsTakeNewLooks()
{
    QCOMPARE(m_commands->calendarLook(u"rename"_s, u"Focus"_s, u"Deep work"_s), 0);
    QCOMPARE(m_settings->calendarLooks().value(u"focus"_s).toMap().value(u"name"_s).toString(),
             u"Deep work"_s);
    QCOMPARE(m_commands->calendarLook(u"color"_s, u"focus"_s, u"#e86a92"_s), 0);
    QCOMPARE(m_commands->calendarLook(u"color"_s, u"focus"_s, u"pinkish"_s), 2);
    QCOMPARE(m_commands->calendarLook(u"hide"_s, u"Personal"_s, {}), 0);
    QVERIFY(m_settings->hiddenCalendars().contains(u"personal"_s));
    QCOMPARE(m_commands->calendarLook(u"show"_s, u"personal"_s, {}), 0);
    QVERIFY(m_settings->hiddenCalendars().isEmpty());
    QCOMPARE(m_commands->calendarLook(u"reset"_s, u"focus"_s, {}), 0);
    QVERIFY(m_settings->calendarLooks().isEmpty());
    QCOMPARE(m_commands->calendarLook(u"hide"_s, u"Nope"_s, {}), 1);
    // A name two calendars share needs the id instead.
    {
        // Names as the sidebar shows them, which the source reads through its looks.
        class Named : public SampleSource
        {
        public:
            QList<CalendarInfo> calendars() const override
            {
                QList<CalendarInfo> list = SampleSource::calendars();
                for (CalendarInfo &c : list) {
                    if (c.id != u"personal")
                        c.displayName = u"Shared"_s;
                }
                return list;
            }
        } named;
        Commands commands(named, *m_settings, *m_outStream, *m_errStream, kNow, QTimeZone::UTC);
        QCOMPARE(commands.calendarLook(u"hide"_s, u"shared"_s, {}), 2);
        QVERIFY(m_err.contains(u"work, focus"_s));
        QVERIFY(m_settings->hiddenCalendars().isEmpty());
        QCOMPARE(commands.calendarLook(u"hide"_s, u"work"_s, {}), 0);
    }
    m_settings->setCalendarVisible(u"work"_s, true);
    QCOMPARE(m_commands->calendarLook(u"paint"_s, u"focus"_s, {}), 2);
    QCOMPARE(m_commands->calendarLook(u"list"_s, {}, {}), 2);
    // Quiet on success: only what was asked for goes to stdout.
    m_outStream->flush();
    QVERIFY(m_out.isEmpty());

    QCOMPARE(m_commands->renameAccount(u"sam@work.example"_s, u"Work"_s), 0);
    QCOMPARE(m_settings->accountName(u"sam@work.example"_s), u"Work"_s);
    QCOMPARE(m_commands->renameAccount(u"nobody@example.com"_s, u"Nobody"_s), 1);
}

void TestCli::contactsFindGuestsAndContacts()
{
    ContactBook book({});
    book.setContacts(u"me@example.com"_s, {{u"Priya Rao"_s, u"prao@example.org"_s}});
    QCOMPARE(m_commands->contacts(book, u"priya"_s, false), 0);
    m_outStream->flush();
    // The sample's Priya from her events, and the contact.
    QCOMPARE(m_out, u"priya@example.com\tPriya\nprao@example.org\tPriya Rao\n"_s);
    QCOMPARE(m_commands->contacts(book, {}, false), 2);
}

void TestCli::importPicksItsCalendar()
{
    QTemporaryDir dir;
    LocalCalendars local(dir.filePath(u"calendars"_s));
    const QString party = dir.filePath(u"party.ics"_s);
    QFile file(party);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//EN\r\nBEGIN:VEVENT\r\n"
               "UID:p\r\nDTSTART:20261009T190000Z\r\nDTEND:20261009T230000Z\r\n"
               "SUMMARY:Party\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
    file.close();
    const auto import = [&](const QString &path, const QString &calendar) {
        m_out.clear();
        m_err.clear();
        const int code =
            Commands::importFile(local, local, path, calendar, *m_outStream, *m_errStream);
        m_outStream->flush();
        m_errStream->flush();
        return code;
    };

    // With nowhere to put them, a calendar named after the file.
    QCOMPARE(import(party, {}), 0);
    QCOMPARE(m_out, u"Added 1 event to party.\n"_s);
    // Again, into the only one there, which keeps one copy.
    QCOMPARE(import(party, {}), 0);
    const QDateTime day(QDate(2026, 10, 9), QTime(0, 0), QTimeZone::UTC);
    QCOMPARE(local.eventsBetween(day, day.addDays(1), QTimeZone::UTC).size(), 1);

    QString error;
    local.create(u"Home"_s, {}, &error);
    QCOMPARE(import(party, {}), 2);
    QVERIFY(m_err.contains(u"--calendar"_s));
    QCOMPARE(import(party, u"home"_s), 0);
    QCOMPARE(import(party, u"Work"_s), 1);
    QCOMPARE(import(dir.filePath(u"missing.ics"_s), {}), 1);
    QCOMPARE(import({}, {}), 2);
    QFile notes(dir.filePath(u"notes.ics"_s));
    QVERIFY(notes.open(QIODevice::WriteOnly));
    notes.write("not a calendar");
    notes.close();
    QCOMPARE(import(notes.fileName(), u"home"_s), 1);
}

void TestCli::importReachesCalendarsElsewhere()
{
    QTemporaryDir dir;
    LocalCalendars local(dir.filePath(u"calendars"_s));
    TakingSource elsewhere;
    CombinedSource calendars;
    calendars.setSources({&local, &elsewhere});
    const QString party = dir.filePath(u"party.ics"_s);
    QFile file(party);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//EN\r\nBEGIN:VEVENT\r\n"
               "UID:p\r\nDTSTART:20261009T190000Z\r\nDTEND:20261009T230000Z\r\n"
               "SUMMARY:Party\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
    file.close();
    const auto import = [&](const QString &calendar) {
        m_out.clear();
        m_err.clear();
        const int code =
            Commands::importFile(calendars, local, party, calendar, *m_outStream, *m_errStream);
        m_outStream->flush();
        m_errStream->flush();
        return code;
    };

    // Named, a calendar of an account takes them, answering later.
    QCOMPARE(import(u"Work"_s), 0);
    QCOMPARE(elsewhere.into, u"work"_s);
    QCOMPARE(m_out, u"Added 1 event to Work.\n"_s);
    QVERIFY(local.calendars().isEmpty());

    // Turned down part way, it says what went in and why the rest did not.
    elsewhere.error = u"Google could not import the events: Forbidden"_s;
    QCOMPARE(import(u"work"_s), 1);
    QVERIFY(m_err.contains(u"1 event went in"_s));
    QVERIFY(m_err.contains(u"Forbidden"_s));

    // A calendar that takes no events is not offered.
    elsewhere.error.clear();
    QCOMPARE(import(u"Nowhere"_s), 1);
    QVERIFY(m_err.contains(u"no calendar that takes events"_s));
}

void TestCli::removingAServerCalendarAsksFirst()
{
    QTemporaryDir dir;
    LocalCalendars local(dir.filePath(u"calendars"_s));
    QString error;
    local.create(u"Home"_s, {}, &error);
    FakeCalDavServer server;
    server.addCalendar("club", "Club");
    server.addCalendar("home", "Home");
    QNetworkAccessManager network;
    FakeTokenStore tokens;
    tokens.secrets.insert(u"me@example.com"_s, u"app-password"_s);
    CalDavSource caldav(dir.filePath(u"caldav"_s), &network, &tokens);
    caldav.setAccounts({{u"me@example.com"_s, server.url(), u"me"_s}});
    QSignalSpy synced(&caldav, &CalDavSource::synced);
    caldav.refresh();
    QVERIFY(synced.wait(5000));
    const auto remove = [&](const QString &name, bool yes, const QString &typed, bool asked) {
        m_out.clear();
        m_err.clear();
        QString answer = typed;
        QTextStream answers(&answer);
        const int code = Commands::removeCalendar(
            local, caldav, name, yes, asked ? &answers : nullptr, *m_outStream, *m_errStream);
        m_outStream->flush();
        m_errStream->flush();
        return code;
    };

    // Two calendars with one name: the id picks.
    QCOMPARE(remove(u"Home"_s, false, {}, false), 2);
    // Not a person at the keyboard: nothing without --yes.
    QCOMPARE(remove(u"Club"_s, false, {}, false), 1);
    QVERIFY(m_err.contains(u"--yes"_s));
    // Asked, and told no.
    QCOMPARE(remove(u"Club"_s, false, u"n\n"_s, true), 1);
    QVERIFY(server.calendars.contains(FakeCalDavServer::calendarPath("club")));
    // Asked, and told yes.
    QCOMPARE(remove(u"Club"_s, false, u"y\n"_s, true), 0);
    QVERIFY(!server.calendars.contains(FakeCalDavServer::calendarPath("club")));
    QVERIFY(m_out.contains(u"Deleted Club"_s));
    // The one here goes to the trash, with no question; the test's, not the desktop's.
    const QByteArray dataHome = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", dir.path().toUtf8());
    QCOMPARE(remove(u"local:home"_s, false, {}, false), 0);
    qputenv("XDG_DATA_HOME", dataHome);
    QVERIFY(local.calendars().isEmpty());
    // --yes deletes on the server without asking.
    QCOMPARE(remove(u"Home"_s, true, {}, false), 0);
    QVERIFY(!server.calendars.contains(FakeCalDavServer::calendarPath("home")));
}

void TestCli::exportWritesTheCalendar()
{
    QTemporaryDir dir;
    LocalCalendars local(dir.filePath(u"calendars"_s));
    QString error;
    const QString home = local.create(u"Home"_s, {}, &error);
    QCOMPARE(local.importEvents(home,
                                ics::parse("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//EN\r\n"
                                           "BEGIN:VEVENT\r\nUID:p\r\nDTSTART:20261009T190000Z\r\n"
                                           "DTEND:20261009T230000Z\r\nSUMMARY:Party\r\n"
                                           "END:VEVENT\r\nEND:VCALENDAR\r\n"),
                                &error),
             1);
    Commands commands(local, *m_settings, *m_outStream, *m_errStream, kNow, QTimeZone::UTC);
    const auto run = [&](const QString &calendar, const QString &file) {
        m_out.clear();
        m_err.clear();
        const int code = commands.exportCalendar(calendar, file);
        m_outStream->flush();
        m_errStream->flush();
        return code;
    };

    // To the output, then to a file, by name.
    QCOMPARE(run(u"home"_s, {}), 0);
    QVERIFY(m_out.contains(u"SUMMARY:Party"_s));
    const QString path = dir.filePath(u"home.ics"_s);
    QCOMPARE(run(u"Home"_s, path), 0);
    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(ics::parse(saved.readAll()).size(), 1);
    QCOMPARE(run(u"Work"_s, {}), 1);
    QCOMPARE(run({}, {}), 2);
}

void TestCli::aMicrosoftAccountIsRenamedByItsAddress()
{
    // Calendars of a Microsoft account, which go by microsoft: and the address.
    struct Outlook : SampleSource
    {
        QList<CalendarInfo> calendars() const override
        {
            QList<CalendarInfo> list = SampleSource::calendars();
            for (CalendarInfo &calendar : list)
                calendar.account = u"microsoft:me@outlook.com"_s;
            return list;
        }
    } outlook;
    Commands commands(outlook, *m_settings, *m_outStream, *m_errStream, kNow, QTimeZone::UTC);
    QCOMPARE(commands.renameAccount(u"me@outlook.com"_s, u"Outlook"_s), 0);
    QCOMPARE(m_settings->accountName(u"microsoft:me@outlook.com"_s), u"Outlook"_s);
    QCOMPARE(commands.renameAccount(u"microsoft:me@outlook.com"_s, u"Mail"_s), 0);
    QCOMPARE(m_settings->accountName(u"microsoft:me@outlook.com"_s), u"Mail"_s);
    QCOMPARE(commands.renameAccount(u"nobody@outlook.com"_s, u"X"_s), 1);
}

QTEST_GUILESS_MAIN(TestCli)
#include "tst_cli.moc"
