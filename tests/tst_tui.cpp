#include "Tui.h"
#include "TuiState.h"
#include "greylock/cli/Palette.h"

#include "callie/ContactBook.h"
#include "callie/QueuedSource.h"
#include "callie/QuickAdd.h"
#include "callie/Repeat.h"
#include "callie/SampleSource.h"
#include "callie/Settings.h"

#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <QTimer>
#include <ftxui/screen/string.hpp>

#include <fcntl.h>
#include <unistd.h>

using namespace callie;
using namespace callie::cli;
using namespace Qt::StringLiterals;

namespace {

const QDateTime kNow(QDate(2026, 10, 7), QTime(13, 40), QTimeZone::UTC);

/// A few fixed events.
class FixedSource : public CalendarSource
{
public:
    explicit FixedSource(QList<Event> events) : m_events(std::move(events)) {}

    QString sourceId() const override { return u"fixed"_s; }
    QList<CalendarInfo> calendars() const override { return {}; }
    void refresh() override {}
    QList<Event> eventsBetween(const QDateTime &from, const QDateTime &to,
                               const QTimeZone &) const override
    {
        QList<Event> out;
        for (const Event &e : m_events) {
            if (e.end > from && e.start < to)
                out.append(e);
        }
        return out;
    }

private:
    QList<Event> m_events;
};

} // namespace

/// Saves an event as a small .ics naming its uid, as a calendar that can be saved as a file does.
class ExportingSource : public SampleSource
{
public:
    QByteArray exportEvents(const QString &, const QString &uid, QString *) const override
    {
        return "BEGIN:VCALENDAR\r\nUID:" + uid.toUtf8() + "\r\nEND:VCALENDAR\r\n";
    }
};

/// Says a move is done before it shows, as Google's cache catches up a moment after.
class LaggingSource : public SampleSource
{
public:
    void transferEvent(const Event &event, const QString &calendarId, Created done) override
    {
        // Copied first: done lets the queue drop the change `event` belongs to.
        QTimer::singleShot(0, this, [this, moved = event, calendarId] {
            SampleSource::transferEvent(moved, calendarId, [](const Outcome &) {});
        });
        done({});
    }
};

/// Counts how often the calendars are read.
class CountingSource : public SampleSource
{
public:
    QList<Event> eventsBetween(const QDateTime &from, const QDateTime &to,
                               const QTimeZone &tz) const override
    {
        ++reads;
        return SampleSource::eventsBetween(from, to, tz);
    }
    mutable int reads = 0;
};

class TestTui : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }
    void init();
    void startsOnTodayAtWhatIsNext();
    void opensOnTheChosenView();
    void keysMoveAroundAsInTheApp();
    void viewsCoverTheirDays();
    void leaderHintListsEveryLeaderKey();
    void keysHaveALineOfTheirOwn();
    void hiddenCalendarsStayHidden();
    void daysAreTheSettingsZones();
    void syncStatusRedraws();
    void drawsInTheTheme();
    void headingsStayAsTheViewScrolls();
    void shiftTabGoesBackThroughTheViews();
    void detailsAnswerAndTakeBack();
    void decliningAHiddenOneClosesItsDetails();
    void deletingCanBeTakenBack();
    void newEventsAsCallieAddReadsThem();
    void searchAndInvitationsJumpToTheDay();
    void foundAsTheCliListsIt();
    void foundKeepsItsCalendar();
    void refusedChangesAreShown();
    void calendarsShowAndHide();
    void callsOpen();
    void onlyWebCallsOpen();
    void changesAnEventsFields();
    void fieldTimesFollowTheClockSetting();
    void movesAnEventKeepingItsLength();
    void copiesAndDuplicatesEvents();
    void onlyChangesWhatCanBeChanged();
    void anEventMovedOutOfViewClosesItsFields();
    void aRepeatingEventIsDeletedOnceOrWhole();
    void aRepeatingInvitationIsAnsweredOnceOrWhole();
    void aOneOffEventIsDeletedOnceConfirmed();
    void sharesTheAppsKeys();
    void remindersShowInTheFooter();
    void editsTheLineBeingTyped();
    void recallsEarlierLines();
    void searchesAsItIsTyped();
    void completesCalendarNames();
    void offersPlacesUnderWhere();
    void offersPeopleUnderGuests();
    void marksGuestsOptional();
    void showsDeveloperDetails();
    void emailsGuestsAndSavesAsIcs();
    void quietStderrSendsNothingToTheTerminal();
    void leavingWhereAsksNoMorePlaces();
    void keepsTheFormOpenOnAnEventMovedToAnotherCalendar();
    void keepsTheFormOpenWhileAMoveIsSent();
    void forgetsAMoveOnceItSettles();
    void searchReadsTheCalendarsOnce();
    void runsCommandsAfterAColon();
    void completesCommandsWithTab();
    void settingsCommandQuitsToEditTheFile();
    void showsWhatsNewOnceAfterAnUpgrade();
    void opensEveryReleasesNotes();
    void goesToADate();
    void countsRepeatMoves();
    void movesHalfAScreen();
    void setsTheAgendasLength();
    void showsDaysAsAnHourGrid();
    void movesWithinAndBetweenDaysInTheWeeksGrid();
    void placesAnEventFromTheDayBeforeAtMidnight();
    void fillsInANewEventsForm();
    void setsRemindersAndATimeZoneInTheForm();
    void changesARepeatFromAnOccurrence();
    void setsACustomRepeatInWords();
    void aRepeatOnAnotherDayMovesTheEvent();
    void asksWhichOccurrencesAChangeIsFor();
    void callFieldIsTheEventsOwnCall();
    void selectingARowNeverMovesItsTitle();
    void detailsOpenPlacesAndCopyLinks();

private:
    [[nodiscard]] QStringList summaries() const;
    [[nodiscard]] QString selected() const;

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<SampleSource> m_source;
    std::unique_ptr<QueuedSource> m_queue;
    std::unique_ptr<TuiState> m_state;
    /// Selects the first event called `summary` in what is shown.
    bool select(const QString &summary);
    /// Types `text` in place of what the line being typed holds.
    void retype(const QString &text);
    /// When the event called `summary` starts on the day shown, or nothing.
    [[nodiscard]] std::optional<Event> shown(const QString &summary) const;
};

void TestTui::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_settings = std::make_unique<Settings>(m_dir->filePath(u"settings.ini"_s));
    m_settings->setTimeZoneId(u"UTC"_s);
    m_source = std::make_unique<SampleSource>();
    m_source->setNow([] { return kNow; });
    // As the TUI runs it: changes held a moment, so they can be taken back.
    m_queue = std::make_unique<QueuedSource>(*m_source, QString());
    m_queue->setNow([] { return kNow; });
    m_state = std::make_unique<TuiState>(*m_queue, *m_settings, [] { return kNow; });
}

QStringList TestTui::summaries() const
{
    QStringList result;
    for (const Event &e : m_state->events())
        result.append(e.summary);
    return result;
}

QString TestTui::selected() const
{
    return m_state->selected() < 0 ? QString() : m_state->events().at(m_state->selected()).summary;
}

void TestTui::opensOnTheChosenView()
{
    // As Settings chooses it, apart from the app's last view.
    m_settings->setView(u"month"_s);
    m_settings->setTerminalView(u"agenda"_s);
    TuiState agenda(*m_queue, *m_settings, [] { return kNow; });
    QCOMPARE(agenda.view(), TuiState::View::Agenda);
    m_settings->setTerminalView(u"week"_s);
    TuiState week(*m_queue, *m_settings, [] { return kNow; });
    QCOMPARE(week.view(), TuiState::View::Week);
    QVERIFY(!week.events().isEmpty());
}

void TestTui::startsOnTodayAtWhatIsNext()
{
    QCOMPARE(m_state->view(), TuiState::View::Day);
    QCOMPARE(m_state->day(), QDate(2026, 10, 7));
    QVERIFY(summaries().contains(u"Dentist"_s));
    // What already ended today is passed over.
    const Event next = m_state->events().at(m_state->selected());
    QVERIFY(next.end > kNow);
    for (int i = 0; i < m_state->selected(); ++i)
        QVERIFY(m_state->events().at(i).end <= kNow || m_state->events().at(i).allDay);
}

void TestTui::keysMoveAroundAsInTheApp()
{
    QVERIFY(m_state->events().size() > 2);
    m_state->press(u"g"_s);
    m_state->press(u"g"_s);
    QCOMPARE(m_state->selected(), 0);
    QVERIFY(m_state->press(u"j"_s));
    QCOMPARE(m_state->selected(), 1);
    QVERIFY(m_state->press(u"k"_s));
    QVERIFY(m_state->press(u"Up"_s));
    QCOMPARE(m_state->selected(), 0);
    m_state->press(u"G"_s);
    QCOMPARE(m_state->selected(), int(m_state->events().size()) - 1);
    m_state->press(u"g"_s);
    QCOMPARE(m_state->pending(), u"g"_s);
    m_state->press(u"g"_s);
    QCOMPARE(m_state->selected(), 0);

    m_state->press(u"l"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 8));
    m_state->press(u"Left"_s);
    m_state->press(u"h"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 6));
    m_state->press(u"t"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 7));

    // Keys it does not know are left alone.
    QVERIFY(!m_state->press(u"z"_s));
    m_state->press(u"?"_s);
    QVERIFY(m_state->helpShown());
    QVERIFY(!m_state->press(u"j"_s));
    m_state->press(u"Escape"_s);
    QVERIFY(!m_state->helpShown());
    m_state->press(u"q"_s);
    QVERIFY(m_state->quitRequested());
}

void TestTui::leaderHintListsEveryLeaderKey()
{
    m_state->press(m_settings->leaderKey());
    QCOMPARE(m_state->pending(), u"leader"_s);
    // The keys' line, above its rule and the status line.
    const auto footer = [this](int width) {
        const QStringList lines = renderTui(*m_state, *m_settings, Palette::forTheme({}), width, 30)
                                      .split(u'\n', Qt::SkipEmptyParts);
        return lines.size() < 3 ? QString() : lines.at(lines.size() - 3);
    };
    // Every key the leader takes in the terminal, the views and the rest, in 80 columns.
    const QString wide = footer(80);
    for (const QString &part :
         {u"d day"_s, u"a agenda"_s, u"i invites"_s, u"r sync"_s, u"g grid"_s})
        QVERIFY2(wide.contains(part), qPrintable(wide));
    // Narrow, it shortens rather than run off the line.
    const QString narrow = footer(40);
    QVERIFY2(narrow.contains(u"d day"_s), qPrintable(narrow));
    QVERIFY2(!narrow.contains(u"g grid"_s), qPrintable(narrow));
    QVERIFY(narrow.trimmed().size() <= 40);
}

void TestTui::keysHaveALineOfTheirOwn()
{
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Ends)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"sometime"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    // The message has the status line to itself, however many keys there are, even at 60 columns.
    const QStringList lines = renderTui(*m_state, *m_settings, Palette::forTheme({}), 60, 30)
                                  .split(u'\n', Qt::SkipEmptyParts);
    QVERIFY(lines.size() >= 3);
    QVERIFY2(lines.last().trimmed() == m_state->message().left(58).trimmed(),
             qPrintable(lines.last()));
    // Ruled off from the keys above it.
    QVERIFY2(lines.at(lines.size() - 2).trimmed().startsWith(u"─"_s),
             qPrintable(lines.at(lines.size() - 2)));
    QVERIFY2(lines.at(lines.size() - 3).contains(u"Enter change"_s),
             qPrintable(lines.at(lines.size() - 3)));
}

void TestTui::viewsCoverTheirDays()
{
    // The leader, then a view's letter, as in the app's vi mode.
    m_state->press(m_settings->leaderKey());
    QCOMPARE(m_state->pending(), u"leader"_s);
    m_state->press(u"w"_s);
    QCOMPARE(m_state->view(), TuiState::View::Week);
    QCOMPARE(m_state->rangeDays(), 7);
    QCOMPARE(m_state->rangeStart().dayOfWeek(), m_settings->firstDayOfWeek());
    QVERIFY(m_state->rangeStart() <= QDate(2026, 10, 7));
    QVERIFY(summaries().count(u"Standup"_s) >= 3);
    m_state->press(u"l"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 14));

    // The month: whole weeks, from the week of its first day to the week of its last.
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Month);
    QCOMPARE(m_state->rangeStart().dayOfWeek(), m_settings->firstDayOfWeek());
    QVERIFY(m_state->rangeStart() <= QDate(2026, 10, 1));
    QVERIFY(m_state->rangeStart().addDays(m_state->rangeDays() - 1) >= QDate(2026, 10, 31));
    QCOMPARE(m_state->rangeDays() % 7, 0);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 120, 40);
    QVERIFY2(drawn.contains(u"October 2026"_s), qPrintable(drawn));
    QVERIFY(drawn.contains(u"more"_s));
    // h and l go a month at a time, to its first day.
    m_state->press(u"l"_s);
    QCOMPARE(m_state->day().month(), 11);
    QVERIFY(m_state->dayOf(m_state->events().at(m_state->selected())) >= QDate(2026, 11, 1));
    m_state->press(u"h"_s);
    QCOMPARE(m_state->day().month(), 10);

    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Agenda);
    QCOMPARE(m_state->rangeDays(), 14);
    QCOMPARE(m_state->rangeStart(), m_state->day());
    // In order: by day, then all-day first, then by start.
    for (int i = 1; i < m_state->events().size(); ++i) {
        const Event &a = m_state->events().at(i - 1), &b = m_state->events().at(i);
        QVERIFY(m_state->dayOf(a) < m_state->dayOf(b) ||
                (m_state->dayOf(a) == m_state->dayOf(b) &&
                 (a.allDay > b.allDay || (a.allDay == b.allDay && a.start <= b.start))));
    }
}

void TestTui::hiddenCalendarsStayHidden()
{
    const QString calendar = m_state->events().first().calendarId;
    m_settings->setCalendarVisible(calendar, false);
    m_state->reload();
    for (const Event &e : m_state->events())
        QVERIFY(e.calendarId != calendar);
}

void TestTui::daysAreTheSettingsZones()
{
    // Los Angeles leaves daylight time early on November 1, so that day has
    // 25 hours. 07:30 UTC is 00:30 there, still the start of the day.
    m_settings->setTimeZoneId(u"America/Los_Angeles"_s);
    const QTimeZone la("America/Los_Angeles");
    const auto at = [&](int day, int hour, int minute) {
        return QDateTime(QDate(2026, 11, day), QTime(hour, minute), la);
    };
    const auto event = [](const QString &summary, const QDateTime &start, const QDateTime &end) {
        Event e;
        e.eventId = summary;
        e.summary = summary;
        e.start = start;
        e.end = end;
        return e;
    };
    FixedSource source({
        event(u"Late"_s, QDateTime(QDate(2026, 10, 31), QTime(23, 30), la), at(1, 0, 15)),
        event(u"Brunch"_s, at(1, 11, 0), at(1, 12, 0)),
        event(u"Night"_s, at(1, 23, 30), at(1, 23, 50)),
        event(u"Tomorrow"_s, at(2, 0, 30), at(2, 1, 0)),
    });
    const QDateTime now(QDate(2026, 11, 1), QTime(7, 30), QTimeZone::UTC);
    TuiState state(source, *m_settings, [now] { return now; });

    QCOMPARE(state.today(), QDate(2026, 11, 1));
    QStringList shown;
    for (const Event &e : state.events())
        shown.append(e.summary);
    QCOMPARE(shown, (QStringList{u"Late"_s, u"Brunch"_s, u"Night"_s}));
    QCOMPARE(state.dayOf(state.events().first()), QDate(2026, 11, 1));

    state.press(u"Tab"_s);
    QCOMPARE(state.view(), TuiState::View::Week);
    for (const Event &e : state.events()) {
        const QDate expected = e.summary == u"Tomorrow"_s ? QDate(2026, 11, 2)
                               : e.summary == u"Late"_s && state.rangeStart() < QDate(2026, 11, 1)
                                   ? QDate(2026, 10, 31)
                                   : QDate(2026, 11, 1);
        QCOMPARE(state.dayOf(e), expected);
    }
}

void TestTui::syncStatusRedraws()
{
    QSignalSpy redraws(m_state.get(), &TuiState::changed);
    Q_EMIT m_source->statusChanged();
    QCOMPARE(redraws.count(), 1);
}

void TestTui::drawsInTheTheme()
{
    const Palette palette = Palette::forTheme({});
    QString drawn = renderTui(*m_state, *m_settings, palette, 110, 30);
    QVERIFY2(drawn.contains(u"Today, Wednesday, October 7"_s), qPrintable(drawn));
    QVERIFY(drawn.contains(u"Dentist"_s));
    QVERIFY(drawn.contains(u"Day"_s) && drawn.contains(u"Week"_s) && drawn.contains(u"Agenda"_s));
    QVERIFY(!m_state->syncStatus().isEmpty());
    QVERIFY(drawn.contains(m_state->syncStatus()));
    QVERIFY(drawn.contains(u"▌"_s));

    m_state->press(u"Tab"_s);
    drawn = renderTui(*m_state, *m_settings, palette, 110, 30);
    QVERIFY2(drawn.contains(u"Wed 7"_s), qPrintable(drawn));
    m_state->press(u"?"_s);
    drawn = renderTui(*m_state, *m_settings, palette, 110, 30);
    QVERIFY(drawn.contains(u"Keys"_s));
    QVERIFY(drawn.contains(u"Agenda view"_s));
    // Each description starts in one place in its column, after the longest key, and the two
    // columns are set apart by space, with no rule crossing the border.
    const QStringList lines = drawn.split(u'\n');
    const auto column = [&lines](const QString &key, const QString &what) {
        for (const QString &line : lines) {
            const qsizetype at = line.indexOf(key + u' ');
            if (at >= 0 && line.indexOf(what, at) > at)
                return line.indexOf(what, at) - line.indexOf(key, at);
        }
        return qsizetype(-1);
    };
    QVERIFY(column(u"Shift+Tab"_s, u"Previous view"_s) > 9);
    QCOMPARE(column(u"Tab"_s, u"Next view"_s), column(u"Shift+Tab"_s, u"Previous view"_s));
    qsizetype from = -1;
    qsizetype to = -1;
    for (const QString &line : lines) {
        if (line.contains(u"╭ Keys"_s)) {
            from = line.indexOf(u'╭');
            to = line.indexOf(u'╮');
        }
        if (from < 0)
            continue;
        // Within the window, only its own two side borders, and no tails on its top or bottom.
        const QString window = line.mid(from, to - from + 1);
        QVERIFY2(!window.contains(u"┬"_s) && !window.contains(u"┴"_s), qPrintable(window));
        QVERIFY2(window.count(u'│') <= 2, qPrintable(window));
        if (line.contains(u"╰"_s))
            break;
    }
}

void TestTui::headingsStayAsTheViewScrolls()
{
    const Palette palette = Palette::forTheme({});
    // The month, too tall for a short terminal, scrolled to the last of its events.
    m_state->press(u"Tab"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Month);
    m_state->press(u"G"_s);
    QString drawn = renderTui(*m_state, *m_settings, palette, 96, 14);
    QVERIFY2(drawn.contains(u"Mon"_s) && drawn.contains(u"Sat"_s), qPrintable(drawn));
    // The week's day names stay over their events in the same way.
    m_state->press(u"Tab"_s);
    m_state->press(u"Tab"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Week);
    m_state->press(u"G"_s);
    drawn = renderTui(*m_state, *m_settings, palette, 96, 10);
    QVERIFY2(drawn.contains(u"Wed 7"_s), qPrintable(drawn));
}

void TestTui::shiftTabGoesBackThroughTheViews()
{
    QCOMPARE(m_state->view(), TuiState::View::Day);
    m_state->press(u"Shift+Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Agenda);
    m_state->press(u"Shift+Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Month);
    m_state->press(u"Shift+Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Week);
    // Tab undoes it.
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->view(), TuiState::View::Month);
}

bool TestTui::select(const QString &summary)
{
    m_state->press(u"g"_s);
    m_state->press(u"g"_s);
    for (int i = 0; i < m_state->events().size(); ++i) {
        if (m_state->events().at(m_state->selected()).summary == summary)
            return true;
        m_state->press(u"j"_s);
    }
    return false;
}

void TestTui::detailsAnswerAndTakeBack()
{
    // The coming week's Berlin sync waits for an answer.
    m_state->press(m_settings->leaderKey());
    m_state->press(u"a"_s);
    QVERIFY(select(u"Berlin sync"_s));
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"Not answered"_s), qPrintable(drawn));
    QVERIFY(drawn.contains(u"y yes"_s));

    // It repeats, so the answer is for this occurrence or all of them.
    m_state->press(u"y"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Confirming);
    m_state->press(u"t"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    QCOMPARE(m_state->current()->responseStatus, u"accepted"_s);
    QVERIFY2(m_state->message().contains(u"u takes it back"_s), qPrintable(m_state->message()));
    // Taken back from the details, as the message says.
    QVERIFY(m_state->press(u"u"_s));
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    QCOMPARE(m_state->current()->responseStatus, u"needsAction"_s);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    // Only an invitation can be answered.
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"y"_s);
    QVERIFY(m_state->messageIsError());
}

void TestTui::decliningAHiddenOneClosesItsDetails()
{
    m_settings->setShowDeclined(false);
    m_state->press(m_settings->leaderKey());
    m_state->press(u"a"_s);
    QVERIFY(select(u"Berlin sync"_s));
    const QString declined = m_state->current()->eventId;
    const int shown = int(m_state->events().size());
    m_state->press(u"Enter"_s);
    m_state->press(u"n"_s);
    m_state->press(u"t"_s);
    // Declined, so no longer shown, and the details do not move on to another
    // event that a following x would delete.
    for (const Event &e : m_state->events())
        QVERIFY(e.eventId != declined);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    QVERIFY(!m_state->press(u"x"_s));
    QCOMPARE(int(m_state->events().size()), shown - 1);
}

void TestTui::deletingCanBeTakenBack()
{
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"x"_s);
    m_state->press(u"y"_s);
    QVERIFY(!summaries().contains(u"Dentist"_s));
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    m_state->press(u"u"_s);
    QVERIFY(summaries().contains(u"Dentist"_s));
    // Nothing more to take back.
    m_state->press(u"u"_s);
    QVERIFY(m_state->messageIsError());
}

void TestTui::newEventsAsCallieAddReadsThem()
{
    m_state->press(u"n"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    for (const QChar c : u"Pottery today 6-8pm"_s)
        m_state->press(QString(c));
    m_state->press(u"Backspace"_s);
    m_state->press(u"m"_s);
    QCOMPARE(m_state->input(), u"Pottery today 6-8pm"_s);
    // In a box over the calendar, with what Callie reads from it under the line.
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u" New event "_s) && drawn.contains(u"Pottery today 6-8pm"_s),
             qPrintable(drawn));
    QVERIFY2(drawn.contains(u"Pottery"_s) && drawn.contains(u"Wednesday, October 7"_s),
             qPrintable(drawn));
    QVERIFY2(drawn.contains(u"Calendar"_s), qPrintable(drawn));
    QCOMPARE(m_state->quickAddDraft().summary, u"Pottery"_s);
    QVERIFY(!m_state->newEventCalendar().isEmpty());
    // Enter makes it and lists its fields to fill in the rest.
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QCOMPARE(m_state->editing()->summary, u"Pottery"_s);
    QVERIFY(!m_state->messageIsError());
    m_state->press(u"Escape"_s);
    QVERIFY2(summaries().contains(u"Pottery"_s), qPrintable(summaries().join(u", "_s)));

    // A long line wraps in the box rather than running off it.
    m_state->press(u"n"_s);
    const QString longLine = u"Dinner with the whole family at the restaurant by the river on the "
                             u"far side of town tomorrow 7pm"_s;
    for (const QChar c : longLine)
        m_state->press(QString(c));
    const QString wrapped = renderTui(*m_state, *m_settings, Palette::forTheme({}), 80, 30);
    QVERIFY2(wrapped.contains(u"Dinner with the whole family"_s) &&
                 wrapped.contains(u"far side of town"_s),
             qPrintable(wrapped));
    m_state->press(u"Escape"_s);

    // What callie add cannot read, such as a time with no title, it says so.
    m_state->press(u"n"_s);
    for (const QChar c : u"tomorrow 3pm"_s)
        m_state->press(QString(c));
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    // Escape gives up on the line.
    m_state->press(u"n"_s);
    m_state->press(u"x"_s);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
}

void TestTui::searchAndInvitationsJumpToTheDay()
{
    m_state->press(u"/"_s);
    for (const QChar c : u"climbing"_s)
        m_state->press(QString(c));
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Found);
    QVERIFY(!m_state->found().isEmpty());
    const Event climbing = m_state->found().at(m_state->foundSelected());
    QCOMPARE(climbing.summary, u"Climbing"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    QCOMPARE(m_state->view(), TuiState::View::Day);
    QCOMPARE(m_state->day(), climbing.start.date());
    QCOMPARE(m_state->current()->eventId, climbing.eventId);

    // A repeating event is found once, at its next occurrence.
    m_state->press(u"/"_s);
    for (const QChar c : u"standup"_s)
        m_state->press(QString(c));
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->found().size(), 1);
    QVERIFY(m_state->found().first().end > kNow);
    m_state->press(u"Escape"_s);

    m_state->press(u"i"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Found);
    for (const Event &e : m_state->found())
        QCOMPARE(e.responseStatus, u"needsAction"_s);
    QVERIFY(!m_state->found().isEmpty());
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
}

void TestTui::foundAsTheCliListsIt()
{
    // A repeating invitation, answered once, and where the user works, which
    // labels a day rather than being an event.
    QList<Event> events;
    for (int week = 0; week < 3; ++week) {
        Event e;
        e.calendarId = u"work"_s;
        e.eventId = u"planning-%1"_s.arg(week);
        e.seriesId = u"planning"_s;
        e.uid = u"planning"_s;
        e.summary = u"Planning"_s;
        e.start = kNow.addDays(1 + 7 * week);
        e.end = e.start.addSecs(3600);
        e.responseStatus = u"needsAction"_s;
        e.canRespond = true;
        events.append(e);
    }
    Event office;
    office.calendarId = u"work"_s;
    office.eventId = office.uid = u"office"_s;
    office.summary = u"Office"_s;
    office.start = kNow.addDays(1);
    office.end = office.start.addDays(1);
    office.allDay = office.workPlace = true;
    office.responseStatus = u"needsAction"_s;
    office.canRespond = true;
    events.append(office);
    FixedSource source(events);
    TuiState state(source, *m_settings, [] { return kNow; });

    state.press(u"i"_s);
    QCOMPARE(state.found().size(), 1);
    QCOMPARE(state.found().first().eventId, u"planning-0"_s);
    state.press(u"Escape"_s);

    for (const QString &key : {u"/"_s, u"o"_s, u"f"_s, u"f"_s, u"Enter"_s})
        state.press(key);
    QVERIFY(state.found().isEmpty());
    state.press(u"Escape"_s);
    for (const QString &key : {u"/"_s, u"p"_s, u"l"_s, u"a"_s, u"n"_s, u"Enter"_s})
        state.press(key);
    QCOMPARE(state.found().size(), 1);
}

void TestTui::foundKeepsItsCalendar()
{
    // One meeting on two calendars, with the same id in each.
    QList<Event> events;
    for (const QString &calendar : {u"work"_s, u"team"_s}) {
        Event e;
        e.calendarId = calendar;
        e.eventId = e.uid = u"review"_s;
        e.summary = u"Review"_s;
        e.start = kNow.addDays(2);
        e.end = e.start.addSecs(3600);
        events.append(e);
    }
    FixedSource source(events);
    TuiState state(source, *m_settings, [] { return kNow; });
    for (int pick = 0; pick < 2; ++pick) {
        for (const QString &key : {u"/"_s, u"r"_s, u"e"_s, u"v"_s, u"Enter"_s})
            state.press(key);
        QCOMPARE(state.found().size(), 2);
        state.press(u"g"_s);
        state.press(u"g"_s);
        if (pick == 1)
            state.press(u"j"_s);
        QCOMPARE(state.foundSelected(), pick);
        const QString calendar = state.found().at(pick).calendarId;
        state.press(u"Enter"_s);
        QCOMPARE(state.current()->calendarId, calendar);
    }
}

void TestTui::refusedChangesAreShown()
{
    Q_EMIT m_source->errorOccurred(u"Delete Dentist: not allowed"_s);
    QVERIFY(m_state->messageIsError());
    QCOMPARE(m_state->message(), u"Delete Dentist: not allowed"_s);
}

void TestTui::calendarsShowAndHide()
{
    m_state->press(u"c"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Calendars);
    const CalendarInfo first = m_state->calendars().first();
    QVERIFY(m_state->calendarShown(first));
    QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY(drawn.contains(u"Calendars"_s) && drawn.contains(first.displayName));
    m_state->press(u" "_s);
    QVERIFY(!m_state->calendarShown(first));
    for (const Event &e : m_state->events())
        QVERIFY(e.calendarId != first.id);
    m_state->press(u" "_s);
    QVERIFY(m_state->calendarShown(first));
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
}

void TestTui::callsOpen()
{
    QSignalSpy opened(m_state.get(), &TuiState::openRequested);
    m_state->press(m_settings->leaderKey());
    m_state->press(u"a"_s);
    QVERIFY(select(u"Standup"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"o"_s);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.first().first().toUrl(), m_state->current()->joinUrl());
}

void TestTui::changesARepeatFromAnOccurrence()
{
    // A repeat is the series', so an occurrence's form changes the whole series.
    QVERIFY(select(u"Standup"_s));
    QVERIFY(!m_state->current()->seriesId.isEmpty());
    m_state->press(u"e"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    while (m_state->field() != TuiState::Field::Repeats)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"daily"_s);
    m_state->press(u"Enter"_s);
    // Only this and the following occurrences, or all of them, can take a repeat.
    QCOMPARE(m_state->mode(), TuiState::Mode::Confirming);
    QVERIFY(m_state->askingSeriesOnly());
    QVERIFY(!m_state->press(u"t"_s));
    m_state->press(u"a"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QCOMPARE(m_state->fieldValue(*m_state->editing(), TuiState::Field::Repeats), u"daily"_s);
}

void TestTui::asksWhichOccurrencesAChangeIsFor()
{
    QVERIFY(select(u"Standup"_s));
    const QString series = m_state->current()->seriesId;
    const QString chosen = m_state->current()->eventId;
    m_state->press(u"e"_s);
    m_state->press(u"Enter"_s);
    retype(u"Daily sync"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Confirming);
    QVERIFY(m_state->askingChange() && !m_state->askingSeriesOnly());
    QVERIFY(m_state->question().contains(u"Standup"_s));
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"f this and following"_s), qPrintable(drawn));
    // The form stays in view while asking.
    QVERIFY2(drawn.contains(u"Starts"_s) && drawn.contains(u"Standup"_s), qPrintable(drawn));

    // Esc goes back to the form, changing nothing.
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QCOMPARE(m_state->editing()->summary, u"Standup"_s);

    // This event alone.
    m_state->press(u"Enter"_s);
    retype(u"Daily sync"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"t"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    int renamed = 0;
    int kept = 0;
    for (const Event &e :
         m_queue->eventsBetween(kNow.addDays(-7), kNow.addDays(28), QTimeZone::UTC)) {
        if (e.eventId == chosen)
            QCOMPARE(e.summary, u"Daily sync"_s);
        if (e.seriesId == series && e.summary == u"Daily sync"_s)
            ++renamed;
        else if (e.seriesId == series)
            ++kept;
    }
    QCOMPARE(renamed, 1);
    QVERIFY(kept >= 1);
}

void TestTui::setsACustomRepeatInWords()
{
    const auto restore = qScopeGuard([was = QLocale()] { QLocale::setDefault(was); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    QVERIFY(select(u"Standup"_s));
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Repeats)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"every 2 weeks on mon wed, 6 times"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"a"_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    // Shown in words, which change nothing typed back unchanged.
    const QString words = u"Every 2 weeks on Monday and Wednesday, 6 times"_s;
    QCOMPARE(m_state->fieldValue(*m_state->editing(), TuiState::Field::Repeats), words);
    QVERIFY(std::ranges::any_of(m_state->editing()->recurrence, [](const QString &line) {
        return line.contains(u"INTERVAL=2"_s) && line.contains(u"COUNT=6"_s);
    }));
    m_state->press(u"Escape"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"Repeats"_s) && drawn.contains(words), qPrintable(drawn));

    // Words it cannot read are said, and change nothing.
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Repeats)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"fortnightly"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"a"_s);
    QVERIFY(m_state->messageIsError());
    QCOMPARE(m_state->fieldValue(*m_state->editing(), TuiState::Field::Repeats), words);
}

void TestTui::aRepeatOnAnotherDayMovesTheEvent()
{
    const auto restore = qScopeGuard([was = QLocale()] { QLocale::setDefault(was); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    const Event before = *m_state->editing();
    const QTimeZone zone = m_settings->times()->zone();
    const QDateTime start = before.start.toTimeZone(zone);
    const QDate to = start.date().addDays(3);
    while (m_state->field() != TuiState::Field::Repeats)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"Monthly on the %1th"_s.arg(to.day()));
    m_state->press(u"Enter"_s);
    m_state->press(u"a"_s);
    // A repeat counts from the start, so the event moves to the day asked for, and says so.
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QVERIFY2(m_state->message().contains(QLocale().toString(to, u"dddd, MMMM d"_s)),
             qPrintable(m_state->message()));
    // The sample calendar names its events by their day, so the moved one is found anew.
    const QList<Event> there = m_queue->eventsBetween(
        QDateTime(to, QTime(0, 0), zone), QDateTime(to.addDays(1), QTime(0, 0), zone), zone);
    const auto found = std::ranges::find(there, before.summary, &Event::summary);
    QVERIFY(found != there.cend());
    const Event after = *found;
    QCOMPARE(after.start.toTimeZone(zone), QDateTime(to, start.time(), zone));
    QCOMPARE(after.start.secsTo(after.end), before.start.secsTo(before.end));
    QVERIFY(std::ranges::any_of(
        after.recurrence, [](const QString &line) { return line.contains(u"FREQ=MONTHLY"_s); }));
    QCOMPARE(Repeat::choiceOf(after.recurrence, to), u"monthly"_s);
}

void TestTui::setsRemindersAndATimeZoneInTheForm()
{
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    // Up or down the form to `field`.
    const auto to = [this](TuiState::Field field) {
        const QList<TuiState::Field> all = TuiState::fields();
        while (m_state->field() != field)
            m_state->press(all.indexOf(m_state->field()) < all.indexOf(field) ? u"j"_s : u"k"_s);
    };
    const auto value = [this](TuiState::Field field) {
        return m_state->fieldValue(*m_state->editing(), field);
    };

    // Reminders as callie edit reads them; what the calendar decides is its default.
    to(TuiState::Field::Reminders);
    QCOMPARE(value(TuiState::Field::Reminders), u"default"_s);
    m_state->press(u"Enter"_s);
    retype(u"10m, 1h"_s);
    m_state->press(u"Enter"_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QCOMPARE(value(TuiState::Field::Reminders), u"10m, 1h"_s);
    // Tab offers the usual ones.
    m_state->press(u"Enter"_s);
    retype(u"no"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->input(), u"none"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(value(TuiState::Field::Reminders), u"none"_s);

    // A time zone, completed by name, keeps the clock times there.
    to(TuiState::Field::TimeZone);
    m_state->press(u"Enter"_s);
    retype(u"Asia/Tok"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->input(), u"Asia/Tokyo"_s);
    m_state->press(u"Enter"_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QCOMPARE(value(TuiState::Field::TimeZone), u"Asia/Tokyo"_s);
    QCOMPARE(m_state->editing()->start.toTimeZone(QTimeZone("Asia/Tokyo")).time(), QTime(16, 0));
}

void TestTui::selectingARowNeverMovesItsTitle()
{
    const auto event = [](const QString &id, int hour, const QString &summary,
                          const QString &where) {
        Event e;
        e.calendarId = u"work"_s;
        e.eventId = e.uid = id;
        e.summary = summary;
        e.location = where;
        e.start = QDateTime(QDate(2026, 10, 7), QTime(hour, 0), QTimeZone::UTC);
        e.end = e.start.addSecs(3600);
        return e;
    };
    FixedSource source({event(u"a"_s, 9, u"Quarterly planning with the whole design team"_s,
                              u"Ornithology Jazz Club, 6 Suydam St, Brooklyn, NY 11221"_s),
                        event(u"b"_s, 11, u"Lunch"_s, u"Cafe"_s)});
    TuiState state(source, *m_settings, [] { return kNow; });
    const Palette palette = Palette::forTheme({});
    for (const auto &[view, name] : {std::pair{u"day"_s, u"day"_s}, {u"agenda"_s, u"agenda"_s}}) {
        if (view == u"agenda"_s)
            state.press(m_settings->leaderKey()), state.press(u"a"_s);
        state.press(u"g"_s);
        state.press(u"g"_s);
        const auto titleLine = [&](int width) {
            for (const QString &line :
                 renderTui(state, *m_settings, palette, width, 24).split(u'\n'))
                if (line.contains(u"Quarterly"_s))
                    return line;
            return QString();
        };
        const auto at = [](const QString &line) { return line.indexOf(u"Quarterly"_s); };
        // Narrow: the title is cut with "...", in the same place selected or not.
        const QString chosen = titleLine(60);
        QVERIFY2(chosen.contains(u"..."_s) && !chosen.contains(u"Ornithology"_s),
                 qPrintable(chosen));
        // Wide: the whole title, then the place cut off with "..." at the row's end.
        const QString wide = titleLine(100);
        QVERIFY2(wide.contains(u"Quarterly planning with the whole design team   Ornithology"_s) &&
                     wide.trimmed().endsWith(u"..."_s),
                 qPrintable(wide));
        state.press(u"j"_s);
        QCOMPARE(at(titleLine(60)), at(chosen));
        QCOMPARE(at(titleLine(100)), at(wide));
        QVERIFY(!titleLine(100).contains(u"Ornithology"_s));
    }
    // Wide characters take two cells: a title of them is cut to the row's width, a whole
    // character at a time, never past it.
    FixedSource wideSource(
        {event(u"c"_s, 9, u"日本語の会議と東京での打ち合わせと夕食の予定"_s, u"東京"_s),
         event(u"d"_s, 10, u"🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉🎉"_s, QString())});
    TuiState wideState(wideSource, *m_settings, [] { return kNow; });
    for (const QString &line : renderTui(wideState, *m_settings, palette, 50, 24).split(u'\n')) {
        if (!line.contains(u"日本"_s) && !line.contains(u"🎉"_s))
            continue;
        QVERIFY2(ftxui::string_width(line.toStdString()) <= 50, qPrintable(line));
        QVERIFY2(line.contains(u"..."_s), qPrintable(line));
        QVERIFY(!line.contains(QChar(0xFFFD)));
    }
}

void TestTui::callFieldIsTheEventsOwnCall()
{
    // A call link pasted in the notes can be joined, but there is no call to switch off.
    Event e;
    e.calendarId = u"work"_s;
    e.eventId = e.uid = u"sync"_s;
    e.summary = u"Sync"_s;
    e.start = kNow.addSecs(3600);
    e.end = e.start.addSecs(3600);
    e.description = u"Join at https://meet.google.com/abc-defg-hij"_s;
    FixedSource source({e});
    TuiState state(source, *m_settings, [] { return kNow; });
    QVERIFY(!e.joinUrl().isEmpty());
    QCOMPARE(state.fieldValue(e, TuiState::Field::Call), u"no"_s);
    // The call is its link: the calendar's own, or one in Where ahead of it.
    e.conferenceUrl = QUrl(u"https://meet.google.com/abc-defg-hij"_s);
    QCOMPARE(state.fieldValue(e, TuiState::Field::Call), u"https://meet.google.com/abc-defg-hij"_s);
    e.location = u"Room 4 https://zoom.us/j/123"_s;
    QCOMPARE(state.fieldValue(e, TuiState::Field::Call), u"https://zoom.us/j/123"_s);
}

void TestTui::onlyWebCallsOpen()
{
    Event e;
    e.calendarId = u"work"_s;
    e.eventId = e.uid = u"call"_s;
    e.summary = u"Call"_s;
    e.start = kNow.addSecs(3600);
    e.end = e.start.addSecs(3600);
    e.conferenceUrl = QUrl(u"file:///home/sam/run.sh"_s);
    FixedSource source({e});
    TuiState state(source, *m_settings, [] { return kNow; });
    QSignalSpy opened(&state, &TuiState::openRequested);
    QCOMPARE(state.current()->summary, u"Call"_s);
    state.press(u"Enter"_s);
    state.press(u"o"_s);
    QCOMPARE(opened.size(), 0);
    QVERIFY(state.messageIsError());
}

void TestTui::retype(const QString &text)
{
    while (!m_state->input().isEmpty())
        m_state->press(u"Backspace"_s);
    for (const QChar c : text)
        m_state->press(QString(c));
}

void TestTui::fieldTimesFollowTheClockSetting()
{
    // On the clock Settings chose, and read back as they are shown.
    m_settings->setTimeFormat(Settings::TimeFormat::TwelveHour);
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    m_state->press(u"j"_s);
    m_state->press(u"j"_s);
    QCOMPARE(m_state->field(), TuiState::Field::Starts);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->input(), u"2026-10-07 4:00 PM"_s);
    retype(u"2026-10-07 4:30 PM"_s);
    m_state->press(u"Enter"_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QCOMPARE(shown(u"Dentist"_s)->start,
             QDateTime(QDate(2026, 10, 7), QTime(16, 30), QTimeZone::UTC));
    m_state->press(u"Enter"_s);
    retype(u"5:00 PM"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(shown(u"Dentist"_s)->start,
             QDateTime(QDate(2026, 10, 7), QTime(17, 0), QTimeZone::UTC));
    m_settings->setTimeFormat(Settings::TimeFormat::TwentyFourHour);
    QCOMPARE(m_state->fieldValue(*shown(u"Dentist"_s), TuiState::Field::Starts),
             u"2026-10-07 17:00"_s);
    m_state->press(u"Enter"_s);
    retype(u"2026-10-07 9:15"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(shown(u"Dentist"_s)->start,
             QDateTime(QDate(2026, 10, 7), QTime(9, 15), QTimeZone::UTC));
}

std::optional<Event> TestTui::shown(const QString &summary) const
{
    for (const Event &e : m_state->events()) {
        if (e.summary == summary)
            return e;
    }
    return std::nullopt;
}

void TestTui::changesAnEventsFields()
{
    m_settings->setTimeFormat(Settings::TimeFormat::TwelveHour);
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QCOMPARE(m_state->field(), TuiState::Field::Title);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"Where"_s) && drawn.contains(u"Clinic"_s), qPrintable(drawn));
    QVERIFY2(drawn.contains(u"2026-10-07 4:00 PM"_s), qPrintable(drawn));

    // A field is typed again from what it holds, and saved as callie edit saves it.
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    QCOMPARE(m_state->input(), u"Dentist"_s);
    retype(u"Orthodontist"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QVERIFY2(shown(u"Orthodontist"_s), qPrintable(summaries().join(u", "_s)));
    QVERIFY(!m_state->messageIsError());

    // Its place, and its end, later the same day.
    m_state->press(u"j"_s);
    QCOMPARE(m_state->field(), TuiState::Field::Where);
    m_state->press(u"Enter"_s);
    retype(u"Smile Studio"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(shown(u"Orthodontist"_s)->location, u"Smile Studio"_s);
    m_state->press(u"j"_s);
    m_state->press(u"j"_s);
    QCOMPARE(m_state->field(), TuiState::Field::Ends);
    m_state->press(u"Enter"_s);
    retype(u"18:00"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(shown(u"Orthodontist"_s)->end,
             QDateTime(QDate(2026, 10, 7), QTime(18, 0), QTimeZone::UTC));

    // What cannot be read is said, and changes nothing.
    m_state->press(u"Enter"_s);
    retype(u"sometime"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    QCOMPARE(shown(u"Orthodontist"_s)->end,
             QDateTime(QDate(2026, 10, 7), QTime(18, 0), QTimeZone::UTC));

    // Escape on a field keeps it, and goes back to the fields; u takes back the last change.
    m_state->press(u"Enter"_s);
    retype(u"19:00"_s);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    m_state->press(u"u"_s);
    QCOMPARE(shown(u"Orthodontist"_s)->end,
             QDateTime(QDate(2026, 10, 7), QTime(17, 0), QTimeZone::UTC));

    // All day switches with Enter or Space.
    m_state->press(u"j"_s);
    QCOMPARE(m_state->field(), TuiState::Field::AllDay);
    m_state->press(u" "_s);
    QVERIFY(shown(u"Orthodontist"_s)->allDay);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
}

void TestTui::movesAnEventKeepingItsLength()
{
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"m"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    const QString prompt = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY(prompt.contains(u"Move to:"_s));
    retype(u"tomorrow 9am"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(!m_state->messageIsError());
    QVERIFY(!shown(u"Dentist"_s));
    m_state->press(u"l"_s);
    const std::optional<Event> moved = shown(u"Dentist"_s);
    QVERIFY2(moved, qPrintable(summaries().join(u", "_s)));
    QCOMPARE(moved->start, QDateTime(QDate(2026, 10, 8), QTime(9, 0), QTimeZone::UTC));
    QCOMPARE(moved->start.secsTo(moved->end), 3600);
}

void TestTui::copiesAndDuplicatesEvents()
{
    // p with nothing copied says what y does.
    m_state->press(u"p"_s);
    QVERIFY(m_state->messageIsError());

    // Copied, then put on the day of the event selected there, at its own time.
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"y"_s);
    QVERIFY(!m_state->messageIsError());
    m_state->press(u"l"_s);
    QVERIFY(!shown(u"Dentist"_s));
    m_state->press(u"p"_s);
    QVERIFY(!m_state->messageIsError());
    const std::optional<Event> copy = shown(u"Dentist"_s);
    QVERIFY2(copy, qPrintable(summaries().join(u", "_s)));
    QCOMPARE(copy->start, QDateTime(QDate(2026, 10, 8), QTime(16, 0), QTimeZone::UTC));

    // D duplicates the selected event where it is.
    QVERIFY(select(u"Standup"_s));
    const qsizetype before = summaries().count(u"Standup"_s);
    m_state->press(u"D"_s);
    QCOMPARE(summaries().count(u"Standup"_s), before + 1);
}

void TestTui::onlyChangesWhatCanBeChanged()
{
    Event e;
    e.eventId = u"read-only"_s;
    e.calendarId = u"shared"_s;
    e.summary = u"Board meeting"_s;
    e.start = QDateTime(QDate(2026, 10, 7), QTime(15, 0), QTimeZone::UTC);
    e.end = e.start.addSecs(3600);
    FixedSource source({e});
    TuiState state(source, *m_settings, [] { return kNow; });
    for (const QString &key : {u"e"_s, u"m"_s}) {
        state.press(key);
        QCOMPARE(state.mode(), TuiState::Mode::Browse);
        QVERIFY(state.messageIsError());
    }
    state.press(u"Enter"_s);
    state.press(u"e"_s);
    QCOMPARE(state.mode(), TuiState::Mode::Details);
    QVERIFY(state.messageIsError());
}

void TestTui::anEventMovedOutOfViewClosesItsFields()
{
    // From its details, a new start in another week takes the event out of what is shown; the
    // fields close, rather than going back to the details of whatever is selected then.
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"e"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    m_state->press(u"j"_s);
    m_state->press(u"j"_s);
    QCOMPARE(m_state->field(), TuiState::Field::Starts);
    m_state->press(u"Enter"_s);
    retype(u"2026-11-20 10:00"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(!m_state->messageIsError());
    QVERIFY(!shown(u"Dentist"_s));
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    const QStringList before = summaries();
    m_state->press(u"x"_s);
    QCOMPARE(summaries(), before);
}

void TestTui::aRepeatingEventIsDeletedOnceOrWhole()
{
    // The vendor call repeats every Wednesday, as one series.
    const auto calls = [this] {
        int found = 0;
        for (const Event &e :
             m_queue->eventsBetween(kNow.addDays(-1), kNow.addDays(14), QTimeZone::UTC))
            found += e.summary == u"Vendor call"_s;
        return found;
    };
    const int before = calls();
    QVERIFY(before >= 2);
    QVERIFY(select(u"Vendor call"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"x"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Confirming);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"t this event"_s) && drawn.contains(u"a all events"_s),
             qPrintable(drawn));

    // Escape keeps it, and goes back to its details.
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    QCOMPARE(calls(), before);

    // t deletes this one alone, a every one of them.
    m_state->press(u"x"_s);
    m_state->press(u"t"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    QCOMPARE(calls(), before - 1);
    m_state->press(u"u"_s);
    QCOMPARE(calls(), before);
    QVERIFY(select(u"Vendor call"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"x"_s);
    m_state->press(u"a"_s);
    QCOMPARE(calls(), 0);
}

void TestTui::aRepeatingInvitationIsAnsweredOnceOrWhole()
{
    m_state->press(m_settings->leaderKey());
    m_state->press(u"a"_s);
    QVERIFY(select(u"Berlin sync"_s));
    const QString series = m_state->current()->seriesId;
    m_state->press(u"Enter"_s);
    m_state->press(u"y"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Confirming);
    m_state->press(u"a"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    // Every occurrence of the series has the answer.
    int answered = 0;
    for (const Event &e : m_queue->eventsBetween(kNow, kNow.addDays(28), QTimeZone::UTC)) {
        if (e.seriesId == series) {
            QCOMPARE(e.responseStatus, u"accepted"_s);
            ++answered;
        }
    }
    QVERIFY(answered >= 2);
}

void TestTui::aOneOffEventIsDeletedOnceConfirmed()
{
    m_state->press(u"n"_s);
    for (const QChar c : u"Pottery today 6-8pm"_s)
        m_state->press(QString(c));
    m_state->press(u"Enter"_s);
    m_state->press(u"Escape"_s);
    QVERIFY(select(u"Pottery"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"x"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Confirming);
    QVERIFY(!m_state->askingScope());
    QVERIFY(m_state->question().contains(u"Pottery"_s));
    // Enter, which opens and closes details, does not delete; n keeps it, y deletes it.
    QVERIFY(!m_state->press(u"Enter"_s));
    QCOMPARE(m_state->mode(), TuiState::Mode::Confirming);
    m_state->press(u"n"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    QVERIFY(summaries().contains(u"Pottery"_s));
    m_state->press(u"x"_s);
    m_state->press(u"y"_s);
    QVERIFY(!summaries().contains(u"Pottery"_s));
}

void TestTui::sharesTheAppsKeys()
{
    // The app's leader keys, with the leader Settings chooses: invitations after it, as in the
    // app, and the view keys.
    m_settings->setLeaderKey(u":"_s);
    m_state->press(u":"_s);
    QCOMPARE(m_state->pending(), u"leader"_s);
    m_state->press(u"i"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Found);
    QCOMPARE(m_state->foundTitle(), u"Invitations"_s);
    m_state->press(u"Escape"_s);
    m_state->press(u":"_s);
    m_state->press(u"w"_s);
    QCOMPARE(m_state->view(), TuiState::View::Week);
    // i alone, as before, still lists them.
    m_state->press(u"i"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Found);
    m_state->press(u"Escape"_s);

    // The help lists the table's keys, with that leader, on a standard terminal: the list's,
    // and in an event's details its own.
    m_state->press(u"?"_s);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 80, 24);
    for (const QString &shown :
         {u": i"_s, u": w"_s, u"Next event"_s, u"Quit"_s, u"Duplicate the event"_s,
          u"Grid view or list view"_s, u"Go to a date"_s, u"Previous week"_s, u"Command line"_s,
          u"All release notes"_s})
        QVERIFY2(drawn.contains(shown), qPrintable(shown + u"\n"_s + drawn));
    m_state->press(u"Escape"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"?"_s);
    const QString inDetails = renderTui(*m_state, *m_settings, Palette::forTheme({}), 80, 24);
    for (const QString &shown : {u"Answer yes"_s, u"Delete the event"_s, u"Join the call"_s})
        QVERIFY2(inDetails.contains(shown), qPrintable(shown + u"\n"_s + inDetails));
}

void TestTui::remindersShowInTheFooter()
{
    // A reminder says so in the footer, and its click shows the event on its day.
    Event dentist;
    for (const Event &e : m_state->events()) {
        if (e.summary == u"Dentist"_s)
            dentist = e;
    }
    QVERIFY(!dentist.eventId.isEmpty());
    m_state->remind(dentist);
    QVERIFY2(m_state->message().startsWith(u"Reminder: Dentist, "_s),
             qPrintable(m_state->message()));
    QVERIFY(!m_state->messageIsError());
    m_state->press(u"l"_s);
    m_state->showEvent(dentist);
    QCOMPARE(m_state->day(), QDate(2026, 10, 7));
    QCOMPARE(selected(), u"Dentist"_s);
}

void TestTui::editsTheLineBeingTyped()
{
    m_state->press(u"n"_s);
    retype(u"Lunch tomorrow"_s);
    // Home, and typing there; the cursor moves with the arrows, and Delete takes what is under it.
    m_state->press(u"Home"_s);
    QCOMPARE(m_state->cursor(), 0);
    for (const QChar c : u"Big "_s)
        m_state->press(QString(c));
    QCOMPARE(m_state->input(), u"Big Lunch tomorrow"_s);
    m_state->press(u"Right"_s);
    m_state->press(u"Delete"_s);
    QCOMPARE(m_state->input(), u"Big Lnch tomorrow"_s);
    m_state->press(u"Left"_s);
    m_state->press(u"Backspace"_s);
    QCOMPARE(m_state->input(), u"BigLnch tomorrow"_s);
    // Ctrl-W takes the word before the cursor, Ctrl-U the line before it, as in a shell.
    m_state->press(u"Ctrl+E"_s);
    m_state->press(u"Ctrl+W"_s);
    QCOMPARE(m_state->input(), u"BigLnch "_s);
    m_state->press(u"Ctrl+A"_s);
    m_state->press(u"Ctrl+F"_s);
    m_state->press(u"Ctrl+U"_s);
    QCOMPARE(m_state->input(), u"igLnch "_s);
    QCOMPARE(m_state->cursor(), 0);
    m_state->press(u"Escape"_s);
}

void TestTui::recallsEarlierLines()
{
    m_state->press(u"/"_s);
    retype(u"dentist"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"Escape"_s);
    m_state->press(u"/"_s);
    retype(u"lunch"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"Escape"_s);
    // Up goes back through the searches, newest first; Down comes back to the line being typed.
    m_state->press(u"/"_s);
    retype(u"ret"_s);
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->input(), u"lunch"_s);
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->input(), u"dentist"_s);
    m_state->press(u"Down"_s);
    m_state->press(u"Down"_s);
    QCOMPARE(m_state->input(), u"ret"_s);
    m_state->press(u"Escape"_s);
    // New events have their own, and so does each field of an event.
    m_state->press(u"n"_s);
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->input(), QString());
    m_state->press(u"Escape"_s);
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    m_state->press(u"Enter"_s);
    retype(u"Orthodontist"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    const QString where = m_state->input();
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->input(), where);
    m_state->press(u"Escape"_s);
    m_state->press(u"k"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->input(), u"Orthodontist"_s);
    m_state->press(u"Escape"_s);
    m_state->press(u"Escape"_s);
}

void TestTui::searchesAsItIsTyped()
{
    // Until something is typed, the view stays as it was.
    m_state->press(u"/"_s);
    const QString empty = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(!empty.contains(u"Nothing found."_s) && empty.contains(u"Dentist"_s),
             qPrintable(empty));
    for (const QChar c : u"dent"_s)
        m_state->press(QString(c));
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    QVERIFY(!m_state->found().isEmpty());
    for (const Event &e : m_state->found())
        QVERIFY(e.summary.contains(u"Dent"_s, Qt::CaseInsensitive));
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"Dentist"_s), qPrintable(drawn));
    // Enter keeps them, to go to one.
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Found);
}

void TestTui::keepsTheFormOpenOnAnEventMovedToAnotherCalendar()
{
    const auto to = [this](TuiState::Field field) {
        while (m_state->field() != TuiState::Field::Title)
            m_state->press(u"k"_s);
        while (m_state->field() != field)
            m_state->press(u"j"_s);
    };
    const auto moveTo = [&](const QString &calendar) {
        to(TuiState::Field::Calendar);
        m_state->press(u"Enter"_s);
        retype(calendar);
        m_state->press(u"Enter"_s);
    };
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    moveTo(u"Work"_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QCOMPARE(m_state->editing()->calendarId, u"work"_s);
    // It goes on being the event the fields change.
    to(TuiState::Field::Where);
    m_state->press(u"Enter"_s);
    retype(u"Smile Studio"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->editing()->location, u"Smile Studio"_s);
    m_state->press(u"Escape"_s);

    // One just made, not sent yet, is made in the calendar it moves to.
    m_state->press(u"n"_s);
    retype(u"Pottery tomorrow 6-8pm"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    moveTo(u"focus"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QCOMPARE(m_state->editing()->summary, u"Pottery"_s);
    QCOMPARE(m_state->editing()->calendarId, u"focus"_s);
}

void TestTui::keepsTheFormOpenWhileAMoveIsSent()
{
    LaggingSource source;
    source.setNow([] { return kNow; });
    QueuedSource queue(source, QString());
    queue.setNow([] { return kNow; });
    TuiState state(queue, *m_settings, [] { return kNow; });
    state.press(u"g"_s);
    state.press(u"g"_s);
    for (int i = 0; i < state.events().size() && state.selected() >= 0 &&
                    state.events().at(state.selected()).summary != u"Dentist"_s;
         ++i)
        state.press(u"j"_s);
    QVERIFY(state.selected() >= 0);
    QCOMPARE(state.events().at(state.selected()).summary, u"Dentist"_s);
    state.press(u"e"_s);
    QCOMPARE(state.mode(), TuiState::Mode::Editing);
    for (int i = 0; i < 20 && state.field() != TuiState::Field::Calendar; ++i)
        state.press(u"j"_s);
    state.press(u"Enter"_s);
    for (int i = 0; i < 40 && !state.input().isEmpty(); ++i)
        state.press(u"Backspace"_s);
    for (const QChar c : u"Work"_s)
        state.press(QString(c));
    state.press(u"Enter"_s);
    QCOMPARE(state.editing()->calendarId, u"work"_s);
    // Sent, it shows where it was for a moment, then where it went; the fields stay on it.
    const auto calendar = [&state] {
        const std::optional<Event> event = state.editing();
        return event ? event->calendarId : QString();
    };
    queue.sendAll();
    QCOMPARE(state.mode(), TuiState::Mode::Editing);
    QVERIFY(calendar() == u"personal"_s || calendar() == u"work"_s);
    QTRY_COMPARE(calendar(), u"work"_s);
    QCOMPARE(state.mode(), TuiState::Mode::Editing);
}

void TestTui::forgetsAMoveOnceItSettles()
{
    QDateTime now = kNow;
    m_queue->setNow([&now] { return now; });
    TuiState state(*m_queue, *m_settings, [&now] { return now; });
    const auto to = [&state](TuiState::Field field) {
        for (int i = 0; i < 20 && state.field() != TuiState::Field::Title; ++i)
            state.press(u"k"_s);
        for (int i = 0; i < 20 && state.field() != field; ++i)
            state.press(u"j"_s);
    };
    const auto retype = [&state](const QString &text) {
        for (int i = 0; i < 80 && !state.input().isEmpty(); ++i)
            state.press(u"Backspace"_s);
        for (const QChar c : text)
            state.press(QString(c));
    };
    state.press(u"g"_s);
    state.press(u"g"_s);
    for (int i = 0; i < state.events().size() && state.selected() >= 0 &&
                    state.events().at(state.selected()).summary != u"Dentist"_s;
         ++i)
        state.press(u"j"_s);
    state.press(u"e"_s);
    to(TuiState::Field::Calendar);
    state.press(u"Enter"_s);
    retype(u"Work"_s);
    state.press(u"Enter"_s);
    QCOMPARE(state.mode(), TuiState::Mode::Editing);
    // Long after, a new start out of the day shown closes the fields, as before any move.
    now = now.addSecs(60);
    to(TuiState::Field::Where);
    state.press(u"Enter"_s);
    retype(u"Smile Studio"_s);
    state.press(u"Enter"_s);
    QCOMPARE(state.mode(), TuiState::Mode::Editing);
    to(TuiState::Field::Starts);
    state.press(u"Enter"_s);
    retype(u"2026-11-20 16:00"_s);
    state.press(u"Enter"_s);
    QCOMPARE(state.mode(), TuiState::Mode::Browse);
    m_queue->setNow([] { return kNow; });
}

void TestTui::searchReadsTheCalendarsOnce()
{
    CountingSource source;
    source.setNow([] { return kNow; });
    TuiState state(source, *m_settings, [] { return kNow; });
    state.press(u"/"_s);
    QCOMPARE(state.mode(), TuiState::Mode::Typing);
    const int opened = source.reads;
    for (const QChar c : u"Dentist"_s)
        state.press(QString(c));
    // Each key matches what was read as the search opened.
    QCOMPARE(source.reads, opened);
    QVERIFY(!state.found().isEmpty());
    QCOMPARE(state.found().first().summary, u"Dentist"_s);
}

void TestTui::offersPlacesUnderWhere()
{
    QVERIFY(select(u"Standup"_s));
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Where)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"Cli"_s);
    // The user's own places, as the app offers them; no server is asked in tests.
    QTRY_VERIFY(!m_state->offers().isEmpty());
    QCOMPARE(m_state->offers().first().toMap().value(u"label"_s).toString(), u"Clinic"_s);
    QCOMPARE(m_state->offerSelected(), -1);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u" Clinic "_s), qPrintable(drawn));
    // Tab or Ctrl+N goes down them and Shift+Tab or Ctrl+P back; Enter takes the one chosen.
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->offerSelected(), 0);
    m_state->press(u"Ctrl+P"_s);
    m_state->press(u"Ctrl+N"_s);
    QCOMPARE(m_state->offerSelected(), 0);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->input(), u"Clinic"_s);
    QVERIFY(m_state->offers().isEmpty());
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    m_state->press(u"Enter"_s);
    m_state->press(u"t"_s);
    QCOMPARE(m_state->editing()->location, u"Clinic"_s);
    // Esc puts the menu away first, then leaves the field.
    m_state->press(u"Enter"_s);
    retype(u"Cli"_s);
    QTRY_VERIFY(!m_state->offers().isEmpty());
    m_state->press(u"Escape"_s);
    QVERIFY(m_state->offers().isEmpty());
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
}

void TestTui::offersPeopleUnderGuests()
{
    ContactBook book({});
    book.setContacts(u"me@example.com"_s, {{u"Priya Shah"_s, u"priya@example.com"_s},
                                           {u"Pat Lee"_s, u"pat@example.com"_s}});
    m_state->setContacts(&book);
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Guests)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"pri"_s);
    QCOMPARE(m_state->offers().size(), 1);
    QCOMPARE(m_state->offers().first().toMap().value(u"value"_s).toString(),
             u"priya@example.com"_s);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"Priya Shah  priya@example.com"_s), qPrintable(drawn));

    // Taken, it stands for what was typed, ready for the next address.
    m_state->press(u"Tab"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->input(), u"priya@example.com, "_s);
    QVERIFY(m_state->offers().isEmpty());
    // Only the address after the last comma is looked for, leaving out those listed.
    for (const QChar c : u"p"_s)
        m_state->press(QString(c));
    QCOMPARE(m_state->offers().size(), 1);
    QCOMPARE(m_state->offers().first().toMap().value(u"value"_s).toString(), u"pat@example.com"_s);
    m_state->press(u"Escape"_s);
    QVERIFY(m_state->offers().isEmpty());
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    m_state->press(u"Backspace"_s);
    // A comma with no space after it, as the field also reads.
    retype(u"priya@example.com,pa"_s);
    QCOMPARE(m_state->offers().size(), 1);
    m_state->press(u"Tab"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->input(), u"priya@example.com, pat@example.com, "_s);
    retype(u"priya@example.com, "_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QVERIFY(std::ranges::any_of(m_state->editing()->guests, [](const Guest &guest) {
        return guest.email == u"priya@example.com"_s;
    }));
}

void TestTui::marksGuestsOptional()
{
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Guests)
        m_state->press(u"j"_s);
    const auto optionalOf = [this](const QString &email) {
        for (const Guest &guest : m_state->editing()->guests) {
            if (guest.email == email)
                return guest.optional;
        }
        return false;
    };
    // A ? after an address makes that guest optional.
    m_state->press(u"Enter"_s);
    retype(u"priya@example.com?, pat@example.com"_s);
    m_state->press(u"Enter"_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QVERIFY(optionalOf(u"priya@example.com"_s));
    QVERIFY(!optionalOf(u"pat@example.com"_s));
    QCOMPARE(m_state->fieldValue(*m_state->editing(), TuiState::Field::Guests),
             u"priya@example.com?, pat@example.com"_s);
    // Without it, the guest is needed again.
    m_state->press(u"Enter"_s);
    retype(u"priya@example.com, pat@example.com?"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(!optionalOf(u"priya@example.com"_s));
    QVERIFY(optionalOf(u"pat@example.com"_s));
}

void TestTui::showsDeveloperDetails()
{
    QVERIFY(select(u"Dentist"_s));
    const Event event = *m_state->current();
    m_state->press(u"Enter"_s);
    QSignalSpy copied(m_state.get(), &TuiState::copyRequested);
    // Off, neither the ids nor the JSON.
    QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 40);
    QVERIFY2(!drawn.contains(u"UID"_s), qPrintable(drawn));
    m_state->press(u"J"_s);
    QVERIFY(m_state->messageIsError());
    QCOMPARE(copied.size(), 0);

    m_settings->setDeveloperMode(true);
    drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 40);
    QVERIFY2(drawn.contains(u"UID"_s) && drawn.contains(event.uid), qPrintable(drawn));
    QVERIFY(drawn.contains(event.eventId));
    m_state->press(u"J"_s);
    QCOMPARE(copied.size(), 1);
    const QJsonObject json =
        QJsonDocument::fromJson(copied.first().first().toString().toUtf8()).object();
    QCOMPARE(json.value(u"eventId"_s).toString(), event.eventId);
    QCOMPARE(json.value(u"calendarId"_s).toString(), event.calendarId);
    QCOMPARE(json.value(u"summary"_s).toString(), u"Dentist"_s);
    QCOMPARE(json.value(u"start"_s).toString(), event.start.toUTC().toString(Qt::ISODateWithMs));
}

void TestTui::emailsGuestsAndSavesAsIcs()
{
    m_state.reset();
    m_queue.reset();
    m_source = std::make_unique<ExportingSource>();
    m_source->setNow([] { return kNow; });
    m_queue = std::make_unique<QueuedSource>(*m_source, QString());
    m_queue->setNow([] { return kNow; });
    m_state = std::make_unique<TuiState>(*m_queue, *m_settings, [] { return kNow; });
    QList<QVariantList> opened;
    connect(m_state.get(), &TuiState::openRequested, this,
            [&opened](const QUrl &url) { opened.append({url}); });
    // One with no other guests says so.
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"E"_s);
    QVERIFY(m_state->messageIsError());
    QVERIFY(opened.isEmpty());
    m_state->press(u"Escape"_s);
    m_state->press(m_settings->leaderKey());
    m_state->press(u"a"_s);
    QVERIFY(select(u"Standup"_s));
    const Event standup = *m_state->current();
    QVERIFY(!standup.attendees.isEmpty());
    m_state->press(u"Enter"_s);
    m_state->press(u"E"_s);
    QCOMPARE(opened.size(), 1);
    const QUrl mail = opened.first().first().toUrl();
    QCOMPARE(mail.scheme(), u"mailto"_s);
    QVERIFY(mail.path().contains(standup.attendees.first()));

    // Saved where it is typed, with the event's details still in view.
    m_state->press(u"S"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    QVERIFY2(m_state->input().endsWith(u"/standup.ics"_s), qPrintable(m_state->input()));
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY2(drawn.contains(u"Save as:"_s) && drawn.contains(u"When"_s), qPrintable(drawn));
    const QString path = m_dir->filePath(u"standup.ics"_s);
    retype(path);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    const QByteArray ics = saved.readAll();
    QVERIFY(ics.contains("UID:" + standup.uid.toUtf8()));
    saved.close();

    // A file already there is replaced only on a second Enter.
    QVERIFY(saved.open(QIODevice::WriteOnly | QIODevice::Truncate));
    saved.write("kept");
    saved.close();
    m_state->press(u"S"_s);
    retype(path);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    QCOMPARE(m_state->input(), path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("kept"));
    saved.close();
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QVERIFY(saved.readAll().contains("UID:"));
    saved.close();

    // An empty line saves nothing and goes back to the details.
    m_state->press(u"S"_s);
    retype(QString());
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Details);
}

void TestTui::quietStderrSendsNothingToTheTerminal()
{
    // Stderr into a file for the test, then quieted and back.
    const QString path = m_dir->filePath(u"stderr.txt"_s);
    std::fflush(stderr);
    const int before = ::dup(STDERR_FILENO);
    const int file =
        ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    QVERIFY(before >= 0 && file >= 0);
    ::dup2(file, STDERR_FILENO);
    ::close(file);
    {
        const QuietStderr quiet;
        std::fprintf(stderr, "drawn over the calendar\n");
        qWarning("a warning while it draws");
    }
    std::fprintf(stderr, "after it quits\n");
    std::fflush(stderr);
    ::dup2(before, STDERR_FILENO);
    ::close(before);
    QFile written(path);
    QVERIFY(written.open(QIODevice::ReadOnly));
    const QByteArray text = written.readAll();
    QVERIFY2(!text.contains("drawn over") && !text.contains("a warning"), text.constData());
    QVERIFY(text.contains("after it quits"));
}

void TestTui::leavingWhereAsksNoMorePlaces()
{
    // A server that counts who asks it.
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int asked = 0;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (QTcpSocket *socket = server.nextPendingConnection()) {
            ++asked;
            socket->close();
        }
    });
    m_state->setPlaceServer(QUrl(u"http://127.0.0.1:%1/"_s.arg(server.serverPort())));
    QVERIFY(select(u"Standup"_s));
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Where)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"Brooklyn"_s);
    // Left before typing pauses long enough to ask, what was typed is not sent.
    m_state->press(u"Escape"_s);
    QTest::qWait(800);
    QCOMPARE(asked, 0);
    m_state->setPlaceServer({});
}

void TestTui::completesCalendarNames()
{
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"e"_s);
    while (m_state->field() != TuiState::Field::Calendar)
        m_state->press(u"j"_s);
    m_state->press(u"Enter"_s);
    retype(u"wo"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->input(), u"Work"_s);
    // Tab again goes on to the next that matches, and back round.
    retype(u""_s);
    m_state->press(u"Tab"_s);
    const QString first = m_state->input();
    m_state->press(u"Tab"_s);
    QVERIFY(m_state->input() != first);
    m_state->press(u"Escape"_s);
}

void TestTui::completesCommandsWithTab()
{
    m_state->press(u":"_s);
    QCOMPARE(m_state->typing(), TuiState::Typing::Command);
    // Before anything is typed, the menu above the line lists every command with what it does.
    QCOMPARE(m_state->commandMatches().size(), TuiState::commands().size());
    QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 100, 40);
    QVERIFY2(drawn.contains(u"go <date>"_s) && drawn.contains(u"Go to a date, as friday"_s) &&
                 drawn.contains(u"release-notes"_s),
             qPrintable(drawn));
    // Typing narrows it; Tab takes the best match.
    retype(u"s"_s);
    QCOMPARE(m_state->commandMatches().size(), 3);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->input(), u"search "_s);
    QVERIFY(m_state->commandMatches().isEmpty());
    // Up and Down choose, round the ends; Tab takes the one chosen.
    retype(u"s"_s);
    m_state->press(u"Down"_s);
    m_state->press(u"Down"_s);
    QCOMPARE(m_state->commandSelected(), 1);
    m_state->press(u"Up"_s);
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->commandSelected(), 2);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->input(), u"sync"_s);
    // Enter on one chosen runs it, or leaves it for its words.
    retype(u"a"_s);
    m_state->press(u"Down"_s);
    QCOMPARE(m_state->commandMatches().at(m_state->commandSelected()).name, u"agenda"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->input(), u"agenda "_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    retype(u"mo"_s);
    m_state->press(u"Down"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    QCOMPARE(m_state->view(), TuiState::View::Month);
    // Esc puts the menu away first, then Up goes back through what was run.
    m_state->press(u":"_s);
    retype(u"w"_s);
    m_state->press(u"Escape"_s);
    QVERIFY(m_state->commandMatches().isEmpty());
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->input(), u"month"_s);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    // A line brought back from before shows no menu, so the arrows stay with what was typed;
    // changed by hand, the menu comes back and the arrows go to it.
    m_state->press(u":"_s);
    m_state->press(u"Up"_s);
    QCOMPARE(m_state->input(), u"month"_s);
    QVERIFY(m_state->commandMatches().isEmpty());
    m_state->press(u"Backspace"_s);
    m_state->press(u"Backspace"_s);
    m_state->press(u"Backspace"_s);
    QCOMPARE(m_state->input(), u"mo"_s);
    QCOMPARE(m_state->commandMatches().size(), 1);
    m_state->press(u"Down"_s);
    QCOMPARE(m_state->commandSelected(), 0);
    // One or two matches draw as one or two rows, no more.
    drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 100, 40);
    QVERIFY2(drawn.contains(u"month"_s) && drawn.contains(u"Month view"_s), qPrintable(drawn));
    QVERIFY2(!drawn.contains(u"Week view"_s), qPrintable(drawn));
    m_state->press(u"Escape"_s);
    m_state->press(u"Escape"_s);
    // ? lists the commands too, a Tab away from the keys.
    m_state->press(u"?"_s);
    m_state->press(u"Tab"_s);
    QVERIFY(m_state->helpCommands());
    drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 100, 30);
    QVERIFY2(drawn.contains(u" Commands "_s) && drawn.contains(u":agenda [days]"_s),
             qPrintable(drawn));
    m_state->press(u"Escape"_s);
    // ? opens on the keys again, though a reminder closed it from the commands.
    m_state->press(u"?"_s);
    m_state->press(u"Tab"_s);
    m_state->showEvent(m_state->events().first());
    m_state->press(u"?"_s);
    QVERIFY(m_state->helpShown());
    QVERIFY(!m_state->helpCommands());
    m_state->press(u"Escape"_s);
}

void TestTui::settingsCommandQuitsToEditTheFile()
{
    m_state->press(u":"_s);
    retype(u"settings"_s);
    m_state->press(u"Enter"_s);
    // The terminal is given back first, for the editor to have it.
    QVERIFY(m_state->quitRequested());
    QVERIFY(m_state->editSettingsRequested());
}

void TestTui::showsWhatsNewOnceAfterAnUpgrade()
{
    const QByteArray changelog = "# Changelog\n\n## Unreleased\n\n## 0.7.12 - 2026-12-03\n\n"
                                 "### Fixed\n\n- The keys line up, with a long point that goes on "
                                 "past the end of one line\n  and its second line in the file.\n"
                                 "  - A point of its own under it.\n\n"
                                 "## 0.7.11 - 2026-12-02\n\n### Added\n\n- Older.\n";
    // A first run only records the version; there is nothing new to it.
    m_state->offerWhatsNew(u"0.7.11"_s, changelog);
    QVERIFY(m_state->whatsNewVersion().isEmpty());
    QCOMPARE(m_settings->lastSeenVersion(), u"0.7.11"_s);

    // Upgraded, the new release's notes show, over the calendar.
    m_state->offerWhatsNew(u"0.7.12"_s, changelog);
    QCOMPARE(m_state->whatsNewVersion(), u"0.7.12"_s);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 100, 30);
    QVERIFY2(drawn.contains(u" What's new in 0.7.12 "_s) && drawn.contains(u"Fixed"_s) &&
                 drawn.contains(u"• The keys line up"_s) &&
                 drawn.contains(u"its second line in the file."_s) &&
                 drawn.contains(u"  ◦ A point of its own under it."_s) &&
                 !drawn.contains(u"file. - A point"_s) && !drawn.contains(u"Older"_s),
             qPrintable(drawn));
    // Keys go to it, not the calendar, until Esc closes it.
    const TuiState::View view = m_state->view();
    m_state->press(u"j"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->view(), view);
    m_state->press(u"Escape"_s);
    QVERIFY(m_state->whatsNewVersion().isEmpty());
    QCOMPARE(m_settings->lastSeenVersion(), u"0.7.12"_s);
    // Once only, whichever of the app and the terminal opens first.
    m_state->offerWhatsNew(u"0.7.12"_s, changelog);
    QVERIFY(m_state->whatsNewVersion().isEmpty());

    // A long release scrolls to its last wrapped row, no further, and straight back.
    QByteArray longer = "# Changelog\n\n## 0.7.13 - 2026-12-04\n\n### Fixed\n\n";
    for (int i = 0; i < 20; ++i)
        longer += "- Point " + QByteArray::number(i) +
                  ", long enough that it wraps onto a second row in the popup's width here.\n";
    m_state->offerWhatsNew(u"0.7.13"_s, longer);
    m_state->setWhatsNewLastTop(whatsNewLastTop(*m_state, 80, 20));
    for (int i = 0; i < 100; ++i)
        m_state->press(u"j"_s);
    const int last = m_state->whatsNewTop();
    QVERIFY(last > 20);
    QVERIFY2(
        renderTui(*m_state, *m_settings, Palette::forTheme({}), 80, 20).contains(u"Point 19"_s),
        "the last point shows");
    m_state->press(u"k"_s);
    QCOMPARE(m_state->whatsNewTop(), last - 1);
    // A taller terminal lowers the limit, and the place in view comes down with it.
    m_state->setWhatsNewLastTop(3);
    QCOMPARE(m_state->whatsNewTop(), 3);
    m_state->press(u"k"_s);
    QCOMPARE(m_state->whatsNewTop(), 2);
    // Its footer's leader and ? open every release's notes, and it stays open.
    QList<QUrl> opened;
    connect(m_state.get(), &TuiState::openRequested, this,
            [&opened](const QUrl &url) { opened.append(url); });
    m_state->press(m_settings->leaderKey());
    m_state->press(u"?"_s);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(m_state->whatsNewVersion(), u"0.7.13"_s);
}

void TestTui::opensEveryReleasesNotes()
{
    QList<QUrl> opened;
    connect(m_state.get(), &TuiState::openRequested, this,
            [&opened](const QUrl &url) { opened.append(url); });
    m_state->press(m_settings->leaderKey());
    m_state->press(u"?"_s);
    m_state->press(u":"_s);
    retype(u"release-notes"_s);
    m_state->press(u"Enter"_s);
    const QUrl notes(u"https://github.com/greylocklabs/callie/blob/main/CHANGELOG.md"_s);
    QCOMPARE(opened, (QList<QUrl>{notes, notes}));
    QVERIFY(!m_state->helpShown());
}

void TestTui::runsCommandsAfterAColon()
{
    m_state->press(u":"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    QCOMPARE(m_state->typing(), TuiState::Typing::Command);
    retype(u"week"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->view(), TuiState::View::Week);
    m_state->press(u":"_s);
    retype(u"add Pottery today 6-8pm"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(summaries().contains(u"Pottery"_s));
    m_state->press(u":"_s);
    retype(u"dance"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    // With : as the leader, Space opens the command line instead.
    m_settings->setLeaderKey(u":"_s);
    m_state->press(u" "_s);
    QCOMPARE(m_state->typing(), TuiState::Typing::Command);
    retype(u"q"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->quitRequested());
}

void TestTui::goesToADate()
{
    // gd asks for a day, as callie add reads one; :go does the same.
    m_state->press(u"g"_s);
    m_state->press(u"d"_s);
    QCOMPARE(m_state->typing(), TuiState::Typing::Date);
    retype(u"2026-12-25"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
    QCOMPARE(m_state->day(), QDate(2026, 12, 25));
    m_state->press(u":"_s);
    retype(u"go friday"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->day().dayOfWeek(), int(Qt::Friday));
    m_state->press(u":"_s);
    retype(u"go someday"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
}

void TestTui::countsRepeatMoves()
{
    // 3l goes three days on; the count shows until the move takes it.
    m_state->press(u"3"_s);
    QCOMPARE(m_state->count(), 3);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 30);
    QVERIFY(drawn.contains(u" 3 "_s));
    m_state->press(u"l"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 10));
    QCOMPARE(m_state->count(), 0);
    // 1 0 h is ten days back; a count before anything else is dropped.
    m_state->press(u"1"_s);
    m_state->press(u"0"_s);
    m_state->press(u"h"_s);
    QCOMPARE(m_state->day(), QDate(2026, 9, 30));
    m_state->press(u"t"_s);
    m_state->press(u"2"_s);
    m_state->press(u"?"_s);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->count(), 0);
    // A key that does nothing, or a command line, drops it too, so the next move is one.
    m_state->press(u"3"_s);
    m_state->press(u"Escape"_s);
    QCOMPARE(m_state->count(), 0);
    m_state->press(u"l"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 8));
    m_state->press(u"3"_s);
    m_state->press(u":"_s);
    retype(u"today"_s);
    m_state->press(u"Enter"_s);
    m_state->press(u"l"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 8));
}

void TestTui::movesHalfAScreen()
{
    // Ctrl-D and Ctrl-U move by half the rows the terminal shows.
    m_state->press(m_settings->leaderKey());
    m_state->press(u"a"_s);
    m_state->setVisibleRows(6);
    m_state->press(u"g"_s);
    m_state->press(u"g"_s);
    QCOMPARE(m_state->selected(), 0);
    m_state->press(u"Ctrl+D"_s);
    QCOMPARE(m_state->selected(), 3);
    m_state->press(u"2"_s);
    m_state->press(u"Ctrl+D"_s);
    QCOMPARE(m_state->selected(), 9);
    m_state->press(u"Ctrl+U"_s);
    QCOMPARE(m_state->selected(), 6);
}

void TestTui::setsTheAgendasLength()
{
    m_state->press(u":"_s);
    retype(u"agenda 30"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->view(), TuiState::View::Agenda);
    QCOMPARE(m_state->rangeDays(), 30);
    m_state->press(u":"_s);
    retype(u"agenda 0"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    QCOMPARE(m_state->rangeDays(), 30);
}

void TestTui::showsDaysAsAnHourGrid()
{
    // The leader then g switches days and weeks to the grid, and Settings keeps it.
    QVERIFY(!m_state->grid());
    m_state->press(m_settings->leaderKey());
    m_state->press(u"g"_s);
    QVERIFY(m_settings->terminalGrid());
    QVERIFY(m_state->grid());
    QCOMPARE(m_state->message(), u"Grid view"_s);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 60);
    // Hours down the side, the events at theirs, and a line across now, 13:40.
    QVERIFY2(drawn.contains(m_settings->times()->hour(9)), qPrintable(drawn));
    QVERIFY(drawn.contains(m_settings->times()->hour(16)));
    QVERIFY(drawn.contains(u"Dentist"_s));
    QVERIFY(drawn.contains(u"────────"_s));
    const auto line = [&drawn](const QString &words) {
        const QStringList lines = drawn.split(u'\n');
        for (int i = 0; i < lines.size(); ++i) {
            if (lines.at(i).contains(words))
                return i;
        }
        return -1;
    };
    QVERIFY(line(u"Dentist"_s) > line(m_settings->times()->hour(9)));
    // The month and agenda stay as they are.
    m_state->press(m_settings->leaderKey());
    m_state->press(u"m"_s);
    QVERIFY(!m_state->grid());
    // :grid switches it back.
    m_state->press(u":"_s);
    retype(u"grid"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(!m_settings->terminalGrid());
    QCOMPARE(m_state->message(), u"List view"_s);
}

void TestTui::movesWithinAndBetweenDaysInTheWeeksGrid()
{
    m_state->press(m_settings->leaderKey());
    m_state->press(u"w"_s);
    QVERIFY(select(u"Dentist"_s));
    m_settings->setTerminalGrid(true);
    const QDate wednesday = m_state->dayOf(m_state->events().at(m_state->selected()));
    // j stays within the day: Dentist is its last, so it stays put.
    m_state->press(u"j"_s);
    QCOMPARE(selected(), u"Dentist"_s);
    // L goes to the next day, to the event nearest in time; H comes back.
    m_state->press(u"L"_s);
    QCOMPARE(m_state->dayOf(m_state->events().at(m_state->selected())), wednesday.addDays(1));
    QCOMPARE(selected(), u"Focus: QML views"_s);
    m_state->press(u"H"_s);
    QCOMPARE(selected(), u"Dentist"_s);
}

void TestTui::placesAnEventFromTheDayBeforeAtMidnight()
{
    // From 22:00 the day before to 02:00 today, it is drawn from midnight, above eight.
    EventDraft draft;
    draft.calendarId = m_source->calendars().first().id;
    draft.summary = u"Night shift"_s;
    draft.start = QDateTime(QDate(2026, 10, 6), QTime(22, 0), QTimeZone::UTC);
    draft.end = QDateTime(QDate(2026, 10, 7), QTime(2, 0), QTimeZone::UTC);
    m_source->createEvent(draft, [](const Outcome &) {});
    m_state->reload();
    QVERIFY(summaries().contains(u"Night shift"_s));
    m_settings->setTerminalGrid(true);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 110, 80);
    const QStringList lines = drawn.split(u'\n');
    const auto line = [&lines](const QString &words) {
        for (int i = 0; i < lines.size(); ++i) {
            if (lines.at(i).contains(words))
                return i;
        }
        return -1;
    };
    QVERIFY2(line(u"Night shift"_s) >= 0, qPrintable(drawn));
    QVERIFY(line(u"Night shift"_s) < line(m_settings->times()->hour(1)));
}

void TestTui::fillsInANewEventsForm()
{
    // Tab on a new event's line adds it, on its day, and lists its fields.
    m_state->press(u"n"_s);
    retype(u"Pottery tomorrow 6-8pm"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QCOMPARE(m_state->editing()->summary, u"Pottery"_s);
    QCOMPARE(m_state->day(), QDate(2026, 10, 8));
    const auto to = [this](TuiState::Field field) {
        while (m_state->field() != field)
            m_state->press(u"j"_s);
    };
    const auto value = [this](TuiState::Field field) {
        return m_state->fieldValue(*m_state->editing(), field);
    };

    // Repeats completes its choices with Tab.
    to(TuiState::Field::Repeats);
    QCOMPARE(value(TuiState::Field::Repeats), u"none"_s);
    m_state->press(u"Enter"_s);
    retype(u"wee"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->input(), u"weekdays"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->input(), u"weekly"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(value(TuiState::Field::Repeats), u"weekly"_s);

    // Guests, by their addresses, and notes.
    to(TuiState::Field::Guests);
    m_state->press(u"Enter"_s);
    retype(u"priya@example.com, alex@example.com"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(value(TuiState::Field::Guests), u"priya@example.com, alex@example.com"_s);
    to(TuiState::Field::Notes);
    m_state->press(u"Enter"_s);
    retype(u"Bring clay"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(value(TuiState::Field::Notes), u"Bring clay"_s);
    QVERIFY(!m_state->messageIsError());
    // A link typed for the call goes in Where, and none takes it out again.
    m_state->press(u"k"_s);
    QCOMPARE(m_state->field(), TuiState::Field::Call);
    QCOMPARE(value(TuiState::Field::Call), u"no"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    QCOMPARE(m_state->input(), QString());
    retype(u"https://zoom.us/j/123"_s);
    m_state->press(u"Enter"_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));
    QCOMPARE(value(TuiState::Field::Call), u"https://zoom.us/j/123"_s);
    QVERIFY(value(TuiState::Field::Where).contains(u"https://zoom.us/j/123"_s));
    m_state->press(u"Enter"_s);
    retype(u"https://meet.google.com/abc-defg-hij"_s);
    m_state->press(u"Enter"_s);
    QCOMPARE(value(TuiState::Field::Call), u"https://meet.google.com/abc-defg-hij"_s);
    QVERIFY(!value(TuiState::Field::Where).contains(u"zoom"_s));
    m_state->press(u"Enter"_s);
    retype(u"not a link"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    m_state->press(u"Enter"_s);
    retype(u"https://example.com/room"_s);
    m_state->press(u"Enter"_s);
    QVERIFY(m_state->messageIsError());
    QVERIFY(!value(TuiState::Field::Where).contains(u"example.com"_s));
    m_state->press(u"Enter"_s);
    retype(QString());
    m_state->press(u"Enter"_s);
    QCOMPARE(value(TuiState::Field::Call), u"no"_s);
    QVERIFY(!value(TuiState::Field::Where).contains(u"https"_s));
    // Space asks for a new call; its link comes from the calendar once it syncs.
    m_state->press(u" "_s);
    QVERIFY2(!m_state->messageIsError(), qPrintable(m_state->message()));

    // Tab on an empty line waits, as Enter does.
    m_state->press(u"Escape"_s);
    m_state->press(u"n"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Typing);
    QVERIFY(!m_state->messageIsError());
    m_state->press(u"Escape"_s);

    // One named and timed as another already there, as Thursday's repeating Standup, opens the
    // new one, not the other.
    QSet<QString> standups;
    const QDateTime thursday(QDate(2026, 10, 8), QTime(0, 0), QTimeZone::UTC);
    for (const Event &e : m_queue->eventsBetween(thursday, thursday.addDays(1), QTimeZone::UTC)) {
        if (e.summary == u"Standup"_s)
            standups.insert(e.eventId);
    }
    QVERIFY(!standups.isEmpty());
    m_state->press(u"n"_s);
    retype(u"Standup tomorrow 9:30-10am"_s);
    m_state->press(u"Tab"_s);
    QCOMPARE(m_state->mode(), TuiState::Mode::Editing);
    QCOMPARE(m_state->editing()->summary, u"Standup"_s);
    QVERIFY(!standups.contains(m_state->editing()->eventId));

    // What cannot be read as an event says so, and adds nothing.
    m_state->press(u"Escape"_s);
    m_state->press(u"n"_s);
    retype(u"tomorrow 3pm"_s);
    m_state->press(u"Tab"_s);
    QVERIFY(m_state->messageIsError());
    QCOMPARE(m_state->mode(), TuiState::Mode::Browse);
}

void TestTui::detailsOpenPlacesAndCopyLinks()
{
    QSignalSpy opened(m_state.get(), &TuiState::openRequested);
    QSignalSpy copied(m_state.get(), &TuiState::copyRequested);
    // M opens the Dentist's place in a map.
    QVERIFY(select(u"Dentist"_s));
    m_state->press(u"Enter"_s);
    const QString drawn = renderTui(*m_state, *m_settings, Palette::forTheme({}), 80, 24);
    QVERIFY2(drawn.contains(u"M map"_s) && !drawn.contains(u"O page"_s), qPrintable(drawn));
    m_state->press(u"M"_s);
    QCOMPARE(opened.size(), 1);
    QVERIFY2(opened.first().first().toUrl().toString().contains(u"Clinic"_s),
             qPrintable(opened.first().first().toUrl().toString()));
    // It has no call or page of its own, so O and c say so.
    m_state->press(u"O"_s);
    QVERIFY(m_state->messageIsError());
    m_state->press(u"c"_s);
    QVERIFY(m_state->messageIsError());
    QVERIFY(copied.isEmpty());
    // c copies a call's link.
    m_state->press(u"Escape"_s);
    QVERIFY(select(u"Vendor call"_s));
    m_state->press(u"Enter"_s);
    m_state->press(u"c"_s);
    QCOMPARE(copied.size(), 1);
    QCOMPARE(copied.first().first().toString(), u"https://zoom.us/j/5554443332"_s);
    QVERIFY(!m_state->messageIsError());
}

QTEST_GUILESS_MAIN(TestTui)
#include "tst_tui.moc"
