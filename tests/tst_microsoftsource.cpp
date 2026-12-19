#include "FakeGraphServer.h"
#include "FakeTokenStore.h"

#include "callie/MicrosoftSource.h"
#include "callie/MicrosoftTokenProvider.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace callie;
using namespace Qt::StringLiterals;

class TestMicrosoftSource : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void firstSyncBringsCalendarsDown();
    void changesGoUpAndComeDown();
    void occurrencesAreChangedOnTheirOwn();
    void answersGoAsAnswers();
    void teamsLinksAreAskedFor();
    void changesWaitWhileOutlookIsDown();
    void aChangeOutlookTurnsDownGoesBack();
    void removingAnAccountForgetsItsCopies();
    void theAccountIsKnownApartFromGoogle();
    void forgettingDuringASyncLeavesNothingBehind();
    void occurrencesAreFoundInTheirSeriesZone();
    void eventsKeptBeforeRemindersAreReadAgain();
    void aQuietRoundChangesNothing();

private:
    void sync();
    [[nodiscard]] QList<Event> week() const;
    [[nodiscard]] Event find(const QString &summary, int day = 0) const;
    [[nodiscard]] bool called(const QByteArray &method, const QString &path) const;

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FakeGraphServer> m_graph;
    std::unique_ptr<FakeHttpServer> m_tokenServer;
    std::unique_ptr<QNetworkAccessManager> m_network;
    std::unique_ptr<FakeTokenStore> m_store;
    std::unique_ptr<MicrosoftTokenProvider> m_tokens;
    std::unique_ptr<GraphApi> m_api;
    std::unique_ptr<MicrosoftSource> m_source;
    QString m_lunch;
    QString m_standup;
    QString m_review;
};

namespace {

const QString kMe = u"me@contoso.com"_s;
const QDateTime kMonday(QDate(2026, 10, 5), QTime(0, 0), QTimeZone::UTC);

QJsonObject at(const char *dateTime)
{
    return {{u"dateTime"_s, QString::fromLatin1(dateTime) + u".0000000"_s},
            {u"timeZone"_s, u"UTC"_s}};
}

QString outcome(const std::function<void(CalendarSource::Created)> &call)
{
    QString error = u"no answer"_s;
    call([&error](const Outcome &result) { error = result.error; });
    return error;
}

} // namespace

void TestMicrosoftSource::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_graph = std::make_unique<FakeGraphServer>();
    m_graph->addCalendar(u"cal1"_s, {u"Work"_s});
    m_lunch = m_graph->add(u"cal1"_s, {{u"subject"_s, u"Lunch"_s},
                                       {u"start"_s, at("2026-10-06T12:00:00")},
                                       {u"end"_s, at("2026-10-06T13:00:00")}});
    m_standup = m_graph->add(
        u"cal1"_s,
        {{u"subject"_s, u"Standup"_s},
         {u"start"_s, at("2026-10-05T07:00:00")},
         {u"end"_s, at("2026-10-05T07:15:00")},
         {u"originalStartTimeZone"_s, u"UTC"_s},
         {u"recurrence"_s,
          QJsonObject{{u"pattern"_s, QJsonObject{{u"type"_s, u"daily"_s}, {u"interval"_s, 1}}},
                      {u"range"_s, QJsonObject{{u"type"_s, u"numbered"_s},
                                               {u"numberOfOccurrences"_s, 5},
                                               {u"startDate"_s, u"2026-10-05"_s}}}}}});
    m_review = m_graph->add(
        u"cal1"_s,
        {{u"subject"_s, u"Review"_s},
         {u"start"_s, at("2026-10-08T15:00:00")},
         {u"end"_s, at("2026-10-08T16:00:00")},
         {u"isOrganizer"_s, false},
         {u"organizer"_s,
          QJsonObject{{u"emailAddress"_s, QJsonObject{{u"address"_s, u"sam@contoso.com"_s}}}}},
         {u"attendees"_s, QJsonArray{QJsonObject{
                              {u"emailAddress"_s, QJsonObject{{u"address"_s, kMe}}},
                              {u"status"_s, QJsonObject{{u"response"_s, u"notResponded"_s}}}}}}});
    m_graph->people = {
        QJsonObject{{u"displayName"_s, u"Alex"_s},
                    {u"scoredEmailAddresses"_s,
                     QJsonArray{QJsonObject{{u"address"_s, u"alex@contoso.com"_s}}}}}};
    m_tokenServer = std::make_unique<FakeHttpServer>();
    m_tokenServer->respond(200, R"({"access_token":"at","refresh_token":"rt","expires_in":3600})");
    m_network = std::make_unique<QNetworkAccessManager>();
    m_store = std::make_unique<FakeTokenStore>();
    m_store->secrets.insert(kMe, u"rt"_s);
    m_tokens = std::make_unique<MicrosoftTokenProvider>(MicrosoftClientConfig{u"app"_s}, *m_store);
    m_tokens->setTokenUrl(m_tokenServer->url(u"/token"_s));
    m_api = std::make_unique<GraphApi>(m_network.get());
    m_api->setBaseUrl(m_graph->url());
    m_source = std::make_unique<MicrosoftSource>(m_dir->path(), m_api.get(), m_tokens.get());
    m_source->setAccounts({kMe});
}

void TestMicrosoftSource::sync()
{
    QSignalSpy synced(m_source.get(), &MicrosoftSource::synced);
    m_source->refresh();
    QVERIFY(synced.wait(5000));
}

QList<Event> TestMicrosoftSource::week() const
{
    return m_source->eventsBetween(kMonday, kMonday.addDays(7), QTimeZone::UTC);
}

Event TestMicrosoftSource::find(const QString &summary, int day) const
{
    for (const Event &event : week()) {
        if (event.summary == summary && (day == 0 || event.start.date().day() == day))
            return event;
    }
    return {};
}

bool TestMicrosoftSource::called(const QByteArray &method, const QString &path) const
{
    return std::ranges::any_of(m_graph->calls, [&](const FakeGraphServer::Call &call) {
        return call.method == method && call.path == path;
    });
}

void TestMicrosoftSource::firstSyncBringsCalendarsDown()
{
    QSignalSpy contacts(m_source.get(), &MicrosoftSource::contactsFound);
    // A changed and a canceled occurrence, made elsewhere.
    FakeGraphServer::Item &standup = m_graph->items[m_standup];
    QJsonObject later = standup.event;
    later.insert(u"start"_s, at("2026-10-07T09:00:00"));
    later.insert(u"end"_s, at("2026-10-07T09:15:00"));
    later.insert(u"originalStart"_s, u"2026-10-07T07:00:00Z"_s);
    standup.exceptions.insert(u"2026-10-07T07:00:00Z"_s, later);
    standup.cancelled << u"2026-10-08"_s;
    // Outlook on the web's page for it, which the event card opens.
    const QUrl lunchPage(u"https://outlook.office365.com/owa/?itemid=lunch"_s);
    m_graph->items[m_lunch].event.insert(u"webLink"_s, lunchPage.toString());

    sync();
    QVERIFY2(m_source->lastError().isEmpty(), qPrintable(m_source->lastError()));
    const QList<CalendarInfo> calendars = m_source->calendars();
    QCOMPARE(calendars.size(), 1);
    QCOMPARE(calendars.first().displayName, u"Work"_s);
    QCOMPARE(calendars.first().account, MicrosoftSource::keyFor(kMe));
    QCOMPARE(calendars.first().color, QColor(u"#E86AA6"_s));
    QVERIFY(calendars.first().videoCalls);
    QCOMPARE(calendars.first().videoCallService, u"teams"_s);
    QVERIFY(calendars.first().invites);

    QVERIFY(!find(u"Lunch"_s).uid.isEmpty());
    QCOMPARE(find(u"Lunch"_s).webUrl, lunchPage);
    int standups = 0;
    for (const Event &event : week())
        standups += event.summary == u"Standup";
    QCOMPARE(standups, 4);
    QCOMPARE(find(u"Standup"_s, 7).start.time(), QTime(9, 0));
    QCOMPARE(find(u"Review"_s).responseStatus, u"needsAction"_s);
    QTRY_COMPARE(contacts.size(), 1);
    QCOMPARE(contacts.first().at(1).value<QList<Contact>>().first().email, u"alex@contoso.com"_s);
}

void TestMicrosoftSource::changesGoUpAndComeDown()
{
    sync();
    const QString work = m_source->calendars().first().id;

    // Made here, it lands in Outlook.
    EventDraft draft;
    draft.calendarId = work;
    draft.summary = u"Planning"_s;
    draft.start = kMonday.addDays(2).addSecs(10 * 3600);
    draft.end = draft.start.addSecs(3600);
    QVERIFY(outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());
    sync();
    QVERIFY(m_source->waitingChanges().isEmpty());
    QVERIFY(std::ranges::any_of(m_graph->items, [](const FakeGraphServer::Item &item) {
        return item.event[u"subject"].toString() == u"Planning";
    }));

    // Moved here, Outlook's copy moves; deleted here, it goes.
    const Event lunch = find(u"Lunch"_s);
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    sync();
    QVERIFY(called("PATCH", u"me/events/"_s + m_lunch));
    QCOMPARE(m_graph->items[m_lunch].event[u"start"][u"dateTime"].toString(),
             u"2026-10-06T13:00:00"_s);
    QCOMPARE(find(u"Lunch"_s).start.time(), QTime(13, 0));
    QVERIFY(outcome([&](auto done) {
                m_source->deleteEvent(find(u"Lunch"_s), false, done);
            }).isEmpty());
    sync();
    QVERIFY(!m_graph->items.contains(m_lunch));
    QVERIFY(find(u"Lunch"_s).uid.isEmpty());

    // Changed elsewhere, it comes down.
    m_graph->change(m_review, {{u"subject"_s, u"Design review"_s}});
    sync();
    QVERIFY(!find(u"Design review"_s).uid.isEmpty());
}

void TestMicrosoftSource::occurrencesAreChangedOnTheirOwn()
{
    sync();
    const Event friday = find(u"Standup"_s, 9);
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(friday, friday.start.addSecs(3600), friday.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    sync();
    QVERIFY(called("PATCH", u"me/events/"_s + m_standup + u"_20261009T070000"_s));
    QVERIFY(m_graph->items[m_standup].exceptions.contains(u"2026-10-09T07:00:00Z"_s));
    // The series itself is left alone.
    QVERIFY(!called("PATCH", u"me/events/"_s + m_standup));

    const Event tuesday = find(u"Standup"_s, 6);
    QVERIFY(outcome([&](auto done) { m_source->deleteEvent(tuesday, false, done); }).isEmpty());
    sync();
    QVERIFY(called("DELETE", u"me/events/"_s + m_standup + u"_20261006T070000"_s));
    QVERIFY(m_graph->items[m_standup].cancelled.contains(u"2026-10-06"_s));
    QVERIFY(find(u"Standup"_s, 6).uid.isEmpty());
    QCOMPARE(find(u"Standup"_s, 9).start.time(), QTime(8, 0));

    // Outlook busy finding an occurrence: the change waits, as made.
    m_graph->instancesDown = 503;
    const Event thursday = find(u"Standup"_s, 8);
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(thursday, thursday.start.addSecs(1800),
                                    thursday.end.addSecs(1800), false, done);
            }).isEmpty());
    sync();
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QCOMPARE(find(u"Standup"_s, 8).start.time(), QTime(7, 30));
    m_graph->instancesDown = 0;
    sync();
    QVERIFY(m_source->waitingChanges().isEmpty());
    QVERIFY(m_graph->items[m_standup].exceptions.contains(u"2026-10-08T07:00:00Z"_s));
}

void TestMicrosoftSource::answersGoAsAnswers()
{
    sync();
    QVERIFY(outcome([&](auto done) {
                m_source->respond(find(u"Review"_s), u"accepted"_s, false, done);
            }).isEmpty());
    sync();
    QVERIFY(called("POST", u"me/events/"_s + m_review + u"/accept"_s));
    // An invitation is the organizer's to change, so nothing else goes.
    QVERIFY(!called("PATCH", u"me/events/"_s + m_review));
    QVERIFY(m_source->waitingChanges().isEmpty());
}

void TestMicrosoftSource::teamsLinksAreAskedFor()
{
    sync();
    EventEdit call;
    call.videoCall = true;
    QVERIFY(outcome([&](auto done) {
                m_source->updateEvent(find(u"Lunch"_s), call, EditScope::ThisEvent, done);
            }).isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());
    sync();
    const auto patch = std::ranges::find_if(m_graph->calls, [this](const auto &c) {
        return c.method == "PATCH" && c.path == u"me/events/"_s + m_lunch;
    });
    QVERIFY(patch != m_graph->calls.cend());
    QCOMPARE(patch->body[u"onlineMeetingProvider"].toString(), u"teamsForBusiness"_s);
    QVERIFY(find(u"Lunch"_s).conferenceUrl.isValid());
    QVERIFY(m_source->waitingChanges().isEmpty());

    // Once there, Outlook keeps it.
    call.videoCall = false;
    QVERIFY(!outcome([&](auto done) {
                 m_source->updateEvent(find(u"Lunch"_s), call, EditScope::ThisEvent, done);
             }).isEmpty());
}

void TestMicrosoftSource::changesWaitWhileOutlookIsDown()
{
    sync();
    m_graph->down = 503;
    const Event lunch = find(u"Lunch"_s);
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    sync();
    QVERIFY(!m_source->lastError().isEmpty());
    QVERIFY(!m_source->waitingChanges().isEmpty());
    QCOMPARE(find(u"Lunch"_s).start.time(), QTime(13, 0));

    m_graph->down = 0;
    sync();
    QVERIFY2(m_source->lastError().isEmpty(), qPrintable(m_source->lastError()));
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(m_graph->items[m_lunch].event[u"start"][u"dateTime"].toString(),
             u"2026-10-06T13:00:00"_s);
}

void TestMicrosoftSource::aChangeOutlookTurnsDownGoesBack()
{
    sync();
    m_graph->refuseChanges = 403;
    QSignalSpy refused(m_source.get(), &CalendarSource::errorOccurred);
    // The log says which request was turned down and why.
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(uR"(^Graph request failed with status 403 for /\S+ )"
                                            uR"(- Access is denied\.$)"_s));
    const Event lunch = find(u"Lunch"_s);
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(lunch, lunch.start.addSecs(3600), lunch.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    sync();
    // Outlook's version stands, and the user hears why.
    QCOMPARE(refused.size(), 1);
    QVERIFY(refused.first().first().toString().contains(u"denied"_s));
    QCOMPARE(find(u"Lunch"_s).start.time(), QTime(12, 0));
    QVERIFY(m_source->waitingChanges().isEmpty());

    // Moved again while the first move is turned down: the newer move stays
    // and goes next, and Outlook takes that one.
    m_graph->whileChanging = [this] {
        m_graph->refuseChanges = 0;
        const Event now = find(u"Lunch"_s);
        QVERIFY(outcome([&](auto done) {
                    m_source->moveEvent(now, now.start.addSecs(1800), now.end.addSecs(1800), false,
                                        done);
                }).isEmpty());
    };
    const Event again = find(u"Lunch"_s);
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(again, again.start.addSecs(3600), again.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    sync();
    QCOMPARE(find(u"Lunch"_s).start.time(), QTime(13, 30));
    QVERIFY(m_source->waitingChanges().isEmpty());
    QCOMPARE(m_graph->items[m_lunch].event[u"start"][u"dateTime"].toString(),
             u"2026-10-06T13:30:00"_s);

    // A new event Outlook turns down does not stay here.
    m_graph->refuseChanges = 403;
    EventDraft draft;
    draft.calendarId = m_source->calendars().first().id;
    draft.summary = u"Planning"_s;
    draft.start = kMonday.addDays(2).addSecs(10 * 3600);
    draft.end = draft.start.addSecs(3600);
    QVERIFY(outcome([&](auto done) { m_source->createEvent(draft, done); }).isEmpty());
    sync();
    QVERIFY(find(u"Planning"_s).uid.isEmpty());
    QVERIFY(m_source->waitingChanges().isEmpty());
}

void TestMicrosoftSource::removingAnAccountForgetsItsCopies()
{
    sync();
    QString error;
    QVERIFY(m_source->forget(kMe, &error));
    QVERIFY(m_source->calendars().isEmpty());
    QVERIFY(QDir(m_dir->path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
}

void TestMicrosoftSource::forgettingDuringASyncLeavesNothingBehind()
{
    sync();
    // Removed while Outlook is listing the calendar's events.
    m_graph->change(m_lunch, {{u"subject"_s, u"Lunch, later"_s}});
    m_graph->whileListing = [this] {
        QString error;
        QVERIFY(m_source->forget(kMe, &error));
    };
    m_source->refresh();
    QTRY_VERIFY(!m_source->syncing());
    QTest::qWait(200);
    // What the list brings goes nowhere.
    QVERIFY(QDir(m_dir->path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    QVERIFY(m_source->calendars().isEmpty());
}

void TestMicrosoftSource::occurrencesAreFoundInTheirSeriesZone()
{
    // 9:00 in New York each day, and a run of all-day days.
    const QString nine = m_graph->add(
        u"cal1"_s,
        {{u"subject"_s, u"Nine"_s},
         {u"start"_s, at("2026-10-05T13:00:00")},
         {u"end"_s, at("2026-10-05T13:30:00")},
         {u"originalStartTimeZone"_s, u"Eastern Standard Time"_s},
         {u"recurrence"_s,
          QJsonObject{
              {u"pattern"_s, QJsonObject{{u"type"_s, u"daily"_s}, {u"interval"_s, 1}}},
              {u"range"_s, QJsonObject{{u"type"_s, u"numbered"_s},
                                       {u"numberOfOccurrences"_s, 3},
                                       {u"startDate"_s, u"2026-10-05"_s},
                                       {u"recurrenceTimeZone"_s, u"Eastern Standard Time"_s}}}}}});
    const QString away = m_graph->add(
        u"cal1"_s,
        {{u"subject"_s, u"Away"_s},
         {u"isAllDay"_s, true},
         {u"originalStartTimeZone"_s, u"Eastern Standard Time"_s},
         {u"start"_s, at("2026-10-07T00:00:00")},
         {u"end"_s, at("2026-10-08T00:00:00")},
         {u"recurrence"_s,
          QJsonObject{{u"pattern"_s, QJsonObject{{u"type"_s, u"daily"_s}, {u"interval"_s, 1}}},
                      {u"range"_s, QJsonObject{{u"type"_s, u"numbered"_s},
                                               {u"numberOfOccurrences"_s, 3},
                                               {u"startDate"_s, u"2026-10-07"_s}}}}}});
    sync();
    Event tuesday;
    for (const Event &event : week()) {
        if (event.summary == u"Nine" && event.start.toUTC().date() == QDate(2026, 10, 6))
            tuesday = event;
    }
    QVERIFY(!tuesday.uid.isEmpty());
    QVERIFY(outcome([&](auto done) {
                m_source->moveEvent(tuesday, tuesday.start.addSecs(3600), tuesday.end.addSecs(3600),
                                    false, done);
            }).isEmpty());
    sync();
    QVERIFY(called("PATCH", u"me/events/"_s + nine + u"_20261006T130000"_s));

    // The middle day off, found by its date.
    Event middle;
    for (const Event &event : week()) {
        if (event.summary == u"Away" && event.start.date() == QDate(2026, 10, 8))
            middle = event;
    }
    QVERIFY(!middle.uid.isEmpty());
    QVERIFY(outcome([&](auto done) { m_source->deleteEvent(middle, false, done); }).isEmpty());
    sync();
    QVERIFY(called("DELETE", u"me/events/"_s + away + u"_20261008T000000"_s));
    QVERIFY(m_graph->items[away].cancelled.contains(u"2026-10-08"_s));
    QVERIFY(m_source->waitingChanges().isEmpty());
}

void TestMicrosoftSource::eventsKeptBeforeRemindersAreReadAgain()
{
    sync();
    // A Callie that did not ask for reminders kept Lunch without one, and Outlook's copy is the
    // same since, so its changeKey still matches.
    m_graph->items[m_lunch].event.insert(u"isReminderOn"_s, true);
    m_graph->items[m_lunch].event.insert(u"reminderMinutesBeforeStart"_s, 15);
    QDirIterator states(m_dir->path(), {u".callie-graph.json"_s}, QDir::Files | QDir::Hidden,
                        QDirIterator::Subdirectories);
    QVERIFY(states.hasNext());
    QFile file(states.next());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QJsonObject state = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    state.remove(u"fields"_s);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QJsonDocument(state).toJson());
    file.close();

    sync();
    QCOMPARE(find(u"Lunch"_s).reminders, QList<int>{15});
}

void TestMicrosoftSource::theAccountIsKnownApartFromGoogle()
{
    m_graph->photo = "jpeg bytes";
    const QString photos = m_dir->filePath(u"photos"_s);
    m_source->setPhotoFolder(photos);
    QSignalSpy photo(m_source.get(), &MicrosoftSource::photoFound);
    sync();
    // Its calendars and its report say which account they are, apart from a
    // Google one with the same address.
    QCOMPARE(m_source->calendars().first().account, u"microsoft:"_s + kMe);
    QCOMPARE(m_source->syncReport().first().toMap().value(u"provider"_s).toString(),
             u"microsoft"_s);
    QTRY_COMPARE(photo.size(), 1);
    QCOMPARE(photo.first().first().toString(), kMe);
    QFile saved(photo.first().at(1).toUrl().toLocalFile());
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), "jpeg bytes");
    // Read once a run.
    sync();
    QCOMPARE(photo.size(), 1);
}

void TestMicrosoftSource::aQuietRoundChangesNothing()
{
    sync();
    QVERIFY(!week().isEmpty());

    // Nothing changed on Outlook: no copy in the watched folder is touched.
    const QDir work(m_dir->filePath(u"me@contoso.com/work"_s));
    QHash<QString, QDateTime> before;
    QDirIterator files(work.path(), QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot,
                       QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        before.insert(path, QFileInfo(path).lastModified());
    }
    QVERIFY(!before.isEmpty());
    QTest::qWait(400);
    QSignalSpy changed(m_source.get(), &CalendarSource::changed);

    sync();

    QTest::qWait(400);
    QCOMPARE(changed.size(), 0);
    for (auto it = before.cbegin(); it != before.cend(); ++it)
        QCOMPARE(QFileInfo(it.key()).lastModified(), it.value());
    qsizetype listings = 0;
    for (const FakeGraphServer::Call &call : std::as_const(m_graph->calls)) {
        if (call.method == "GET" && call.path == u"me/calendars/cal1/events")
            ++listings;
    }
    QCOMPARE(listings, 2);
}

QTEST_GUILESS_MAIN(TestMicrosoftSource)
#include "tst_microsoftsource.moc"
