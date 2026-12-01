#include "FakeHttpServer.h"

#include "callie/GoogleCalendarApi.h"
#include "callie/QuickAdd.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QTest>
#include <QTimeZone>
#include <QUrlQuery>

using namespace callie;

namespace {

QJsonObject json(const char *text)
{
    return QJsonDocument::fromJson(text).object();
}

} // namespace

class TestGoogleCalendarApi : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aLocalTimeGoesOutWithAZone();
    void ownResponseIsKept();
    void onScreenRemindersAreKept();
    void draftBecomesRequestBody();
    void insertPostsAndReturnsTheEvent();
    void patchAndDeleteTellGuests();
    void instancesAreAskedForAroundTheirStart();
    void init();

    void primaryCalendarIdSendsBearerToken();
    void errorCarriesStatusAndMessage();
    void calendarsFollowPages();
    void fullSyncSendsNoSyncToken();
    void incrementalSyncEncodesTokenAndCalendarId();
    void expiredSyncTokenIsReported();
    void missingSyncTokenFails();

    void timedEventKeepsOrganizerZone();
    void allDayEventHasDateOnly();
    void seriesAndExceptionAreParsed();
    void videoEntryPointWinsOverHangoutLink();
    void callLinkInNotesIsNoConference();

private:
    std::unique_ptr<FakeHttpServer> m_server;
    std::unique_ptr<QNetworkAccessManager> m_network;
    std::unique_ptr<GoogleCalendarApi> m_api;

    GoogleEventChanges fetchEvents(const QString &calendarId, const QString &syncToken,
                                   GoogleApiError *error = nullptr);
};

void TestGoogleCalendarApi::init()
{
    m_server = std::make_unique<FakeHttpServer>();
    m_network = std::make_unique<QNetworkAccessManager>();
    m_api = std::make_unique<GoogleCalendarApi>(m_network.get());
    m_api->setBaseUrl(m_server->url(QStringLiteral("/calendar/v3/")));
    m_api->setPeopleBaseUrl(m_server->url(QStringLiteral("/people/v1/")));
}

GoogleEventChanges TestGoogleCalendarApi::fetchEvents(const QString &calendarId,
                                                      const QString &syncToken,
                                                      GoogleApiError *error)
{
    GoogleEventChanges changes;
    bool done = false;
    m_api->fetchEvents(QStringLiteral("at-1"), calendarId, syncToken,
                       [&](const GoogleEventChanges &c, const GoogleApiError &e) {
                           changes = c;
                           if (error)
                               *error = e;
                           done = true;
                       });
    [&] { QTRY_VERIFY_WITH_TIMEOUT(done, 5000); }();
    return changes;
}

void TestGoogleCalendarApi::primaryCalendarIdSendsBearerToken()
{
    m_server->respond(200, R"({"id":"me@example.com"})");

    QString id;
    GoogleApiError error;
    bool done = false;
    m_api->fetchPrimaryCalendarId(QStringLiteral("at-1"),
                                  [&](const QString &i, const GoogleApiError &e) {
                                      id = i;
                                      error = e;
                                      done = true;
                                  });

    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QVERIFY(!error);
    QCOMPARE(id, QStringLiteral("me@example.com"));
    QCOMPARE(m_server->requests.first().target,
             QByteArray("/calendar/v3/users/me/calendarList/primary"));
    QCOMPARE(m_server->requests.first().headers.value("authorization"), QByteArray("Bearer at-1"));
}

void TestGoogleCalendarApi::errorCarriesStatusAndMessage()
{
    m_server->respond(401, R"({"error":{"code":401,"message":"Invalid Credentials"}})");
    // The log says which request failed and why, without its query.
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral(
                                        R"(^Google API request failed with status 401 for )"
                                        R"(/\S*calendarList - Invalid Credentials$)")));

    GoogleApiError error;
    bool done = false;
    m_api->fetchCalendars(QStringLiteral("expired"),
                          [&](const QList<GoogleCalendar> &, const GoogleApiError &e) {
                              error = e;
                              done = true;
                          });

    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QVERIFY(error.unauthorized());
    QCOMPARE(error.message, QStringLiteral("Invalid Credentials"));
}

void TestGoogleCalendarApi::calendarsFollowPages()
{
    m_server->enqueue(200, R"({"items":[{"id":"me@example.com","summary":"Me","primary":true,
                               "backgroundColor":"#9fe1e7","timeZone":"America/New_York",
                               "accessRole":"owner","selected":true,
                               "defaultReminders":[{"method":"popup","minutes":10},
                                                   {"method":"email","minutes":60}]}],
                               "nextPageToken":"p+2"})");
    m_server->enqueue(200, R"({"items":[{"id":"team@group.calendar.google.com",
                               "summary":"Team","summaryOverride":"Work",
                               "accessRole":"reader"}]})");

    QList<GoogleCalendar> calendars;
    GoogleApiError error;
    bool done = false;
    m_api->fetchCalendars(QStringLiteral("at-1"),
                          [&](const QList<GoogleCalendar> &c, const GoogleApiError &e) {
                              calendars = c;
                              error = e;
                              done = true;
                          });

    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QVERIFY(!error);
    QCOMPARE(m_server->requests.size(), 2);
    QCOMPARE(m_server->requests.at(1).target,
             QByteArray("/calendar/v3/users/me/calendarList?maxResults=250&pageToken=p%2B2"));
    QCOMPARE(calendars.size(), 2);
    QCOMPARE(calendars.at(0).id, QStringLiteral("me@example.com"));
    QVERIFY(calendars.at(0).primary);
    QVERIFY(calendars.at(0).selected);
    QCOMPARE(calendars.at(0).color, QStringLiteral("#9fe1e7"));
    QCOMPARE(calendars.at(0).timeZone, QStringLiteral("America/New_York"));
    QCOMPARE(calendars.at(1).summary, QStringLiteral("Work"));
    QCOMPARE(calendars.at(1).accessRole, QStringLiteral("reader"));
    QVERIFY(!calendars.at(1).primary);
    QCOMPARE(calendars.at(0).defaultReminders, QList<int>{10});
    QVERIFY(calendars.at(1).defaultReminders.isEmpty());
}

void TestGoogleCalendarApi::fullSyncSendsNoSyncToken()
{
    m_server->enqueue(200, R"({"items":[{"id":"a","status":"confirmed"}],"nextPageToken":"p2"})");
    m_server->enqueue(200, R"({"items":[{"id":"b","status":"confirmed"}],"nextSyncToken":"s1"})");

    GoogleApiError error;
    const GoogleEventChanges changes = fetchEvents(QStringLiteral("me@example.com"), {}, &error);

    QVERIFY(!error);
    QCOMPARE(changes.nextSyncToken, QStringLiteral("s1"));
    QCOMPARE(changes.events.size(), 2);
    QCOMPARE(changes.events.at(1).id, QStringLiteral("b"));
    QCOMPARE(m_server->requests.at(0).target,
             QByteArray("/calendar/v3/calendars/me%40example.com/events?maxResults=2500"));
    QCOMPARE(m_server->requests.at(1).target,
             QByteArray("/calendar/v3/calendars/me%40example.com/events?maxResults=2500"
                        "&pageToken=p2"));
}

void TestGoogleCalendarApi::incrementalSyncEncodesTokenAndCalendarId()
{
    m_server->respond(200, R"({"items":[{"id":"a","status":"cancelled"}],"nextSyncToken":"s2"})");

    const GoogleEventChanges changes = fetchEvents(
        QStringLiteral("en.usa#holiday@group.v.calendar.google.com"), QStringLiteral("s1+/="));

    QCOMPARE(m_server->requests.first().target,
             QByteArray("/calendar/v3/calendars/en.usa%23holiday%40group.v.calendar.google.com"
                        "/events?maxResults=2500&syncToken=s1%2B%2F%3D"));
    QCOMPARE(changes.events.size(), 1);
    QVERIFY(changes.events.first().isCancelled());
    QCOMPARE(changes.nextSyncToken, QStringLiteral("s2"));
}

void TestGoogleCalendarApi::expiredSyncTokenIsReported()
{
    m_server->respond(410, R"({"error":{"code":410,"message":"Sync token is no longer valid",
                               "errors":[{"reason":"fullSyncRequired"}]}})");

    GoogleApiError error;
    fetchEvents(QStringLiteral("me@example.com"), QStringLiteral("old"), &error);

    QVERIFY(error.syncTokenExpired());
    QCOMPARE(error.message, QStringLiteral("Sync token is no longer valid"));
}

void TestGoogleCalendarApi::missingSyncTokenFails()
{
    m_server->respond(200, R"({"items":[]})");

    GoogleApiError error;
    fetchEvents(QStringLiteral("me@example.com"), {}, &error);

    QVERIFY(error);
    QVERIFY(!error.syncTokenExpired());
}

void TestGoogleCalendarApi::timedEventKeepsOrganizerZone()
{
    const GoogleEvent event = parseGoogleEvent(json(R"({
        "id":"e1","status":"confirmed","summary":"Standup","location":"Room 2",
        "start":{"dateTime":"2026-10-05T09:30:00-04:00","timeZone":"America/New_York"},
        "end":{"dateTime":"2026-10-05T09:45:00-04:00","timeZone":"America/New_York"},
        "updated":"2026-10-01T12:00:00.000Z"})"));

    QCOMPARE(event.summary, QStringLiteral("Standup"));
    QCOMPARE(event.location, QStringLiteral("Room 2"));
    QVERIFY(!event.start.isAllDay());
    QCOMPARE(event.start.dateTime.timeZone(), QTimeZone("America/New_York"));
    QCOMPARE(event.start.dateTime.time(), QTime(9, 30));
    QCOMPARE(event.start.dateTime.toUTC(),
             QDateTime(QDate(2026, 10, 5), QTime(13, 30), QTimeZone::UTC));
    QCOMPARE(event.end.dateTime.time(), QTime(9, 45));
    QCOMPARE(event.updated, QDateTime(QDate(2026, 10, 1), QTime(12, 0), QTimeZone::UTC));

    // A time with only an offset keeps it, rather than taking the system's zone.
    const GoogleEvent offset = parseGoogleEvent(json(R"({
        "id":"e2","status":"confirmed","summary":"Call",
        "start":{"dateTime":"2026-10-05T09:30:00-04:00"},
        "end":{"dateTime":"2026-10-05T09:45:00-04:00"},
        "updated":"2026-10-01T12:00:00.000Z"})"));
    QVERIFY(offset.start.dateTime.timeSpec() != Qt::TimeZone);
    QCOMPARE(offset.start.dateTime.offsetFromUtc(), -4 * 3600);
    QCOMPARE(offset.start.dateTime.time(), QTime(9, 30));
    QCOMPARE(offset.start.dateTime.toUTC(),
             QDateTime(QDate(2026, 10, 5), QTime(13, 30), QTimeZone::UTC));
    QVERIFY(!event.isCancelled());
}

void TestGoogleCalendarApi::allDayEventHasDateOnly()
{
    const GoogleEvent event = parseGoogleEvent(json(R"({
        "id":"e2","start":{"date":"2026-10-12"},"end":{"date":"2026-10-13"}})"));

    QVERIFY(event.start.isAllDay());
    QCOMPARE(event.start.date, QDate(2026, 10, 12));
    QCOMPARE(event.end.date, QDate(2026, 10, 13));
    QVERIFY(!event.start.dateTime.isValid());
}

void TestGoogleCalendarApi::seriesAndExceptionAreParsed()
{
    const GoogleEvent series = parseGoogleEvent(json(R"({
        "id":"s1","start":{"dateTime":"2026-10-05T10:00:00Z","timeZone":"Europe/Berlin"},
        "recurrence":["RRULE:FREQ=WEEKLY;BYDAY=MO","EXDATE;TZID=Europe/Berlin:20261012T120000"]})"));
    QCOMPARE(series.recurrence,
             QStringList({QStringLiteral("RRULE:FREQ=WEEKLY;BYDAY=MO"),
                          QStringLiteral("EXDATE;TZID=Europe/Berlin:20261012T120000")}));
    QCOMPARE(series.start.dateTime.time(), QTime(12, 0));

    const GoogleEvent exception = parseGoogleEvent(json(R"({
        "id":"s1_20261019T100000Z","recurringEventId":"s1",
        "originalStartTime":{"dateTime":"2026-10-19T12:00:00+02:00","timeZone":"Europe/Berlin"},
        "start":{"dateTime":"2026-10-19T14:00:00+02:00","timeZone":"Europe/Berlin"}})"));
    QCOMPARE(exception.recurringEventId, QStringLiteral("s1"));
    QCOMPARE(exception.originalStart.dateTime.toUTC(),
             QDateTime(QDate(2026, 10, 19), QTime(10, 0), QTimeZone::UTC));
}

void TestGoogleCalendarApi::videoEntryPointWinsOverHangoutLink()
{
    const GoogleEvent event = parseGoogleEvent(json(R"({
        "id":"e3","hangoutLink":"https://meet.google.com/aaa-bbbb-ccc",
        "conferenceData":{"entryPoints":[
            {"entryPointType":"phone","uri":"tel:+1-555-0100"},
            {"entryPointType":"video","uri":"https://example.zoom.us/j/123"}]}})"));
    QCOMPARE(event.conferenceUrl, QUrl(QStringLiteral("https://example.zoom.us/j/123")));

    const GoogleEvent meetOnly = parseGoogleEvent(
        json(R"({"id":"e4","hangoutLink":"https://meet.google.com/aaa-bbbb-ccc"})"));
    QCOMPARE(meetOnly.conferenceUrl, QUrl(QStringLiteral("https://meet.google.com/aaa-bbbb-ccc")));
}

void TestGoogleCalendarApi::callLinkInNotesIsNoConference()
{
    // Join finds it there; the event still has no video call of Google's own.
    const GoogleEvent inNotes = parseGoogleEvent(json(R"({"id":"n1",
        "description":"Join: https://example.zoom.us/j/987"})"));
    QVERIFY(inNotes.conferenceUrl.isEmpty());
}

void TestGoogleCalendarApi::ownResponseIsKept()
{
    const GoogleEvent event = parseGoogleEvent(json(R"({"id":"e5","attendees":[
        {"email":"boss@example.com","organizer":true,"responseStatus":"accepted"},
        {"email":"me@example.com","self":true,"responseStatus":"declined"}]})"));
    QCOMPARE(event.responseStatus, QStringLiteral("declined"));

    QVERIFY(parseGoogleEvent(json(R"({"id":"e6"})")).responseStatus.isEmpty());
}

void TestGoogleCalendarApi::onScreenRemindersAreKept()
{
    const GoogleEvent own = parseGoogleEvent(json(R"({"id":"e7","reminders":{"useDefault":false,
        "overrides":[{"method":"email","minutes":1440},{"method":"popup","minutes":30},
                     {"method":"popup","minutes":5}]}})"));
    QVERIFY(!own.remindersUseDefault);
    QCOMPARE(own.reminders, (QList<int>{30, 5}));

    const GoogleEvent byDefault =
        parseGoogleEvent(json(R"({"id":"e8","reminders":{"useDefault":true}})"));
    QVERIFY(byDefault.remindersUseDefault);
    QVERIFY(byDefault.reminders.isEmpty());

    QVERIFY(parseGoogleEvent(json(R"({"id":"e9"})")).remindersUseDefault);
}

void TestGoogleCalendarApi::draftBecomesRequestBody()
{
    const QTimeZone berlin("Europe/Berlin");
    EventDraft timed;
    timed.summary = QStringLiteral("Lunch");
    timed.location = QStringLiteral("Cafe Sol");
    timed.description = QStringLiteral("Bring the menu");
    timed.start = QDateTime(QDate(2026, 10, 8), QTime(12, 0), berlin);
    timed.end = timed.start.addSecs(3600);
    const QJsonObject json = googleEventJson(timed);
    QCOMPARE(json[u"summary"].toString(), QStringLiteral("Lunch"));
    QCOMPARE(json[u"location"].toString(), QStringLiteral("Cafe Sol"));
    QCOMPARE(json[u"description"].toString(), QStringLiteral("Bring the menu"));
    QCOMPARE(json[u"start"][u"dateTime"].toString(), QStringLiteral("2026-10-08T12:00:00+02:00"));
    QCOMPARE(json[u"start"][u"timeZone"].toString(), QStringLiteral("Europe/Berlin"));
    QCOMPARE(json[u"end"][u"dateTime"].toString(), QStringLiteral("2026-10-08T13:00:00+02:00"));

    EventDraft allDay;
    allDay.summary = QStringLiteral("Holiday");
    allDay.allDay = true;
    allDay.start = QDateTime(QDate(2026, 10, 20), QTime(0, 0), berlin);
    allDay.end = allDay.start.addDays(1);
    const QJsonObject day = googleEventJson(allDay);
    QCOMPARE(day[u"start"][u"date"].toString(), QStringLiteral("2026-10-20"));
    QCOMPARE(day[u"end"][u"date"].toString(), QStringLiteral("2026-10-21"));
    QVERIFY(!day.contains(u"location"));
    QVERIFY(!day.contains(u"description"));
}

void TestGoogleCalendarApi::insertPostsAndReturnsTheEvent()
{
    m_server->respond(200, R"({"id":"new1","status":"confirmed","summary":"Lunch",
        "start":{"dateTime":"2026-10-08T12:00:00+02:00"},
        "end":{"dateTime":"2026-10-08T13:00:00+02:00"}})");

    GoogleEvent created;
    GoogleApiError error;
    bool done = false;
    m_api->insertEvent(QStringLiteral("at-1"), QStringLiteral("team@group.calendar.google.com"),
                       QJsonObject{{QStringLiteral("summary"), QStringLiteral("Lunch")}},
                       [&](const GoogleEvent &event, const GoogleApiError &e) {
                           created = event;
                           error = e;
                           done = true;
                       });
    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);

    QVERIFY(!error);
    QCOMPARE(created.id, QStringLiteral("new1"));
    const FakeHttpServer::Request &request = m_server->requests.last();
    QCOMPARE(request.method, QByteArray("POST"));
    QVERIFY(request.target.contains("calendars/team%40group.calendar.google.com/events"));
    QCOMPARE(request.headers.value("authorization"), QByteArray("Bearer at-1"));
    QVERIFY(request.body.contains("\"summary\":\"Lunch\""));
    // Nobody to tell, so no invitations.
    QVERIFY(!request.target.contains("sendUpdates"));

    // With guests, they are invited; a video call is asked for when wanted.
    done = false;
    m_server->respond(200, R"({"id":"new2","status":"confirmed"})");
    m_api->insertEvent(
        QStringLiteral("at-1"), QStringLiteral("team"),
        QJsonObject{
            {QStringLiteral("attendees"),
             QJsonArray{QJsonObject{{QStringLiteral("email"), QStringLiteral("a@x.com")}}}}},
        [&](const GoogleEvent &, const GoogleApiError &) { done = true; }, true);
    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QVERIFY(m_server->requests.last().target.contains("sendUpdates=all"));
    QVERIFY(m_server->requests.last().target.contains("conferenceDataVersion=1"));
}

void TestGoogleCalendarApi::instancesAreAskedForAroundTheirStart()
{
    m_server->respond(200, R"({"items":[{"id":"ev_20261009T100000Z","recurringEventId":"ev",
        "status":"cancelled","originalStartTime":{"dateTime":"2026-10-09T10:00:00Z"}}]})");
    QList<GoogleEvent> found;
    bool done = false;
    const QDateTime at(QDate(2026, 10, 9), QTime(10, 0), QTimeZone::UTC);
    m_api->fetchInstances(QStringLiteral("at-1"), QStringLiteral("team"), QStringLiteral("ev"),
                          at.addDays(-1), at.addDays(1),
                          [&](const QList<GoogleEvent> &instances, const GoogleApiError &) {
                              found = instances;
                              done = true;
                          });
    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QCOMPARE(found.size(), 1);
    QVERIFY(found.first().isCancelled());
    const QUrl url(QString::fromUtf8(m_server->requests.last().target));
    QVERIFY(url.path().endsWith(u"calendars/team/events/ev/instances"));
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("timeMin"), QUrl::FullyDecoded),
             QStringLiteral("2026-10-08T10:00:00Z"));
    QCOMPARE(query.queryItemValue(QStringLiteral("timeMax"), QUrl::FullyDecoded),
             QStringLiteral("2026-10-10T10:00:00Z"));
    // Canceled ones too, so one already gone is told apart from one not there.
    QCOMPARE(query.queryItemValue(QStringLiteral("showDeleted")), QStringLiteral("true"));
}

void TestGoogleCalendarApi::patchAndDeleteTellGuests()
{
    m_server->respond(200, R"({"id":"ev_20261009T100000Z","recurringEventId":"ev",
        "status":"confirmed","start":{"dateTime":"2026-10-09T10:00:00Z"}})");
    GoogleEvent patched;
    bool done = false;
    m_api->patchEvent(QStringLiteral("at-1"), QStringLiteral("team"),
                      QStringLiteral("ev_20261009T100000Z"),
                      QJsonObject{{QStringLiteral("attendees"), QJsonArray()}},
                      [&](const GoogleEvent &event, const GoogleApiError &) {
                          patched = event;
                          done = true;
                      });
    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QCOMPARE(patched.recurringEventId, QStringLiteral("ev"));
    QCOMPARE(m_server->requests.last().method, QByteArray("PATCH"));
    QVERIFY(m_server->requests.last().target.endsWith(
        "calendars/team/events/ev_20261009T100000Z?sendUpdates=all"));

    // Deleting something already gone counts as done.
    m_server->respond(410, R"({"error":{"message":"Resource has been deleted"}})");
    GoogleApiError error{1, QStringLiteral("unset")};
    done = false;
    m_api->deleteEvent(QStringLiteral("at-1"), QStringLiteral("team"), QStringLiteral("ev"),
                       [&](const GoogleApiError &e) {
                           error = e;
                           done = true;
                       });
    QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
    QVERIFY(!error);
    QCOMPARE(m_server->requests.last().method, QByteArray("DELETE"));
}

void TestGoogleCalendarApi::aLocalTimeGoesOutWithAZone()
{
    // A time picked in QML is a local time, which Google rejects without a zone.
    EventDraft copy;
    copy.summary = QStringLiteral("Copy");
    copy.start = QDateTime(QDate(2026, 10, 22), QTime(13, 0));
    copy.end = copy.start.addSecs(4 * 3600);
    QCOMPARE(copy.start.timeSpec(), Qt::LocalTime);
    const QJsonObject json = googleEventJson(copy);
    const QString zone = QString::fromUtf8(QTimeZone::systemTimeZone().id());
    QCOMPARE(json[u"start"][u"timeZone"].toString(), zone);
    QCOMPARE(json[u"end"][u"timeZone"].toString(), zone);
    QCOMPARE(json[u"start"][u"dateTime"].toString(),
             copy.start.toTimeZone(QTimeZone::systemTimeZone()).toString(Qt::ISODate));
    // UTC says so too.
    QCOMPARE(googleTime(copy.start.toUTC())[u"timeZone"].toString(), QStringLiteral("UTC"));
}

QTEST_GUILESS_MAIN(TestGoogleCalendarApi)
#include "tst_googlecalendarapi.moc"
