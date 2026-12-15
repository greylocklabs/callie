#include "FakeCalDavServer.h"
#include "FakeTokenStore.h"

#include "callie/CalDavSource.h"
#include "callie/Settings.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace callie;
using namespace Qt::StringLiterals;

class TestCalDavSource : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void firstSyncBringsCalendarsDown();
    void changesGoUpAndComeDown();
    void serversWithoutTokensCompareVersions();
    void aServerThatListsEverythingIsNotReadInFullAgain();
    void theServersVersionWinsAConflict();
    void changesWaitWhileTheServerIsDown();
    void oneCalendarFailingKeepsTheOthers();
    void wrongPasswordsSaySo();
    void aForgottenTokenStartsOver();
    void anUnchangedCalendarIsLeftAlone();
    void anUnchangedCalendarIsReadEverySoOften();
    void busyOrSignedOutServersKeepTheChange();
    void aChangeMadeWhileOneGoesUpGoesToo();
    void aRefreshWhileOneRunsWaitsForTheNextTimer();
    void removingAnAccountStopsItsSync();
    void aCalendarGoneKeepsChangesNotSent();
    void anotherServerStartsAfresh();
    void theSameServerWrittenOtherwiseKeepsItsCopies();
    void resyncStartsOver();
    void guestsAddedAreForTheServerToInvite();
    void guestsAlreadyThereAreLeftAlone();
    void noAddressNoInvitations();
    void aNewLookGoesToTheServer();
    void calendarsAreMadeAndDeletedOnTheServer();
    void aServerThatRefusesCalendarsSaysSo();
    void calendarChangesTakeTurnsWithSyncs();
    void importedEventsGoToTheServer();
    void aLookTurnedDownComesBack();
    void looksGivenInSettingsBecomeTheCalendars();
    void aNewColorKeepsANameGivenElsewhere();
    void aLookWaitsWhileTheServerIsDown();
    void aLookKeptOutlivesTheListing();
    void aLookGivenWhileOneIsSentGoesNext();

private:
    void sync();
    [[nodiscard]] QList<Event> week() const;
    [[nodiscard]] QString calendarId(const QString &name) const;
    /// How many requests matched, for what a round should and should not send.
    [[nodiscard]] qsizetype countRequests(const QByteArray &method,
                                          const QByteArray &bodyContains = {},
                                          const QByteArray &target = {}) const;

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FakeCalDavServer> m_server;
    std::unique_ptr<QNetworkAccessManager> m_network;
    std::unique_ptr<FakeTokenStore> m_tokens;
    std::unique_ptr<CalDavSource> m_source;
};

namespace {

const QDateTime kMonday(QDate(2026, 10, 5), QTime(0, 0), QTimeZone::UTC);

QByteArray calendarText(const QByteArray &uid, const QByteArray &summary, int hour = 12)
{
    const QByteArray start = QByteArray::number(hour).rightJustified(2, '0');
    const QByteArray end = QByteArray::number(hour + 1).rightJustified(2, '0');
    return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//EN\r\nBEGIN:VEVENT\r\nUID:" + uid +
           "\r\nDTSTART:20261006T" + start + "0000Z\r\nDTEND:20261006T" + end +
           "0000Z\r\nSUMMARY:" + summary + "\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
}

QString outcome(const std::function<void(CalendarSource::Created)> &call)
{
    QString error = u"no answer"_s;
    call([&error](const Outcome &result) { error = result.error; });
    return error;
}

} // namespace

void TestCalDavSource::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_server = std::make_unique<FakeCalDavServer>();
    m_server->addCalendar("work", "Work");
    m_server->addCalendar("shared", "Team", false);
    m_server->putElsewhere("work", "lunch.ics", calendarText("lunch", "Lunch"));
    m_network = std::make_unique<QNetworkAccessManager>();
    m_tokens = std::make_unique<FakeTokenStore>();
    m_tokens->secrets.insert(u"me@example.com"_s, u"app-password"_s);
    m_source = std::make_unique<CalDavSource>(m_dir->path(), m_network.get(), m_tokens.get());
    m_source->setAccounts({{u"me@example.com"_s, m_server->url(), u"me"_s}});
}

void TestCalDavSource::sync()
{
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    m_source->refresh();
    QVERIFY(synced.wait(5000));
}

QList<Event> TestCalDavSource::week() const
{
    return m_source->eventsBetween(kMonday, kMonday.addDays(7), QTimeZone::UTC);
}

QString TestCalDavSource::calendarId(const QString &name) const
{
    for (const CalendarInfo &calendar : m_source->calendars()) {
        if (calendar.displayName == name)
            return calendar.id;
    }
    return {};
}

qsizetype TestCalDavSource::countRequests(const QByteArray &method, const QByteArray &bodyContains,
                                          const QByteArray &target) const
{
    qsizetype count = 0;
    for (const FakeHttpServer::Request &request : m_server->server.requests) {
        if (request.method != method)
            continue;
        if (!target.isEmpty() && request.target != target)
            continue;
        if (!bodyContains.isEmpty() && !request.body.contains(bodyContains))
            continue;
        ++count;
    }
    return count;
}

void TestCalDavSource::firstSyncBringsCalendarsDown()
{
    sync();
    QVERIFY2(m_source->lastError().isEmpty(), qPrintable(m_source->lastError()));
    const QList<CalendarInfo> calendars = m_source->calendars();
    QCOMPARE(calendars.size(), 2);
    QVERIFY(!calendarId(u"Work"_s).isEmpty());
    for (const CalendarInfo &calendar : calendars) {
        QCOMPARE(calendar.account, u"me@example.com"_s);
        QCOMPARE(calendar.writable, calendar.displayName == u"Work");
    }
    QCOMPARE(week().size(), 1);
    QCOMPARE(week().first().summary, u"Lunch"_s);
    QVERIFY(m_source->lastSynced().isValid());
}

void TestCalDavSource::changesGoUpAndComeDown()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);

    // Made here, it lands on the server.
    EventDraft draft;
    draft.calendarId = work;
    draft.summary = u"Planning"_s;
    draft.start = kMonday.addDays(2).addSecs(9 * 3600);
    draft.end = draft.start.addSecs(3600);
    draft.id = u"planning"_s;
    QVERIFY(outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QVERIFY(synced.wait(5000));
    QVERIFY(m_source->waitingChanges().isEmpty());
    const auto &items = m_server->calendars[FakeCalDavServer::calendarPath("work")].items;
    QVERIFY(items.contains("/dav/calendars/me/work/planning.ics"));

    // Moved here, the server's copy moves; deleted here, it goes.
    Event lunch;
    for (const Event &each : week()) {
        if (each.summary == u"Lunch")
            lunch = each;
    }
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    QVERIFY(synced.wait(5000));
    QVERIFY(items.value("/dav/calendars/me/work/lunch.ics").data.contains("T130000Z"));
    QVERIFY(outcome([&](auto done) { m_source->deleteEvent(lunch, false, done); }).isEmpty());
    QVERIFY(synced.wait(5000));
    QVERIFY(!items.contains("/dav/calendars/me/work/lunch.ics"));

    // Made elsewhere, it comes down; deleted elsewhere, it goes here too.
    m_server->putElsewhere("work", "dentist.ics", calendarText("dentist", "Dentist", 15));
    m_server->removeElsewhere("work", "planning.ics");
    sync();
    QCOMPARE(week().size(), 1);
    QCOMPARE(week().first().summary, u"Dentist"_s);

    // A calendar the user may only read takes nothing.
    draft.calendarId = calendarId(u"Team"_s);
    QVERIFY(!outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
}

void TestCalDavSource::serversWithoutTokensCompareVersions()
{
    m_server->syncTokens = false;
    sync();
    QCOMPARE(week().size(), 1);
    m_server->putElsewhere("work", "lunch.ics", calendarText("lunch", "Lunch, moved", 14));
    m_server->putElsewhere("work", "dentist.ics", calendarText("dentist", "Dentist", 15));
    sync();
    QStringList summaries;
    for (const Event &each : week())
        summaries << each.summary;
    summaries.sort();
    QCOMPARE(summaries, (QStringList{u"Dentist"_s, u"Lunch, moved"_s}));
    m_server->removeElsewhere("work", "dentist.ics");
    sync();
    QCOMPARE(week().size(), 1);
}

void TestCalDavSource::aServerThatListsEverythingIsNotReadInFullAgain()
{
    m_server->fullListings = true;
    sync();
    QCOMPARE(week().size(), 1);

    // Nothing changed: nothing is fetched, no copy is touched, nothing reloads.
    const QString lunch = m_dir->filePath(u"me@example.com/work/lunch.ics"_s);
    const QDateTime written = QFileInfo(lunch).lastModified();
    const qsizetype fetches = countRequests("REPORT", "calendar-multiget");
    QTest::qWait(400); // had anything been written, the watcher would say so by now
    QSignalSpy changed(m_source.get(), &CalendarSource::changed);
    sync();
    QTest::qWait(400);
    QCOMPARE(countRequests("REPORT", "calendar-multiget"), fetches);
    QCOMPARE(QFileInfo(lunch).lastModified(), written);
    QCOMPARE(changed.size(), 0);

    // Changed elsewhere, and only that one is read.
    m_server->putElsewhere("work", "dentist.ics", calendarText("dentist", "Dentist", 15));
    sync();
    QCOMPARE(countRequests("REPORT", "calendar-multiget"), fetches + 1);
    QCOMPARE(week().size(), 2);
}

void TestCalDavSource::theServersVersionWinsAConflict()
{
    sync();
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    // Changed elsewhere after the last sync, and here before the next.
    m_server->putElsewhere("work", "lunch.ics", calendarText("lunch", "Lunch with Sam"));
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    QVERIFY(synced.wait(5000));
    QCOMPARE(errors.size(), 1);
    QCOMPARE(week().first().summary, u"Lunch with Sam"_s);
    QCOMPARE(week().first().start.time(), QTime(12, 0));
    QVERIFY(m_source->waitingChanges().isEmpty());
}

void TestCalDavSource::changesWaitWhileTheServerIsDown()
{
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    const auto up = std::move(m_server->server.replier);
    m_server->server.replier = [](const FakeHttpServer::Request &) {
        return FakeHttpServer::Reply{503, "down", {}, "text/plain"};
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    QVERIFY(synced.wait(5000));
    // Kept, as made, until the server is back.
    QCOMPARE(week().first().start.time(), QTime(13, 0));
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QVERIFY(!m_source->lastError().isEmpty());

    m_server->server.replier = up;
    sync();
    QVERIFY(m_source->waitingChanges().isEmpty());
    QVERIFY(m_source->lastError().isEmpty());
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/lunch.ics")
                .data.contains("T130000Z"));
}

void TestCalDavSource::oneCalendarFailingKeepsTheOthers()
{
    sync();
    // The shared calendar cannot be reached at all; Work reads as ever.
    const auto up = m_server->server.replier;
    m_server->server.replier = [up](const FakeHttpServer::Request &request) {
        if (request.target == FakeCalDavServer::calendarPath("shared"))
            return FakeHttpServer::Reply{503, "busy", {}, "text/plain"};
        return up(request);
    };
    m_server->putElsewhere("work", "dentist.ics", calendarText("dentist", "Dentist", 15));
    sync();
    QVERIFY2(!m_source->lastError().isEmpty(), qPrintable(m_source->lastError()));
    QCOMPARE(week().size(), 2);
    QCOMPARE(countRequests("REPORT", "sync-collection", FakeCalDavServer::calendarPath("work")), 2);
}

void TestCalDavSource::wrongPasswordsSaySo()
{
    m_tokens->secrets.insert(u"me@example.com"_s, u"guess"_s);
    sync();
    QVERIFY(m_source->lastError().contains(u"app password"_s));
    QVERIFY(m_source->calendars().isEmpty());
    m_tokens->secrets.clear();
    sync();
    QVERIFY(m_source->lastError().contains(u"sign in again"_s));
}

void TestCalDavSource::aForgottenTokenStartsOver()
{
    sync();
    QCOMPARE(week().size(), 1);
    // Deleted elsewhere while the server forgot where Callie was.
    m_server->removeElsewhere("work", "lunch.ics");
    m_server->forgetTokens = true;
    sync();
    QVERIFY2(m_source->lastError().isEmpty(), qPrintable(m_source->lastError()));
    QVERIFY(week().isEmpty());
}

void TestCalDavSource::anUnchangedCalendarIsLeftAlone()
{
    sync();
    const auto workReads = [this] {
        return countRequests("REPORT", "sync-collection", FakeCalDavServer::calendarPath("work"));
    };
    QCOMPARE(workReads(), 1);

    // The listing's tag is the one it was read under, so it is left alone.
    QTest::qWait(400);
    QSignalSpy changed(m_source.get(), &CalendarSource::changed);
    sync();
    QTest::qWait(400);
    QCOMPARE(workReads(), 1);
    QCOMPARE(changed.size(), 0);

    // A change elsewhere moves the tag, and it is read again.
    m_server->putElsewhere("work", "dentist.ics", calendarText("dentist", "Dentist", 15));
    sync();
    QCOMPARE(workReads(), 2);
    QCOMPARE(week().size(), 2);
}

void TestCalDavSource::anUnchangedCalendarIsReadEverySoOften()
{
    sync();
    const auto workReads = [this] {
        return countRequests("REPORT", "sync-collection", FakeCalDavServer::calendarPath("work"));
    };
    QCOMPARE(workReads(), 1);

    // The last read, a week ago: the tag still matches, but it is due.
    const QString statePath = m_dir->filePath(u"me@example.com/work/.callie-dav.json"_s);
    QFile stateFile(statePath);
    QVERIFY(stateFile.open(QIODevice::ReadOnly));
    QJsonObject state = QJsonDocument::fromJson(stateFile.readAll()).object();
    stateFile.close();
    state.insert(u"pulledAt"_s,
                 QDateTime::currentDateTimeUtc().addSecs(-7 * 24 * 3600).toString(Qt::ISODate));
    QVERIFY(stateFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    stateFile.write(QJsonDocument(state).toJson());
    stateFile.close();

    sync();
    QCOMPARE(workReads(), 2);

    // The fresh timestamp holds the next rounds to their skip.
    sync();
    QCOMPARE(workReads(), 2);
}

void TestCalDavSource::busyOrSignedOutServersKeepTheChange()
{
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    const auto up = m_server->server.replier;
    for (const int status : {429, 401}) {
        m_server->server.replier = [up, status](const FakeHttpServer::Request &request) {
            if (request.method == "PUT")
                return FakeHttpServer::Reply{status, "", {}, "text/plain"};
            return up(request);
        };
        const Event lunch = week().first();
        QVERIFY(outcome([&](auto done) {
                    m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                        false, done);
                }).isEmpty());
        QVERIFY(synced.wait(5000));
        // Kept as made, and still to go.
        QCOMPARE(week().first().start, lunch.start.addSecs(3600));
        QVERIFY(!m_source->waitingChanges().isEmpty());
    }
    m_server->server.replier = up;
    sync();
    QVERIFY(m_source->waitingChanges().isEmpty());
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/lunch.ics")
                .data.contains("T140000Z"));
}

void TestCalDavSource::aChangeMadeWhileOneGoesUpGoesToo()
{
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    const auto up = m_server->server.replier;
    bool again = true;
    // While the first move is on its way, the event is moved once more.
    m_server->server.replier = [this, up, &again](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(again, false)) {
            const Event lunch = week().first();
            m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600), false,
                                [](const Outcome &) {});
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!again && m_source->waitingChanges().isEmpty() && !m_source->syncing(),
                             5000);
    QCOMPARE(week().first().start.time(), QTime(14, 0));
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/lunch.ics")
                .data.contains("T140000Z"));
}

void TestCalDavSource::aRefreshWhileOneRunsWaitsForTheNextTimer()
{
    sync();
    const auto up = m_server->server.replier;
    qsizetype listings = 0;
    bool asked = false;
    m_server->server.replier = [&](const FakeHttpServer::Request &request) {
        if (request.method == "PROPFIND" && request.target == m_server->homeHref) {
            ++listings;
            // As the five-minute timer does: asked again while one runs.
            if (!std::exchange(asked, true))
                m_source->refresh();
        }
        return up(request);
    };
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    m_source->refresh();
    QVERIFY(synced.wait(5000));
    // A round queued behind this one would list the calendars once more.
    QTest::qWait(400);
    QCOMPARE(listings, 1);
}

void TestCalDavSource::removingAnAccountStopsItsSync()
{
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    m_source->refresh();
    QVERIFY(m_source->syncing());
    QString error;
    QVERIFY(m_source->forget(u"me@example.com"_s, &error));
    QVERIFY(!m_source->syncing());
    QCOMPARE(synced.size(), 1);
    QTest::qWait(300);
    QVERIFY(m_source->calendars().isEmpty());
    QVERIFY(QDir(m_dir->path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
}

void TestCalDavSource::aCalendarGoneKeepsChangesNotSent()
{
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    const auto up = m_server->server.replier;
    // A change that cannot go yet, then the calendar is deleted on the server.
    m_server->server.replier = [up](const FakeHttpServer::Request &request) {
        if (request.method == "PUT")
            return FakeHttpServer::Reply{503, "", {}, "text/plain"};
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    QVERIFY(synced.wait(5000));
    m_server->server.replier = up;
    m_server->calendars.remove(FakeCalDavServer::calendarPath("work"));
    qsizetype puts = 0;
    for (const auto &request : m_server->server.requests)
        puts += request.method == "PUT" ? 1 : 0;
    sync();

    // Kept as made, read-only, never sent anywhere, and the user is told.
    QCOMPARE(week().first().start.time(), QTime(13, 0));
    QVERIFY(!m_source->calendars().isEmpty());
    for (const CalendarInfo &calendar : m_source->calendars())
        QVERIFY(!calendar.writable);
    qsizetype after = 0;
    for (const auto &request : m_server->server.requests)
        after += request.method == "PUT" ? 1 : 0;
    QCOMPARE(after, puts);
    QVERIFY2(m_source->lastError().contains(u"gone from the server"_s),
             qPrintable(m_source->lastError()));
}

void TestCalDavSource::anotherServerStartsAfresh()
{
    sync();
    QCOMPARE(m_source->calendars().size(), 2);
    // Signed in again to another server: its calendars, and none of the old.
    FakeCalDavServer other;
    other.addCalendar("home", "Home");
    m_source->setAccounts({{u"me@example.com"_s, other.url(), u"me"_s}});
    sync();
    QVERIFY2(m_source->lastError().isEmpty(), qPrintable(m_source->lastError()));
    QCOMPARE(m_source->calendars().size(), 1);
    QCOMPARE(m_source->calendars().first().displayName, u"Home"_s);
    QVERIFY(week().isEmpty());
}

void TestCalDavSource::theSameServerWrittenOtherwiseKeepsItsCopies()
{
    sync();
    const QDir copies(m_dir->filePath(u"me@example.com"_s));
    const QStringList before = copies.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QVERIFY(!before.isEmpty());
    // No last slash, and the scheme in capitals: the same server.
    QUrl written = m_server->url();
    written.setPath(QString());
    written.setScheme(u"HTTP"_s);
    m_source->setAccounts({{u"me@example.com"_s, written, u"me"_s}});
    sync();
    QCOMPARE(copies.entryList(QDir::Dirs | QDir::NoDotAndDotDot), before);
    QCOMPARE(week().size(), 1);
}

void TestCalDavSource::resyncStartsOver()
{
    sync();
    // A copy gone wrong, as by hand: resync throws it away and fetches anew.
    const QDir work(m_dir->filePath(u"me@example.com/work"_s));
    QFile broken(work.filePath(u"lunch.ics"_s));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write("not a calendar");
    broken.close();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    QString error;
    QVERIFY2(m_source->resync(u"me@example.com"_s, &error), qPrintable(error));
    QVERIFY(synced.wait(5000));
    QCOMPARE(week().size(), 1);
    QCOMPARE(week().first().summary, u"Lunch"_s);
    QVERIFY(!m_source->resync(u"nobody@example.com"_s, &error));
}

void TestCalDavSource::guestsAddedAreForTheServerToInvite()
{
    sync();
    for (const CalendarInfo &calendar : m_source->calendars())
        QCOMPARE(calendar.invites, calendar.writable);
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    EventEdit edit;
    edit.guests = QStringList{u"alex@example.com"_s};
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->updateEvent(lunch, edit, EditScope::ThisEvent, done);
            }).isEmpty());
    QVERIFY(synced.wait(5000));
    const QByteArray sent = m_server->calendars[FakeCalDavServer::calendarPath("work")]
                                .items.value("/dav/calendars/me/work/lunch.ics")
                                .data;
    QVERIFY(sent.toLower().contains("organizer:mailto:me@example.com"));
    QVERIFY(sent.contains("alex@example.com"));
}

void TestCalDavSource::guestsAlreadyThereAreLeftAlone()
{
    QByteArray planning = calendarText("plan", "Planning", 15);
    planning.replace("SUMMARY:", "ATTENDEE:mailto:alex@example.com\r\nSUMMARY:");
    m_server->putElsewhere("work", "plan.ics", planning);
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    const QList<Event> events = week();
    const auto plan = std::ranges::find(events, u"Planning"_s, &Event::summary);
    QVERIFY(plan != events.cend());
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(*plan, plan->start.addSecs(3600), plan->end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    QVERIFY(synced.wait(5000));
    const QByteArray sent = m_server->calendars[FakeCalDavServer::calendarPath("work")]
                                .items.value("/dav/calendars/me/work/plan.ics")
                                .data;
    QVERIFY(sent.contains("T160000Z"));
    QVERIFY(!sent.toLower().contains("organizer"));
}

void TestCalDavSource::noAddressNoInvitations()
{
    m_server->address.clear();
    sync();
    QVERIFY(!m_source->calendars().isEmpty());
    for (const CalendarInfo &calendar : m_source->calendars())
        QVERIFY(!calendar.invites);
}

void TestCalDavSource::importedEventsGoToTheServer()
{
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    int count = -1;
    m_source->importEvents(calendarId(u"Work"_s), calendarText("party", "Party", 18),
                           [&count](int imported, const QString &) { count = imported; });
    QCOMPARE(count, 1);
    QVERIFY(synced.wait(5000));
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/party.ics")
                .data.contains("SUMMARY:Party"));
}

void TestCalDavSource::calendarsAreMadeAndDeletedOnTheServer()
{
    // Made before the first sync, there is nowhere to put it yet.
    QString made = u"no answer"_s;
    QString error = u"no answer"_s;
    m_source->createCalendar(u"me@example.com"_s, u"Book club"_s, {},
                             [&](const QString &id, const QString &failed) {
                                 made = id;
                                 error = failed;
                             });
    QTRY_VERIFY(error != u"no answer");
    QVERIFY(made.isEmpty());

    sync();
    error = u"no answer"_s;
    m_source->createCalendar(u"me@example.com"_s, u"Book club"_s, QColor(u"#ff0066"_s),
                             [&](const QString &id, const QString &failed) {
                                 made = id;
                                 error = failed;
                             });
    QTRY_VERIFY(error != u"no answer");
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(calendarId(u"Book club"_s), made);
    const auto onServer = [this] {
        for (auto it = m_server->calendars.cbegin(); it != m_server->calendars.cend(); ++it) {
            if (it->name == "Book club")
                return it.key();
        }
        return QByteArray();
    };
    QVERIFY(!onServer().isEmpty());
    QCOMPARE(m_server->calendars.value(onServer()).color, "#FF0066FF");

    // Synced, it is the same calendar, and takes events.
    sync();
    QCOMPARE(m_source->calendars().size(), 3);
    EventDraft draft;
    draft.calendarId = made;
    draft.summary = u"Chapter 3"_s;
    draft.start = kMonday.addDays(3).addSecs(19 * 3600);
    draft.end = draft.start.addSecs(3600);
    QVERIFY(outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
    sync();
    QCOMPARE(m_server->calendars.value(onServer()).items.size(), 1);

    // Deleted, it goes from the server and from here, and stays gone.
    error = u"no answer"_s;
    m_source->removeCalendar(made, [&error](const QString &failed) { error = failed; });
    QTRY_VERIFY(error != u"no answer");
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(onServer().isEmpty());
    QVERIFY(calendarId(u"Book club"_s).isEmpty());
    sync();
    QCOMPARE(m_source->calendars().size(), 2);
}

void TestCalDavSource::aServerThatRefusesCalendarsSaysSo()
{
    sync();
    m_server->refuseCalendars = true;
    QString error = u"no answer"_s;
    m_source->createCalendar(u"me@example.com"_s, u"Book club"_s, {},
                             [&error](const QString &, const QString &failed) { error = failed; });
    QTRY_VERIFY(error != u"no answer");
    QVERIFY(error.contains(u"website"_s));
    QVERIFY(calendarId(u"Book club"_s).isEmpty());

    const QString work = calendarId(u"Work"_s);
    error = u"no answer"_s;
    m_source->removeCalendar(work, [&error](const QString &failed) { error = failed; });
    QTRY_VERIFY(error != u"no answer");
    QVERIFY(!error.isEmpty());
    QCOMPARE(calendarId(u"Work"_s), work);
}

void TestCalDavSource::calendarChangesTakeTurnsWithSyncs()
{
    sync();
    m_server->addCalendar("club", "Club");
    m_server->addCalendar("trip", "Trip");
    sync();
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);

    // Deleted while a sync is under way: it waits, and the sync cannot bring it back.
    m_source->refresh();
    QVERIFY(m_source->syncing());
    QString error = u"no answer"_s;
    m_source->removeCalendar(calendarId(u"Club"_s),
                             [&error](const QString &failed) { error = failed; });
    QTRY_VERIFY(error != u"no answer");
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QTRY_VERIFY(!m_source->syncing());
    QVERIFY(calendarId(u"Club"_s).isEmpty());

    // A sync asked for while a delete is under way waits for it.
    error = u"no answer"_s;
    m_source->removeCalendar(calendarId(u"Trip"_s),
                             [&error](const QString &failed) { error = failed; });
    m_source->refresh();
    QTRY_VERIFY(error != u"no answer");
    QTRY_VERIFY(!m_source->syncing());
    QVERIFY(calendarId(u"Trip"_s).isEmpty());
    QVERIFY(!m_server->calendars.contains(FakeCalDavServer::calendarPath("trip")));

    // Resyncing waits for a change under way; removing the account lets it answer.
    m_server->addCalendar("book", "Book");
    sync();
    error = u"no answer"_s;
    m_source->removeCalendar(calendarId(u"Book"_s),
                             [&error](const QString &failed) { error = failed; });
    QString refused;
    QVERIFY(!m_source->resync(u"me@example.com"_s, &refused));
    QVERIFY(!refused.isEmpty());
    QString forgotten;
    QVERIFY(m_source->forget(u"me@example.com"_s, &forgotten));
    QTRY_VERIFY(error != u"no answer");
    QVERIFY(!m_source->syncing());
}

void TestCalDavSource::aNewLookGoesToTheServer()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    QString error;
    QVERIFY(m_source->setLook(work, u"Office"_s, QColor(u"#ff0066"_s), &error));
    // Shown at once, and sent with the next sync.
    QCOMPARE(calendarId(u"Office"_s), work);
    QCOMPARE(m_source->waitingChanges().size(), 1);
    sync();
    QVERIFY2(m_source->lastError().isEmpty(), qPrintable(m_source->lastError()));
    const FakeCalDavServer::Calendar &calendar =
        m_server->calendars[FakeCalDavServer::calendarPath("work")];
    QCOMPARE(calendar.name, "Office");
    QCOMPARE(calendar.color, "#FF0066FF");
    QVERIFY(m_source->waitingChanges().isEmpty());
    sync();
    QCOMPARE(calendarId(u"Office"_s), work);
    for (const CalendarInfo &info : m_source->calendars()) {
        if (info.id == work)
            QCOMPARE(info.color, QColor(u"#ff0066"_s));
    }
}

void TestCalDavSource::aLookTurnedDownComesBack()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    m_server->refuseLooks = true;
    QString error;
    QVERIFY(m_source->setLook(work, u"Office"_s, {}, &error));
    QSignalSpy refused(m_source.get(), &CalendarSource::errorOccurred);
    sync();
    QVERIFY(!m_source->lastError().isEmpty());
    QCOMPARE(refused.size(), 1);
    QCOMPARE(calendarId(u"Work"_s), work);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QVERIFY(!m_source->setLook(u"caldav:nobody/work"_s, u"Office"_s, {}, &error));
}

void TestCalDavSource::looksGivenInSettingsBecomeTheCalendars()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    Settings settings(m_dir->filePath(u"settings.ini"_s));
    // Given before, it stays on this computer.
    settings.setCalendarColor(work, QColor(u"#123456"_s));
    m_source->followLooks(&settings);
    settings.setCalendarName(u"google-calendar"_s, u"Mine"_s);
    settings.setCalendarName(work, u"Office"_s);
    // The calendar's own name now, so nothing is left to stand over it.
    QCOMPARE(calendarId(u"Office"_s), work);
    QVERIFY(!settings.calendarLooks().value(work).toMap().contains(u"name"_s));
    QCOMPARE(settings.calendarLooks().value(work).toMap().value(u"color"_s).toString(),
             u"#123456"_s);
    QVERIFY(settings.calendarLooks().contains(u"google-calendar"_s));
    sync();
    const FakeCalDavServer::Calendar &calendar =
        m_server->calendars[FakeCalDavServer::calendarPath("work")];
    QCOMPARE(calendar.name, "Office");
    QCOMPARE(calendar.color, "#33B679FF");
}

void TestCalDavSource::aNewColorKeepsANameGivenElsewhere()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    m_server->calendars[FakeCalDavServer::calendarPath("work")].name = "Desk";
    QString error;
    QVERIFY(m_source->setLook(work, {}, QColor(u"#ff0066"_s), &error));
    sync();
    const FakeCalDavServer::Calendar &calendar =
        m_server->calendars[FakeCalDavServer::calendarPath("work")];
    QCOMPARE(calendar.name, "Desk");
    QCOMPARE(calendar.color, "#FF0066FF");
    QCOMPARE(calendarId(u"Desk"_s), work);
}

void TestCalDavSource::aLookWaitsWhileTheServerIsDown()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    const auto up = std::move(m_server->server.replier);
    m_server->server.replier = [](const FakeHttpServer::Request &) {
        return FakeHttpServer::Reply{503, "down", {}, "text/plain"};
    };
    QString error;
    QVERIFY(m_source->setLook(work, u"Office"_s, {}, &error));
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    m_source->refresh();
    QVERIFY(synced.wait(5000));
    QVERIFY(!m_source->lastError().isEmpty());
    QCOMPARE(m_source->waitingChanges().size(), 1);
    QCOMPARE(calendarId(u"Office"_s), work);

    m_server->server.replier = up;
    sync();
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(m_server->calendars[FakeCalDavServer::calendarPath("work")].name, "Office");
}

void TestCalDavSource::aLookKeptOutlivesTheListing()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    // Only the rename fails, so the listing still comes down.
    const auto up = m_server->server.replier;
    m_server->server.replier = [up](const FakeHttpServer::Request &request) {
        if (request.method == "PROPPATCH")
            return FakeHttpServer::Reply{503, "busy", {}, "text/plain"};
        return up(request);
    };
    QString error;
    QVERIFY(m_source->setLook(work, u"Office"_s, QColor(u"#ff0066"_s), &error));
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    m_source->refresh();
    QVERIFY(synced.wait(5000));
    QCOMPARE(calendarId(u"Office"_s), work);
    for (const CalendarInfo &calendar : m_source->calendars()) {
        if (calendar.id == work)
            QCOMPARE(calendar.color, QColor(u"#ff0066"_s));
    }
    QCOMPARE(m_source->waitingChanges().size(), 1);
}

void TestCalDavSource::aLookGivenWhileOneIsSentGoesNext()
{
    sync();
    const QString work = calendarId(u"Work"_s);
    // Renamed again while the first name is on its way.
    const auto up = m_server->server.replier;
    bool renamed = false;
    m_server->server.replier = [&, up](const FakeHttpServer::Request &request) {
        if (request.method == "PROPPATCH" && !renamed) {
            renamed = true;
            QString again;
            m_source->setLook(work, u"Studio"_s, {}, &again);
        }
        return up(request);
    };
    QString error;
    QVERIFY(m_source->setLook(work, u"Office"_s, {}, &error));
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    m_source->refresh();
    QVERIFY(synced.wait(5000));
    QVERIFY(renamed);
    QCOMPARE(calendarId(u"Studio"_s), work);
    QCOMPARE(m_source->waitingChanges().size(), 1);
    sync();
    QCOMPARE(m_server->calendars[FakeCalDavServer::calendarPath("work")].name, "Studio");
}

QTEST_MAIN(TestCalDavSource)
#include "tst_caldavsource.moc"
