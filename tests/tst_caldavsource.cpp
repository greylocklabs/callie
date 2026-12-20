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
    void aChangeThatNeverGetsThroughIsLeftAlone();
    void aStuckChangeDoesNotBlockTheOthers();
    void aHeldChangeIsTriedAgainWhenItsAttemptExpires();
    void aChangeWithTheNetworkDownIsNotHeld();
    void aServerThatClosesTheConnectionHoldsTheChange();
    void aNewerChangeSurvivesADelayedAnswer();
    void aChangeDuringAnUnansweredSendSurvivesItsAnswer();
    void anIntermediateVersionDoesNotResolveAnAttempt();
    void aWriteThatLandedLateIsNotAConflict();
    void aDeleteThatLandedLateIsNotAConflict();
    void aCreatedEventThatLandedLateIsNotAConflict();
    void aRecreatedEventSurvivesADelayedDelete();
    void aFailedReconciliationKeepsTheAttemptHeld();
    void aCopyThatDoesNotComeDownKeepsTheChangeWaiting();
    void aCopyLeftOutOfTheAnswerKeepsTheChangeWaiting();
    void aFetchNeverFinishedLeavesTheChangeWaiting();
    void aPendingFullListingIsNotFetched();
    void changesWaitWhileTheServerIsDown();
    void oneCalendarFailingKeepsTheOthers();
    void wrongPasswordsSaySo();
    void aForgottenTokenStartsOver();
    void anUnchangedCalendarIsLeftAlone();
    void anUnchangedCalendarIsReadEverySoOften();
    void busyOrSignedOutServersKeepTheChange();
    void aChangeMadeWhileOneGoesUpGoesToo();
    void aRefreshWhileOneRunsWaitsForTheNextTimer();
    void aSyncTakesTheRoundAChangeAskedFor();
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
    void expireLunch();
    void expirePending(const QString &fileName);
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

void TestCalDavSource::expireLunch()
{
    expirePending(u"lunch.ics"_s);
}

void TestCalDavSource::expirePending(const QString &fileName)
{
    const QString statePath = m_dir->filePath(u"me@example.com/work/.callie-dav.json"_s);
    QFile file(statePath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QJsonObject state = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    QJsonObject pending = state[u"pending"_s].toObject();
    QJsonObject held = pending[fileName].toObject();
    held.insert(u"inFlight"_s, QDateTime::currentDateTimeUtc().toSecsSinceEpoch() - 16 * 60);
    pending.insert(fileName, held);
    state.insert(u"pending"_s, pending);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QJsonDocument(state).toJson());
    file.close();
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

void TestCalDavSource::aChangeThatNeverGetsThroughIsLeftAlone()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    m_server->server.replier = [up](const FakeHttpServer::Request &request) {
        if (request.method == "PUT")
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");

    sync(); // The send gets no answer, so the change is held back.
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->lastError().isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());

    sync(); // Held back: nothing is sent again, and the round has nothing to fail.
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->lastError().isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());
}

void TestCalDavSource::aStuckChangeDoesNotBlockTheOthers()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    m_server->server.replier = [up](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && request.target.contains("lunch.ics"))
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        return up(request);
    };
    // Two changes waiting: one whose send never answers, one that must still go.
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    EventDraft draft;
    draft.calendarId = calendarId(u"Work"_s);
    draft.id = u"dentist"_s;
    draft.summary = u"Dentist"_s;
    draft.start = kMonday.addDays(3).addSecs(15 * 3600);
    draft.end = draft.start.addSecs(3600);
    QVERIFY(outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
    // Both changes wait in the one calendar: one folder, two changes.
    QCOMPARE(m_source->waitingChanges().size(), 1);
    QVERIFY(m_source->waitingChanges().first().contains(u"2 changes"_s));

    sync();

    // The unanswered one waits; the other is on the server and out of the queue.
    QVERIFY(!m_source->lastError().isEmpty());
    QCOMPARE(m_source->waitingChanges().size(), 1);
    QVERIFY(m_source->waitingChanges().first().startsWith(u"1 changes"_s));
    const auto &items = m_server->calendars[FakeCalDavServer::calendarPath("work")].items;
    QVERIFY(items.contains("/dav/calendars/me/work/dentist.ics"));
    QVERIFY(
        !items.value("/dav/calendars/me/work/lunch.ics").data.contains("DTSTART:20261006T130000Z"));
}

void TestCalDavSource::aHeldChangeIsTriedAgainWhenItsAttemptExpires()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    m_server->server.replier = [up](const FakeHttpServer::Request &request) {
        if (request.method == "PUT")
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");

    sync(); // Held back after the unanswered send.
    QCOMPARE(countRequests("PUT"), puts + 1);

    // The attempt is old enough to be assumed dead, so it goes out again.
    expireLunch();

    sync();
    QCOMPARE(countRequests("PUT"), puts + 2);
    QVERIFY(!m_source->waitingChanges().isEmpty());
}

void TestCalDavSource::aChangeWithTheNetworkDownIsNotHeld()
{
    sync();
    m_server->server.down();
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();

    // The write never left this machine, so nothing waits out an attempt.
    QVERIFY(!m_source->lastError().isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());

    m_server->server.up();
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().start.time(), QTime(13, 0));
}

void TestCalDavSource::aServerThatClosesTheConnectionHoldsTheChange()
{
    sync();
    const auto up = m_server->server.replier;
    m_server->server.replier = [up](const FakeHttpServer::Request &request) {
        if (request.method == "PUT")
            return FakeHttpServer::Reply{-1, "", {}, "text/plain"};
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");

    sync(); // The request went out and the connection dropped: held back.
    // Qt re-sends a request once when the connection dies without an answer,
    // so the wire can see more copies than the one Callie sent.
    QVERIFY(countRequests("PUT") > puts);
    QVERIFY(!m_source->lastError().isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());

    const qsizetype sent = countRequests("PUT");
    sync(); // Held back: nothing is sent again, and the round has nothing to fail.
    QCOMPARE(countRequests("PUT"), sent);
    QVERIFY(m_source->lastError().isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());

    // Past the attempt's expiry the change goes out again, as sent.
    expireLunch();
    m_server->server.replier = up;
    sync();
    QCOMPARE(countRequests("PUT"), sent + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().start.time(), QTime(13, 0));
}

void TestCalDavSource::aNewerChangeSurvivesADelayedAnswer()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);

    // A newer edit keeps the old attempt's hold while the server is unchanged.
    const Event moved = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(moved, moved.start.addSecs(3600), moved.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->lastError().isEmpty());
    QCOMPARE(week().first().start.time(), QTime(14, 0));

    // The first PUT lands without its answer. Its etag alone resolves nothing.
    up(delayed);
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    sync();
    QCOMPARE(errors.size(), 0);
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().start.time(), QTime(14, 0));

    // A final version is also consumed without releasing the attempt early.
    m_server->putElsewhere("work", "lunch.ics", calendarText("lunch", "Server final", 15));
    const QByteArray finalEtag = m_server->calendars[FakeCalDavServer::calendarPath("work")]
                                     .items.value("/dav/calendars/me/work/lunch.ics")
                                     .etag;
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());

    // Expiry forces a full read, even after both versions consumed the token.
    expireLunch();
    sync();
    QCOMPARE(errors.size(), 0);
    QCOMPARE(countRequests("PUT"), puts + 2);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().start.time(), QTime(14, 0));
    const auto &requests = m_server->server.requests;
    const auto sent = std::find_if(requests.crbegin(), requests.crend(),
                                   [](const auto &request) { return request.method == "PUT"; });
    QVERIFY(sent != requests.crend());
    QCOMPARE(sent->headers.value("if-match"), finalEtag);
    const auto listing =
        std::find_if(requests.crbegin(), requests.crend(), [](const auto &request) {
            return request.method == "REPORT" && request.body.contains("sync-collection") &&
                   request.target == FakeCalDavServer::calendarPath("work");
        });
    QVERIFY(listing != requests.crend());
    QVERIFY(listing->body.contains("<d:sync-token></d:sync-token>"));
}

void TestCalDavSource::aChangeDuringAnUnansweredSendSurvivesItsAnswer()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [this, up, &delayed,
                                &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            const Event lunch = week().first();
            m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600), false,
                                [](const Outcome &) {});
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QCOMPARE(week().first().start.time(), QTime(14, 0));

    // The unanswered request carried the old sequence, not the edit made here.
    up(delayed);
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());
    expireLunch();
    sync();
    QCOMPARE(countRequests("PUT"), puts + 2);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().start.time(), QTime(14, 0));
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/lunch.ics")
                .data.contains("DTSTART:20261006T140000Z"));
}

void TestCalDavSource::anIntermediateVersionDoesNotResolveAnAttempt()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    up(delayed);

    // The intermediate etag is visible, but it is not completion.
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());

    // A later final version does not overwrite the waiting copy either.
    m_server->putElsewhere("work", "lunch.ics", calendarText("lunch", "Final", 15));
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().start.time(), QTime(13, 0));

    // Once expired, a full read adopts the final version without another PUT.
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    expireLunch();
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().summary, u"Final"_s);
    QCOMPARE(week().first().start.time(), QTime(15, 0));
    // The version that landed is not the one sent here, so the user hears
    // that the event changed elsewhere.
    QCOMPARE(errors.size(), 1);
}

void TestCalDavSource::aWriteThatLandedLateIsNotAConflict()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    up(delayed); // The write lands late, as it was sent.

    const QString copy = m_dir->filePath(u"me@example.com/work/lunch.ics"_s);
    const QDateTime written = QFileInfo(copy).lastModified();
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    expireLunch();
    sync();

    // The version on the server is the one Callie sent: no conflict was made
    // anywhere, and the copy kept here is left as it is.
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 0);
    QCOMPARE(QFileInfo(copy).lastModified(), written);
    QCOMPARE(week().first().start.time(), QTime(13, 0));
}

void TestCalDavSource::aDeleteThatLandedLateIsNotAConflict()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "DELETE" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) { m_source->deleteEvent(lunch, false, done); }).isEmpty());
    const qsizetype deletes = countRequests("DELETE");
    sync();
    up(delayed); // The delete lands late, as it was sent.

    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    QSignalSpy changed(m_source.get(), &CalendarSource::changed);
    expireLunch();
    sync();

    // The server only agreed with the delete: nothing changed elsewhere, and
    // nothing here was rewritten or announced.
    QCOMPARE(countRequests("DELETE"), deletes + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 0);
    QVERIFY(week().isEmpty());
    QCOMPARE(changed.size(), 0);
}

void TestCalDavSource::aCreatedEventThatLandedLateIsNotAConflict()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    EventDraft draft;
    draft.calendarId = calendarId(u"Work"_s);
    draft.id = u"dentist"_s;
    draft.summary = u"Dentist"_s;
    draft.start = kMonday.addDays(3).addSecs(15 * 3600);
    draft.end = draft.start.addSecs(3600);
    QVERIFY(outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync(); // The send gets no answer, so the change is held back.
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->lastError().isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());
    up(delayed); // The creation lands late, as it was sent.

    const QString copy = m_dir->filePath(u"me@example.com/work/dentist.ics"_s);
    const QDateTime written = QFileInfo(copy).lastModified();
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    expirePending(u"dentist.ics"_s);
    sync();

    // The event is on the server as it was made: no conflict was made
    // anywhere, nothing is sent again, and the copy kept here is left as it is.
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 0);
    QCOMPARE(QFileInfo(copy).lastModified(), written);
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/dentist.ics")
                .data.contains("SUMMARY:Dentist"));
    QCOMPARE(week().size(), 2);
    QVERIFY(std::ranges::any_of(week(),
                                [](const Event &each) { return each.summary == u"Dentist"_s; }));
}

void TestCalDavSource::aRecreatedEventSurvivesADelayedDelete()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "DELETE" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) { m_source->deleteEvent(lunch, false, done); }).isEmpty());
    const qsizetype deletes = countRequests("DELETE");
    const qsizetype puts = countRequests("PUT");
    sync();
    QCOMPARE(countRequests("DELETE"), deletes + 1);

    EventDraft draft;
    draft.calendarId = calendarId(u"Work"_s);
    draft.id = u"lunch"_s;
    draft.summary = u"Lunch again"_s;
    draft.start = kMonday.addDays(1).addSecs(12 * 3600);
    draft.end = draft.start.addSecs(3600);
    QVERIFY(outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
    sync();
    QCOMPARE(countRequests("DELETE"), deletes + 1);
    QCOMPARE(countRequests("PUT"), puts);
    QCOMPARE(week().first().summary, u"Lunch again"_s);

    // The old DELETE does not remove the newer recreation before expiry.
    up(delayed);
    sync();
    QCOMPARE(countRequests("PUT"), puts);
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().summary, u"Lunch again"_s);
    expireLunch();
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(week().first().summary, u"Lunch again"_s);
    const auto &requests = m_server->server.requests;
    const auto sent = std::find_if(requests.crbegin(), requests.crend(),
                                   [](const auto &request) { return request.method == "PUT"; });
    QVERIFY(sent != requests.crend());
    QCOMPARE(sent->headers.value("if-none-match"), QByteArray("*"));
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/lunch.ics")
                .data.contains("SUMMARY:Lunch again"));
}

void TestCalDavSource::aFailedReconciliationKeepsTheAttemptHeld()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    bool unanswered = true;
    m_server->server.replier = [up, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false))
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    expireLunch();

    // The expired attempt gets no release when its full read fails.
    const auto unansweredReplier = m_server->server.replier;
    m_server->server.replier = [unansweredReplier](const FakeHttpServer::Request &request) {
        const bool report = request.method == "REPORT" && request.body.contains("sync-collection");
        if ((report || request.method == "PROPFIND") &&
            request.target == FakeCalDavServer::calendarPath("work"))
            return FakeHttpServer::Reply{503, "busy", {}, "text/plain"};
        return unansweredReplier(request);
    };
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QVERIFY(!m_source->lastError().isEmpty());

    // The next successful full read releases it, and the change goes once.
    m_server->server.replier = unansweredReplier;
    sync();
    QCOMPARE(countRequests("PUT"), puts + 2);
    QVERIFY(m_source->waitingChanges().isEmpty());
}

void TestCalDavSource::aCopyThatDoesNotComeDownKeepsTheChangeWaiting()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    up(delayed); // The write lands late, as it was sent.

    // The copy cannot be fetched while the attempt is reconciled.
    const auto landed = m_server->server.replier;
    m_server->server.replier = [landed](const FakeHttpServer::Request &request) {
        if (request.method == "REPORT" && request.body.contains("calendar-multiget"))
            return FakeHttpServer::Reply{503, "busy", {}, "text/plain"};
        return landed(request);
    };
    const QString copy = m_dir->filePath(u"me@example.com/work/lunch.ics"_s);
    const QDateTime written = QFileInfo(copy).lastModified();
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    expireLunch();
    sync();

    // The change goes back to waiting: nothing is sent again, nothing is
    // written over it, and no conflict is claimed over a copy never seen.
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 0);
    QCOMPARE(QFileInfo(copy).lastModified(), written);
    QVERIFY(!m_source->lastError().isEmpty());

    // When the copy comes down at last and is Callie's own, all settles quietly.
    m_server->server.replier = landed;
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 0);
    QCOMPARE(week().first().start.time(), QTime(13, 0));
}

void TestCalDavSource::aCopyLeftOutOfTheAnswerKeepsTheChangeWaiting()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    up(delayed); // The write lands late, as it was sent.

    // The multiget answer leaves the event out, as a server can when the
    // event is in its listing but not in its answer.
    const auto landed = m_server->server.replier;
    m_server->server.replier = [landed](const FakeHttpServer::Request &request) {
        FakeHttpServer::Reply reply = landed(request);
        if (request.method == "REPORT" && request.body.contains("calendar-multiget")) {
            const QList<QString> parts =
                QString::fromUtf8(reply.body).split(u"<d:response>"_s, Qt::KeepEmptyParts);
            QString out = parts.first();
            for (qsizetype i = 1; i < parts.size(); ++i) {
                if (!parts.at(i).contains(u"lunch.ics"_s))
                    out += u"<d:response>"_s + parts.at(i);
            }
            reply.body = out.toUtf8();
        }
        return reply;
    };
    const QString copy = m_dir->filePath(u"me@example.com/work/lunch.ics"_s);
    const QDateTime written = QFileInfo(copy).lastModified();
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    expireLunch();
    sync();

    // The change waits for its copy: the round must not send it over a
    // version it never read, nor claim a conflict over one.
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 0);
    QCOMPARE(QFileInfo(copy).lastModified(), written);
    QVERIFY(m_source->lastError().isEmpty());

    // The next read brings the copy down, and Callie's own lands in silence.
    m_server->server.replier = landed;
    expireLunch();
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 0);
    QCOMPARE(week().first().start.time(), QTime(13, 0));
}

void TestCalDavSource::aFetchNeverFinishedLeavesTheChangeWaiting()
{
    sync();
    m_source->setTransferTimeout(150);
    const auto up = m_server->server.replier;
    FakeHttpServer::Request delayed;
    bool unanswered = true;
    m_server->server.replier = [up, &delayed, &unanswered](const FakeHttpServer::Request &request) {
        if (request.method == "PUT" && std::exchange(unanswered, false)) {
            delayed = request;
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        }
        return up(request);
    };
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    const qsizetype puts = countRequests("PUT");
    sync();
    up(delayed); // The write lands late, as it was sent.
    m_server->putElsewhere("work", "lunch.ics", calendarText("lunch", "Final", 15));

    // The app quits while the copy that would settle the held change is still
    // on its way: the multiget is left unanswered.
    const auto landed = m_server->server.replier;
    m_server->server.replier = [landed](const FakeHttpServer::Request &request) {
        if (request.method == "REPORT" && request.body.contains("calendar-multiget"))
            return FakeHttpServer::Reply{0, "", {}, "text/plain"};
        return landed(request);
    };
    m_source->setTransferTimeout(5000);
    expireLunch();
    const qsizetype fetches = countRequests("REPORT", "calendar-multiget");
    m_source->refresh();
    QTRY_VERIFY(countRequests("REPORT", "calendar-multiget") == fetches + 1);

    // Until the copy comes down, the change is still waiting on disk.
    QFile file(m_dir->filePath(u"me@example.com/work/.callie-dav.json"_s));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject state = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    QVERIFY(state[u"pending"_s].toObject().contains(u"lunch.ics"_s));

    // Restarted, the held change is settled from the copy that does come down.
    m_source.reset();
    m_server->server.replier = landed;
    m_network = std::make_unique<QNetworkAccessManager>();
    m_source = std::make_unique<CalDavSource>(m_dir->path(), m_network.get(), m_tokens.get());
    m_source->setAccounts({{u"me@example.com"_s, m_server->url(), u"me"_s}});
    m_source->setTransferTimeout(150);
    QSignalSpy errors(m_source.get(), &CalendarSource::errorOccurred);
    sync();
    QCOMPARE(countRequests("PUT"), puts + 1);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(errors.size(), 1);
    QCOMPARE(week().first().summary, u"Final"_s);
    QCOMPARE(week().first().start.time(), QTime(15, 0));
}

void TestCalDavSource::aPendingFullListingIsNotFetched()
{
    m_server->fullListings = true;
    sync();
    const qsizetype fetches = countRequests("REPORT", "calendar-multiget");
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    QSignalSpy changed(m_source.get(), &CalendarSource::changed);

    sync();

    // The listing's unchanged pending item is neither downloaded nor announced.
    QCOMPARE(countRequests("REPORT", "calendar-multiget"), fetches);
    QCOMPARE(changed.size(), 0);
    QVERIFY(m_source->waitingChanges().isEmpty());
    QVERIFY(m_server->calendars[FakeCalDavServer::calendarPath("work")]
                .items.value("/dav/calendars/me/work/lunch.ics")
                .data.contains("T130000Z"));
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

void TestCalDavSource::aSyncTakesTheRoundAChangeAskedFor()
{
    sync();
    const Event lunch = week().first();
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    // A sync made at once sends the change, so the one the change asked for, half a second
    // later, would only repeat it; a slow round would see it start behind it, too.
    QSignalSpy synced(m_source.get(), &CalDavSource::synced);
    m_source->refresh();
    QVERIFY(synced.wait(5000));
    QTest::qWait(800);
    QCOMPARE(synced.size(), 1);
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
