#include "EventActions.h"

#include "EventModelForeign.h"
#include "FakeHttpServer.h"
#include "FakeTokenStore.h"
#include "callie/SampleSource.h"
#include "callie/Settings.h"
#include "callie/Zoom.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

using namespace callie;
using namespace Qt::StringLiterals;

namespace {

/// A sample event that is an invitation, as EventModel would hand it over.
QVariantMap invitation(SampleSource &source)
{
    const QDateTime from = QDateTime::currentDateTime();
    for (const Event &e :
         source.eventsBetween(from, from.addDays(7), QTimeZone::systemTimeZone())) {
        if (e.canRespond)
            return {{u"calendarId"_s, e.calendarId}, {u"eventId"_s, e.eventId},
                    {u"seriesId"_s, e.seriesId},     {u"summary"_s, e.summary},
                    {u"start"_s, e.start},           {u"end"_s, e.end},
                    {u"attendees"_s, e.attendees}};
    }
    return {};
}

QString answerOf(SampleSource &source, const QString &eventId)
{
    const QDateTime from = QDateTime::currentDateTime().addDays(-1);
    for (const Event &e :
         source.eventsBetween(from, from.addDays(9), QTimeZone::systemTimeZone())) {
        if (e.eventId == eventId)
            return e.responseStatus;
    }
    return u"(gone)"_s;
}

/// Refuses every change, as a calendar Google will not let us edit would.
class RefusingSource : public SampleSource
{
public:
    void respond(const Event &, const QString &, bool, Created done) override
    {
        done(u"Google could not save the answer: Forbidden"_s);
    }
    void deleteEvent(const Event &, bool, Created done) override
    {
        done(u"Google could not delete the event: Forbidden"_s);
    }
    QList<CalendarInfo> calendars() const override
    {
        QList<CalendarInfo> list = SampleSource::calendars();
        for (CalendarInfo &c : list)
            c.writable = c.writable && !m_readOnly;
        return list;
    }
    void setReadOnly() { m_readOnly = true; }

private:
    bool m_readOnly = false;
};

/// A CalDAV account whose server never said the user's address.
class NoAddressSource : public SampleSource
{
public:
    QList<CalendarInfo> calendars() const override
    {
        CalendarInfo calendar;
        calendar.id = u"caldav:me/work"_s;
        calendar.displayName = u"Work"_s;
        calendar.writable = true;
        calendar.account = u"me"_s;
        return {calendar};
    }
};

} // namespace

class TestEventActions : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void webPagesOpenOnlyOverHttps();
    void answerReachesTheSource();
    void callsOnlyWhereTheCalendarHasThem();
    void removeTakesItAway();
    void moveGivesNewTimes();
    void changesBecomeAnEdit();
    void allDayKeepsItsDays();
    void editorTimesFollowTheZone();
    void copiesKeepTheirLengthAndDays();
    void duplicateLandsInAWritableCalendar();
    void editsReachTheWholeSeries();
    void mailGoesToTheOtherGuests();
    void zoomMeetingsGoInWhere();
    void failureIsReportedForItsEvent();

private:
    QTemporaryDir m_dir;
    std::unique_ptr<Settings> m_settings;
};

void TestEventActions::answerReachesTheSource()
{
    SampleSource source;
    EventActions actions;
    actions.setProperty("source", QVariant::fromValue(&source));
    const QVariantMap event = invitation(source);
    QVERIFY(!event.isEmpty());
    QSignalSpy responded(&actions, &EventActions::responded);

    actions.respond(event, u"tentative"_s, false);

    QCOMPARE(responded.size(), 1);
    QCOMPARE(responded.first().first().toString(), event.value(u"eventId"_s).toString());
    QVERIFY(actions.error().isEmpty());
    QCOMPARE(answerOf(source, event.value(u"eventId"_s).toString()), u"tentative"_s);
}

void TestEventActions::removeTakesItAway()
{
    SampleSource source;
    EventActions actions;
    actions.setProperty("source", QVariant::fromValue(&source));
    const QVariantMap event = invitation(source);
    QSignalSpy removed(&actions, &EventActions::removed);

    actions.remove(event, false);

    QCOMPARE(removed.size(), 1);
    QCOMPARE(answerOf(source, event.value(u"eventId"_s).toString()), u"(gone)"_s);
}

void TestEventActions::moveGivesNewTimes()
{
    SampleSource source;
    const QVariantMap event = invitation(source);
    QVERIFY(!event.isEmpty());
    const QDateTime start = event.value(u"start"_s).toDateTime().addSecs(30 * 60);
    const QDateTime end = event.value(u"end"_s).toDateTime().addSecs(60 * 60);
    EventActions actions;
    actions.setProperty("source", QVariant::fromValue<CalendarSource *>(&source));
    QSignalSpy moved(&actions, &EventActions::moved);

    actions.move(event, start, end, false);

    QCOMPARE(moved.size(), 1);
    const QString id = event.value(u"eventId"_s).toString();
    QCOMPARE(moved.first().first().toString(), id);
    const QList<Event> events =
        source.eventsBetween(start.addDays(-1), start.addDays(1), QTimeZone::systemTimeZone());
    const auto found = std::find_if(events.cbegin(), events.cend(),
                                    [&id](const Event &e) { return e.eventId == id; });
    QVERIFY(found != events.cend());
    QCOMPARE(found->start, start);
    QCOMPARE(found->end, end);
}

void TestEventActions::mailGoesToTheOtherGuests()
{
    const QUrl url = EventActions::mailGuests(
        {{u"summary"_s, u"Plan & ship"_s},
         {u"attendees"_s, QStringList{u"pat@example.com"_s, u"lee@example.com"_s}}});
    QCOMPARE(url.scheme(), u"mailto"_s);
    QCOMPARE(url.path(), u"pat@example.com,lee@example.com"_s);
    QCOMPARE(QUrlQuery(url).queryItemValue(u"subject"_s, QUrl::FullyDecoded), u"Plan & ship"_s);

    QVERIFY(EventActions::mailGuests({{u"summary"_s, u"Alone"_s}}).isEmpty());
}

void TestEventActions::failureIsReportedForItsEvent()
{
    RefusingSource source;
    EventActions actions;
    actions.setProperty("source", QVariant::fromValue(static_cast<CalendarSource *>(&source)));
    const QVariantMap event = invitation(source);
    QSignalSpy responded(&actions, &EventActions::responded);
    QSignalSpy removed(&actions, &EventActions::removed);

    actions.respond(event, u"accepted"_s, false);
    QVERIFY(!actions.busy());
    QVERIFY(actions.error().contains(u"Forbidden"_s));
    QCOMPARE(actions.errorEventId(), event.value(u"eventId"_s).toString());
    QVERIFY(responded.isEmpty());

    actions.remove(event, false);
    QVERIFY(actions.error().contains(u"delete"_s));
    QVERIFY(removed.isEmpty());

    actions.clearError();
    QVERIFY(actions.error().isEmpty());
    QVERIFY(actions.errorEventId().isEmpty());
}

void TestEventActions::changesBecomeAnEdit()
{
    const QDateTime start(QDate(2026, 10, 8), QTime(15, 0), QTimeZone::UTC);
    const EventEdit edit = EventActions::toEdit({{u"summary"_s, u"  Review  "_s},
                                                 {u"start"_s, start},
                                                 {u"zone"_s, u"Europe/Berlin"_s},
                                                 {u"guests"_s, QStringList{u" a@x.com"_s, u""_s}},
                                                 {u"optionalGuests"_s, QStringList{u"a@x.com"_s}},
                                                 {u"videoCall"_s, false}});
    QCOMPARE(*edit.summary, u"Review"_s);
    // The same moment, written in the event's own zone.
    QCOMPARE(*edit.start, start);
    QCOMPARE(edit.start->timeZone(), QTimeZone("Europe/Berlin"));
    QCOMPARE(*edit.guests, QStringList{u"a@x.com"_s});
    QCOMPARE(*edit.optionalGuests, QStringList{u"a@x.com"_s});
    QVERIFY(!*edit.videoCall);
    QVERIFY(!edit.location && !edit.end && !edit.recurrence);
    QVERIFY(!edit.reminders && !edit.calendarReminders);

    // Reminders as the form has them, or the calendar's own, with Callie's default for the rest.
    QCOMPARE(*EventActions::toEdit({{u"reminders"_s, QVariantList{10, 60}}}).reminders,
             (QList<int>{10, 60}));
    const EventEdit own = EventActions::toEdit({{u"calendarReminders"_s, true}});
    QVERIFY(own.calendarReminders);
    QVERIFY(own.reminders);
    QCOMPARE(EventActions::reminderLabel(60), u"1 hour before"_s);
    QCOMPARE(EventActions::reminderLabel(2880), u"2 days before"_s);
    QCOMPARE(EventActions::reminderLabel(0), u"At the start"_s);
}

void TestEventActions::allDayKeepsItsDays()
{
    // Midnights in a zone hours ahead of the event's still mean those days.
    const QTimeZone tokyo("Asia/Tokyo");
    const EventEdit edit =
        EventActions::toEdit({{u"start"_s, QDateTime(QDate(2026, 10, 8), QTime(0, 0), tokyo)},
                              {u"end"_s, QDateTime(QDate(2026, 10, 9), QTime(0, 0), tokyo)},
                              {u"allDay"_s, true},
                              {u"zone"_s, u"America/New_York"_s}});
    QCOMPARE(edit.start->date(), QDate(2026, 10, 8));
    QCOMPARE(edit.end->date(), QDate(2026, 10, 9));
    QCOMPARE(edit.start->time(), QTime(0, 0));
}

void TestEventActions::editorTimesFollowTheZone()
{
    // New York springs forward on 8 March 2026.
    const QString zone = u"America/New_York"_s;
    const QDateTime day = QDate(2026, 3, 8).startOfDay();
    const QDateTime ten = EventActions::at(day, 10 * 60, zone);
    QCOMPARE(ten.toTimeZone(QTimeZone(zone.toUtf8())).time(), QTime(10, 0));
    QCOMPARE(ten.toUTC().time(), QTime(14, 0));
    QCOMPARE(EventActions::minutesOf(ten, zone), 10 * 60);
    QCOMPARE(EventActions::dayOf(ten, zone).date(), QDate(2026, 3, 8));
    // 23:30 in New York is the next day in UTC.
    const QDateTime late = EventActions::at(day, 23 * 60 + 30, zone);
    QCOMPARE(EventActions::dayOf(late, zone).date(), QDate(2026, 3, 8));
    QCOMPARE(EventActions::dayOf(late, u"UTC"_s).date(), QDate(2026, 3, 9));

    QCOMPARE(EventActions::daysBetween(day, EventActions::addDays(day, 3)), 3);
    QCOMPARE(EventActions::addDays(day, 1).time(), QTime(0, 0));
}

void TestEventActions::copiesKeepTheirLengthAndDays()
{
    const QDateTime start(QDate(2026, 10, 7), QTime(12, 0), QTimeZone::UTC);
    const QVariantMap lunch{{u"summary"_s, u"Lunch"_s},
                            {u"description"_s, u"Bring the menu"_s},
                            {u"start"_s, start},
                            {u"end"_s, start.addSecs(90 * 60)}};
    // Unplaced, the copy is where the event is.
    EventDraft same = EventActions::toCopy(lunch, {});
    QCOMPARE(same.start, start);
    QCOMPARE(same.description, u"Bring the menu"_s);
    // Placed, it keeps its length.
    const QDateTime friday(QDate(2026, 10, 9), QTime(15, 30), QTimeZone::UTC);
    EventDraft moved = EventActions::toCopy(lunch, friday);
    QCOMPARE(moved.start, friday);
    QCOMPARE(moved.end, friday.addSecs(90 * 60));

    // An all-day copy takes whole days from the day it is put on.
    const QDateTime monday = QDate(2026, 10, 5).startOfDay();
    const EventDraft trip = EventActions::toCopy({{u"summary"_s, u"Trip"_s},
                                                  {u"allDay"_s, true},
                                                  {u"start"_s, monday},
                                                  {u"end"_s, monday.addDays(2)}},
                                                 friday);
    QCOMPARE(trip.start.date(), QDate(2026, 10, 9));
    QCOMPARE(trip.start.time(), QTime(0, 0));
    QCOMPARE(trip.end.date(), QDate(2026, 10, 11));
}

void TestEventActions::duplicateLandsInAWritableCalendar()
{
    SampleSource source;
    EventActions actions;
    actions.setProperty("source", QVariant::fromValue<CalendarSource *>(&source));
    QVariantMap event = invitation(source);
    QVERIFY(!event.isEmpty());
    // Not a calendar the user can write to, so the copy goes elsewhere.
    event.insert(u"calendarId"_s, u"holidays"_s);
    QSignalSpy duplicated(&actions, &EventActions::duplicated);
    const QDateTime at = event.value(u"start"_s).toDateTime().addDays(1);
    actions.duplicate(event, at, u"nope"_s);
    QCOMPARE(duplicated.size(), 1);

    int copies = 0;
    for (const Event &e : source.eventsBetween(at.addSecs(-1), at.addSecs(1), QTimeZone::UTC)) {
        // The sample's own events can repeat at that time too.
        if (e.summary == event.value(u"summary"_s).toString() && e.start == at &&
            !e.uid.startsWith(u"sample-"_s)) {
            ++copies;
            QVERIFY(std::any_of(
                source.calendars().cbegin(), source.calendars().cend(),
                [&e](const CalendarInfo &c) { return c.id == e.calendarId && c.writable; }));
        }
    }
    QCOMPARE(copies, 1);

    // With nowhere to put it, there is no copy, and the card says why.
    RefusingSource readOnly;
    readOnly.setReadOnly();
    actions.setProperty("source", QVariant::fromValue<CalendarSource *>(&readOnly));
    actions.duplicate(event, at, u"nope"_s);
    QCOMPARE(duplicated.size(), 1);
    QVERIFY(actions.error().contains(u"No calendar"_s));
}

void TestEventActions::editsReachTheWholeSeries()
{
    SampleSource source;
    EventActions actions;
    actions.setProperty("source", QVariant::fromValue<CalendarSource *>(&source));
    const QVariantMap standup = [&source] {
        const QDateTime monday(QDate(2026, 10, 5), QTime(0, 0), QTimeZone::UTC);
        for (const Event &e : source.eventsBetween(monday, monday.addDays(1), QTimeZone::UTC)) {
            if (e.summary == u"Standup")
                return QVariantMap{{u"uid"_s, e.uid},
                                   {u"eventId"_s, e.eventId},
                                   {u"seriesId"_s, e.seriesId},
                                   {u"calendarId"_s, e.calendarId},
                                   {u"summary"_s, e.summary},
                                   {u"start"_s, e.start},
                                   {u"end"_s, e.end}};
        }
        return QVariantMap{};
    }();
    QSignalSpy updated(&actions, &EventActions::updated);
    actions.update(standup, {{u"summary"_s, u"Daily"_s}}, u"all"_s);
    QCOMPARE(updated.size(), 1);

    const QDateTime week(QDate(2026, 10, 5), QTime(0, 0), QTimeZone::UTC);
    int daily = 0;
    for (const Event &e : source.eventsBetween(week, week.addDays(7), QTimeZone::UTC)) {
        QVERIFY(e.summary != u"Standup");
        daily += e.summary == u"Daily";
    }
    QCOMPARE(daily, 5);

    // A new calendar takes the whole series, after the rest of the change.
    actions.update(standup, {{u"summary"_s, u"Huddle"_s}, {u"calendarId"_s, u"personal"_s}},
                   u"this"_s);
    QCOMPARE(updated.size(), 2);
    QVERIFY(actions.error().isEmpty());
    int moved = 0;
    for (const Event &e : source.eventsBetween(week, week.addDays(7), QTimeZone::UTC)) {
        if (e.summary == u"Daily" || e.summary == u"Huddle") {
            QCOMPARE(e.calendarId, u"personal"_s);
            ++moved;
        }
    }
    QCOMPARE(moved, 5);

    // Only the shown calendars that take events are offered.
    QCOMPARE(actions.calendarChoices().size(), 3);
}

void TestEventActions::initTestCase()
{
    m_settings = std::make_unique<Settings>(m_dir.filePath(u"settings.ini"_s));
    SettingsForeign::s_instance = m_settings.get();
}

void TestEventActions::zoomMeetingsGoInWhere()
{
    FakeHttpServer server;
    server.handler = [](const FakeHttpServer::Request &request) {
        if (request.target.startsWith("/oauth/token"))
            return FakeHttpServer::Response(
                200, R"({"access_token":"at","refresh_token":"rt2","expires_in":3600})");
        return FakeHttpServer::Response(201, R"({"join_url":"https://zoom.us/j/42"})");
    };
    FakeTokenStore tokens;
    tokens.secrets.insert(u"sam@example.com"_s, u"rt1"_s);
    Zoom zoom(ZoomClientConfig{u"app"_s}, tokens, *m_settings);
    zoom.setEndpoints(server.url(u"/v2/"_s), server.url(u"/oauth/authorize"_s),
                      server.url(u"/oauth/token"_s));
    ZoomForeign::s_instance = &zoom;
    m_settings->addZoomAccount(u"sam@example.com"_s);
    m_settings->setVideoCallService(u"zoom"_s);

    SampleSource source;
    EventActions actions;
    actions.setProperty("source", QVariant::fromValue<CalendarSource *>(&source));
    const QDateTime week(QDate(2026, 10, 5), QTime(0, 0), QTimeZone::UTC);
    const auto dentist = [&source, &week] {
        for (const Event &e : source.eventsBetween(week, week.addDays(7), QTimeZone::UTC)) {
            if (e.summary == u"Dentist")
                return e;
        }
        return Event();
    };
    const auto asMap = [](const Event &e) {
        return QVariantMap{
            {u"uid"_s, e.uid},         {u"eventId"_s, e.eventId},   {u"calendarId"_s, e.calendarId},
            {u"summary"_s, e.summary}, {u"location"_s, e.location}, {u"start"_s, e.start},
            {u"end"_s, e.end}};
    };
    const QString where = dentist().location;
    QSignalSpy updated(&actions, &EventActions::updated);

    // The meeting's link goes after what Where already says.
    actions.update(asMap(dentist()), {{u"videoCall"_s, true}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 1);
    QVERIFY(actions.error().isEmpty());
    QCOMPARE(dentist().location, where + u" https://zoom.us/j/42"_s);
    QVERIFY(EventActions::hasZoomMeeting(dentist().location));
    const auto meetings = [&server] {
        QList<QJsonObject> made;
        for (const auto &request : server.requests) {
            if (request.target.contains("/meetings"))
                made << QJsonDocument::fromJson(request.body).object();
        }
        return made;
    };
    // A meeting at the event's own time.
    QCOMPARE(meetings().size(), 1);
    QCOMPARE(meetings().first()[u"type"].toInt(), 2);

    // Where that has one already keeps it, rather than gaining another.
    actions.update(asMap(dentist()), {{u"videoCall"_s, true}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 2);
    QCOMPARE(meetings().size(), 1);
    QCOMPARE(dentist().location, where + u" https://zoom.us/j/42"_s);

    // Turned off, the link leaves Where, which is otherwise as it was.
    actions.update(asMap(dentist()), {{u"videoCall"_s, false}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 3);
    QCOMPARE(dentist().location, where);

    // A repeating event gets a meeting with no fixed time, whose link serves every day.
    QVariantMap repeating = asMap(dentist());
    repeating.insert(u"recurrence"_s, QStringList{u"RRULE:FREQ=WEEKLY"_s});
    actions.update(repeating, {{u"videoCall"_s, true}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 4);
    QCOMPARE(meetings().last()[u"type"].toInt(), 3);
    QVERIFY(!meetings().last().contains(u"start_time"));
    actions.update(asMap(dentist()), {{u"videoCall"_s, false}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 5);

    // With the calendar's own call chosen, Zoom is left alone.
    m_settings->setVideoCallService(u"calendar"_s);
    const qsizetype asked = server.requests.size();
    actions.update(asMap(dentist()), {{u"videoCall"_s, true}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 6);
    QCOMPARE(server.requests.size(), asked);
    // A Zoom link typed in Where is no call of the switch's then, so turning it off leaves it.
    const QString typed = where + u" https://zoom.us/j/99"_s;
    actions.update(asMap(dentist()), {{u"location"_s, typed}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 7);
    actions.update(asMap(dentist()), {{u"videoCall"_s, false}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 8);
    QCOMPARE(dentist().location, typed);

    // With a Zoom account of the calendar's own, the meeting is made as that one.
    m_settings->setVideoCallService(u"zoom"_s);
    tokens.secrets.insert(u"sam@home.example"_s, u"home"_s);
    m_settings->addZoomAccount(u"sam@home.example"_s);
    QCOMPARE(actions.zoomAccountFor(dentist().calendarId), u"sam@home.example"_s);
    actions.update(asMap(dentist()), {{u"location"_s, where}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 9);
    actions.update(asMap(dentist()), {{u"videoCall"_s, true}}, u"this"_s);
    QTRY_COMPARE(updated.size(), 10);
    const auto refresh = std::ranges::find_if(server.requests, [](const auto &request) {
        return request.target.startsWith("/oauth/token") && request.body.contains("home");
    });
    QVERIFY(refresh != server.requests.cend());
    m_settings->removeZoomAccount(u"sam@home.example"_s);
    ZoomForeign::s_instance = nullptr;
    m_settings->removeZoomAccount(u"sam@example.com"_s);
}

void TestEventActions::callsOnlyWhereTheCalendarHasThem()
{
    SampleSource source;
    EventActions actions;
    QVERIFY(!actions.canAddCall(u"work"_s));
    actions.setProperty("source", QVariant::fromValue(&source));
    QVERIFY(actions.canAddCall(u"work"_s));
    QVERIFY(!actions.canAddCall(u"local:home"_s));
    // The sample calendars stand for Google's, so their calls are Meets; one it does not
    // know has no service.
    QCOMPARE(actions.callServiceFor(u"work"_s), u"meet"_s);
    QCOMPARE(actions.callServiceFor(u"nowhere"_s), QString());
    // Only a link Join would open counts as a call already in Where.
    QVERIFY(EventActions::hasCallLink(u"https://video.simplepractice.com/appt-a1?origin=client"_s));
    QVERIFY(!EventActions::hasCallLink(u"https://maps.example.com/clinic"_s));
    QVERIFY(!EventActions::hasCallLink(u"123 Main St"_s));
    QVERIFY(actions.noInvites(u"work"_s).isEmpty());
    QVERIFY(actions.noInvites(u"local:home"_s).contains(u"only on this computer"_s));
    NoAddressSource noAddress;
    actions.setProperty("source", QVariant::fromValue(&noAddress));
    QVERIFY(actions.noInvites(u"caldav:me/work"_s).contains(u"email address"_s));
}

void TestEventActions::webPagesOpenOnlyOverHttps()
{
    QCOMPARE(EventActions::webSite(QUrl(u"https://www.google.com/calendar/event?eid=x"_s)),
             u"google"_s);
    QCOMPARE(EventActions::webSite(QUrl(u"https://outlook.office365.com/owa/?itemid=1"_s)),
             u"outlook"_s);
    // Only the providers' own sites: any other host, look-alikes too, gets no button.
    QCOMPARE(EventActions::webSite(QUrl(u"https://cal.example.com/event/1"_s)), QString());
    QCOMPARE(EventActions::webSite(QUrl(u"https://outlook.attacker.example/owa/"_s)), QString());
    // The link comes from the server, so nothing but a web page opens.
    QCOMPARE(EventActions::webSite(QUrl(u"http://www.google.com/calendar/event?eid=x"_s)),
             QString());
    QCOMPARE(EventActions::webSite(QUrl(u"file:///home/sam/run.sh"_s)), QString());
    QCOMPARE(EventActions::webSite(QUrl()), QString());
}

QTEST_GUILESS_MAIN(TestEventActions)
#include "tst_eventactions.moc"
