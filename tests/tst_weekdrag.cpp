#include "AppTheme.h"
#include "Clock.h"
#include "EventModelForeign.h"

#include "callie/QueuedSource.h"
#include "callie/SampleSource.h"
#include "callie/Settings.h"

#include <QPromise>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QtQml/qqmlextensionplugin.h>

#include <functional>
#include <utility>

Q_IMPORT_QML_PLUGIN(Callie_UiPlugin)
Q_IMPORT_QML_PLUGIN(Greylock_UiPlugin)

using namespace callie;
using namespace Qt::StringLiterals;

class TestWeekDrag : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void dragMovesStretchesAndClickStillOpens();
    void allDayAndMonthDragsMoveByDays();
    void heldAtAnEdgeCarriesToOtherDays();
    void hoursFitTheWorkingDay();
    void aMovedEventStaysInSight();
    void aShortEventKeepsItsMiddleToGrab();
    void aReadOnlyEventUnderneathLeavesTheDragAlone();
    void aRefusedMoveSaysWhyAndTheNextMoveLands();
};

/// The visible event block showing `summary`.
static QQuickItem *findBlock(QQuickItem *item, const QString &summary)
{
    if (QString::fromLatin1(item->metaObject()->className()).startsWith(u"EventBlock") &&
        item->property("summary").toString() == summary && item->isVisible())
        return item;
    for (QQuickItem *child : item->childItems())
        if (QQuickItem *found = findBlock(child, summary))
            return found;
    return nullptr;
}

/// The first visible item whose class starts with `type` and that `match` accepts.
static QQuickItem *findItem(QQuickItem *item, QLatin1StringView type,
                            const std::function<bool(QQuickItem *)> &match)
{
    if (QString::fromLatin1(item->metaObject()->className()).startsWith(type) &&
        item->isVisible() && match(item))
        return item;
    for (QQuickItem *child : item->childItems())
        if (QQuickItem *found = findItem(child, type, match))
            return found;
    return nullptr;
}

/// The sample week, read as an account's calendars are: on another thread, so the answer
/// comes a moment after it is asked for.
class SlowSample : public SampleSource
{
public:
    QFuture<SourceSnapshot> load(const QDateTime &from, const QDateTime &to,
                                 const QTimeZone &tz) const override
    {
        auto promise = std::make_shared<QPromise<SourceSnapshot>>();
        promise->start();
        SourceSnapshot snapshot{eventsBetween(from, to, tz), calendars()};
        QTimer::singleShot(400, [promise, snapshot] {
            promise->addResult(snapshot);
            promise->finish();
        });
        return promise->future();
    }
};

/// The sample week, but the first change sent is refused, as a server might refuse it.
class RefusingOnce : public SampleSource
{
public:
    void moveEvent(const Event &event, const QDateTime &start, const QDateTime &end,
                   bool wholeSeries, Created done) override
    {
        if (std::exchange(m_refuse, false)) {
            done(Outcome(u"The calendar refused the change"_s));
            return;
        }
        SampleSource::moveEvent(event, start, end, wholeSeries, std::move(done));
    }

private:
    bool m_refuse = true;
};

/// Scrolls the week to the end of the day, where the evening's events are,
/// and gives how tall an hour is drawn.
static int showEvening(QQuickWindow *window)
{
    QQuickItem *week =
        findItem(window->contentItem(), "WeekView"_L1, [](QQuickItem *) { return true; });
    if (!week)
        return 0;
    QMetaObject::invokeMethod(week, "scroll", Q_ARG(QVariant, u"bottom"_s));
    QTest::qWait(100);
    return week->property("hourHeight").toInt();
}

static Event named(SampleSource &source, const QString &summary)
{
    const QDateTime from(QDate(2026, 9, 28), QTime(0, 0));
    for (const Event &e : source.eventsBetween(from, from.addDays(42), QTimeZone::systemTimeZone()))
        if (e.summary == summary)
            return e;
    return {};
}

/// Friday's climbing session in the sample week, wherever it has moved to.
static Event climbing(SampleSource &source)
{
    const QDateTime from(QDate(2026, 10, 5), QTime(0, 0));
    for (const Event &e : source.eventsBetween(from, from.addDays(7), QTimeZone::systemTimeZone()))
        if (e.summary == u"Climbing")
            return e;
    return {};
}

/// Moves the pressed mouse from `from` to `to` in steps, as a hand would.
static void move(QQuickWindow *window, QPoint from, QPoint to)
{
    for (int i = 1; i <= 10; ++i) {
        QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::qWait(16);
    }
}

/// Presses at `from` and moves to `to` in steps, as a hand would.
static void drag(QQuickWindow *window, QPoint from, QPoint to)
{
    QTest::mousePress(window, Qt::LeftButton, {}, from);
    move(window, from, to);
    QTest::mouseRelease(window, Qt::LeftButton, {}, to);
    QTest::qWait(300);
}

void TestWeekDrag::dragMovesStretchesAndClickStillOpens()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    Clock::instance()->freeze(QDateTime(QDate(2026, 10, 7), QTime(13, 40)));
    SampleSource source;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{u"source"_s, QVariant::fromValue<CalendarSource *>(&source)}});
    engine.loadFromModule("Callie.Ui", "Main");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    window->resize(1280, 1300);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(500);
    const int hour = showEvening(window);
    QVERIFY(hour > 0);

    const Event before = climbing(source);
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    const QPoint center = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();

    // One hour later and one day earlier.
    drag(window, center, center + QPoint(-int(block->width()) - 10, hour));
    const Event moved = climbing(source);
    QCOMPARE(moved.start, before.start.addDays(-1).addSecs(3600));
    QCOMPARE(moved.end, before.end.addDays(-1).addSecs(3600));

    // Stretching the bottom edge half an hour keeps the start.
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    const QPoint bottom =
        block->mapToScene(QPointF(block->width() / 2, block->height() - 2)).toPoint();
    drag(window, bottom, bottom + QPoint(0, hour / 2));
    const Event stretched = climbing(source);
    QCOMPARE(stretched.start, moved.start);
    QCOMPARE(stretched.end, moved.end.addSecs(30 * 60));

    // Dragging the top edge an hour up starts it earlier and keeps the end.
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    const QPoint top = block->mapToScene(QPointF(block->width() / 2, 2)).toPoint();
    drag(window, top, top - QPoint(0, hour));
    const Event earlier = climbing(source);
    QCOMPARE(earlier.start, stretched.start.addSecs(-3600));
    QCOMPARE(earlier.end, stretched.end);

    // A plain click still opens the details, and moves nothing.
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    QTest::mouseClick(window, Qt::LeftButton, {},
                      block->mapToScene(QPointF(block->width() / 2, 10)).toPoint());
    const auto detailsOpen = [&engine] {
        for (QObject *o : engine.rootObjects().first()->findChildren<QObject *>())
            if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"EventDetails") &&
                o->property("opened").toBool())
                return true;
        return false;
    };
    // Waited for, since a loaded machine can take a while to open it.
    QTRY_VERIFY_WITH_TIMEOUT(detailsOpen(), 5000);
    const Event after = climbing(source);
    QCOMPARE(after.start, earlier.start);

    // With weekends hidden, a drag past the last column lands on the last day
    // shown, not on a hidden one.
    QTest::keyClick(window, Qt::Key_Escape);
    settings.setHideWeekends(true);
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    const QPoint grip = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();
    drag(window, grip, QPoint(window->width() - 4, grip.y()));
    QCOMPARE(climbing(source).start.date(), QDate(2026, 10, 9));

    // The top edge dragged past the bottom leaves one snap, and dragged far up stops at midnight.
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    const Event full = climbing(source);
    QPoint edge = block->mapToScene(QPointF(block->width() / 2, 2)).toPoint();
    drag(window, edge, edge + QPoint(0, 3 * hour));
    const Event shortest = climbing(source);
    QCOMPARE(shortest.end, full.end);
    QCOMPARE(shortest.start, full.end.addSecs(-15 * 60));
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    edge = block->mapToScene(QPointF(block->width() / 2, 2)).toPoint();
    drag(window, edge, edge - QPoint(0, 30 * hour));
    const Event longest = climbing(source);
    QCOMPARE(longest.end, full.end);
    QCOMPARE(longest.start, QDateTime(full.end.date(), QTime(0, 0), full.end.timeZone()));
}

void TestWeekDrag::allDayAndMonthDragsMoveByDays()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    Clock::instance()->freeze(QDateTime(QDate(2026, 10, 7), QTime(13, 40)));
    SampleSource source;
    EventDraft trip;
    trip.calendarId = source.calendars().first().id;
    trip.summary = u"Trip"_s;
    trip.allDay = true;
    trip.start = QDate(2026, 10, 6).startOfDay();
    trip.end = QDate(2026, 10, 8).startOfDay();
    source.createEvent(trip, [](const QString &) {});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{u"source"_s, QVariant::fromValue<CalendarSource *>(&source)}});
    engine.loadFromModule("Callie.Ui", "Main");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    window->resize(1280, 1000);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(500);

    const auto chip = [window] {
        return findItem(window->contentItem(), "AllDayChip"_L1,
                        [](QQuickItem *i) { return i->property("summary").toString() == u"Trip"; });
    };
    QQuickItem *item = nullptr;
    QTRY_VERIFY((item = chip()));
    const int day = int(item->width() / 2);

    // A day later, by the middle.
    QPoint grip = item->mapToScene(QPointF(10, item->height() / 2)).toPoint();
    drag(window, grip, grip + QPoint(day + 6, 0));
    QCOMPARE(named(source, u"Trip"_s).start.date(), QDate(2026, 10, 7));
    QCOMPARE(named(source, u"Trip"_s).end.date(), QDate(2026, 10, 9));

    // A day longer, by the right end.
    QTRY_VERIFY((item = chip()));
    QTest::qWait(300);
    grip = item->mapToScene(QPointF(item->width() - 3, item->height() / 2)).toPoint();
    drag(window, grip, grip + QPoint(day, 0));
    QCOMPARE(named(source, u"Trip"_s).start.date(), QDate(2026, 10, 7));
    QCOMPARE(named(source, u"Trip"_s).end.date(), QDate(2026, 10, 10));

    // In the month, a timed event dragged a row down is a week later, same time.
    const Event before = named(source, u"Climbing"_s);
    settings.setView(u"month"_s);
    QQuickItem *month = nullptr;
    QTRY_VERIFY((month = findItem(window->contentItem(), "MonthView"_L1,
                                  [](QQuickItem *) { return true; })));
    const auto climbing = [window] {
        return findItem(window->contentItem(), "MonthChip"_L1, [](QQuickItem *i) {
            return i->property("event").toMap().value(u"summary"_s).toString() == u"Climbing";
        });
    };
    QTRY_VERIFY((item = climbing()));
    QTest::qWait(300);
    grip = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    drag(window, grip, grip + QPoint(0, int(month->property("cellHeight").toReal())));
    const Event after = named(source, u"Climbing"_s);
    QCOMPARE(after.start, before.start.addDays(7));
    QCOMPARE(after.end, before.end.addDays(7));
}

void TestWeekDrag::heldAtAnEdgeCarriesToOtherDays()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    Clock::instance()->freeze(QDateTime(QDate(2026, 10, 7), QTime(13, 40)));
    SampleSource source;
    EventDraft trip;
    trip.calendarId = source.calendars().first().id;
    trip.summary = u"Trip"_s;
    trip.allDay = true;
    trip.start = QDate(2026, 10, 6).startOfDay();
    trip.end = QDate(2026, 10, 8).startOfDay();
    source.createEvent(trip, [](const QString &) {});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{u"source"_s, QVariant::fromValue<CalendarSource *>(&source)}});
    engine.loadFromModule("Callie.Ui", "Main");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    window->resize(1280, 1300);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(500);
    const auto focus = [window] { return window->property("focusDate").toDateTime().date(); };
    const auto week = [window] {
        return findItem(window->contentItem(), "WeekView"_L1, [](QQuickItem *) { return true; });
    };
    QVERIFY(week());
    const int hour = showEvening(window);
    QVERIFY(hour > 0);
    const auto byId = [&source](const QString &id) {
        const QDateTime from(QDate(2026, 9, 28), QTime(0, 0));
        for (const Event &e :
             source.eventsBetween(from, from.addDays(70), QTimeZone::systemTimeZone()))
            if (e.eventId == id)
                return e;
        return Event();
    };

    // Held at the right edge, the next week shows, and the event lands there:
    // a week later, an hour later.
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    const Event before = byId(block->property("eventId").toString());
    QVERIFY(!before.eventId.isEmpty());
    const QPoint grip = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();
    const QPoint right(window->width() - 4, grip.y());
    QTest::mousePress(window, Qt::LeftButton, {}, grip);
    move(window, grip, right);
    QTRY_VERIFY(focus() >= QDate(2026, 10, 12));
    move(window, right, grip + QPoint(0, hour));
    QTest::mouseRelease(window, Qt::LeftButton, {}, grip + QPoint(0, hour));
    QTRY_COMPARE(byId(before.eventId).start, before.start.addDays(7).addSecs(3600));
    QCOMPARE(byId(before.eventId).end, before.end.addDays(7).addSecs(3600));
    QVERIFY(focus() < QDate(2026, 10, 19));

    // Escape puts it back, wherever the drag had paged to.
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    const Event moved = byId(block->property("eventId").toString());
    QVERIFY(!moved.eventId.isEmpty());
    const QPoint again = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();
    const QPoint left = week()->mapToScene(QPointF(10, again.y() - week()->y())).toPoint();
    QTest::mousePress(window, Qt::LeftButton, {}, again);
    move(window, again, QPoint(left.x(), again.y()));
    QTRY_VERIFY(focus() < QDate(2026, 10, 12));
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::mouseRelease(window, Qt::LeftButton, {}, QPoint(left.x(), again.y()));
    QTest::qWait(300);
    QCOMPARE(byId(moved.eventId).start, moved.start);

    // An all-day event goes back a week by its first day.
    const auto chip = [window] {
        return findItem(window->contentItem(), "AllDayChip"_L1,
                        [](QQuickItem *i) { return i->property("summary").toString() == u"Trip"; });
    };
    QQuickItem *item = nullptr;
    QTRY_VERIFY((item = chip()));
    QTest::qWait(300);
    const QPoint hold = item->mapToScene(QPointF(10, item->height() / 2)).toPoint();
    const QPoint gutter = week()->mapToScene(QPointF(10, 0)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, {}, hold);
    move(window, hold, QPoint(gutter.x(), hold.y()));
    QTRY_VERIFY(focus() < QDate(2026, 10, 5));
    move(window, QPoint(gutter.x(), hold.y()), hold);
    QTest::mouseRelease(window, Qt::LeftButton, {}, hold);
    QTRY_COMPARE(named(source, u"Trip"_s).start.date(), QDate(2026, 9, 29));
    QCOMPARE(named(source, u"Trip"_s).end.date(), QDate(2026, 10, 1));

    // In the month, onto a day of the next.
    settings.setView(u"month"_s);
    window->setProperty("focusDate", QDate(2026, 10, 7).startOfDay());
    QQuickItem *month = nullptr;
    QTRY_VERIFY((month = findItem(window->contentItem(), "MonthView"_L1,
                                  [](QQuickItem *) { return true; })));
    const auto climbing = [window] {
        return findItem(window->contentItem(), "MonthChip"_L1, [](QQuickItem *i) {
            return i->property("event").toMap().value(u"summary"_s).toString() == u"Climbing" &&
                   i->opacity() > 0;
        });
    };
    QTRY_VERIFY((item = climbing()));
    QTest::qWait(300);
    const QString id = item->property("event").toMap().value(u"eventId"_s).toString();
    const QDateTime startBefore = byId(id).start;
    const QPoint pick = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    const QPoint edge = month->mapToScene(QPointF(month->width() - 4, 0)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, {}, pick);
    move(window, pick, QPoint(edge.x(), pick.y()));
    QTRY_VERIFY(focus().month() == 11);
    const auto day = [window](QDate date) {
        return findItem(window->contentItem(), "QQuickRectangle"_L1, [date](QQuickItem *i) {
            return i->property("inMonth").isValid() &&
                   i->property("date").toDateTime().date() == date;
        });
    };
    // Found once the new grid has laid it out, in the fourth row.
    QQuickItem *target = nullptr;
    QTRY_VERIFY((target = day(QDate(2026, 11, 20))) && target->y() > 0);
    const QPoint drop =
        target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
    move(window, QPoint(edge.x(), pick.y()), drop);
    QTest::mouseRelease(window, Qt::LeftButton, {}, drop);
    QTRY_COMPARE(byId(id).start.date(), QDate(2026, 11, 20));
    // At the same time of day, across Los Angeles' clock change on November 1.
    QCOMPARE(byId(id).start.time(), startBefore.time());

    // Escape leaves no day marked for a drop.
    QTRY_VERIFY((item = climbing()));
    QTest::qWait(300);
    const QPoint from = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, {}, from);
    move(window, from, QPoint(edge.x(), from.y()));
    QTRY_VERIFY(focus().month() == 12);
    move(window, QPoint(edge.x(), from.y()), from);
    QTRY_VERIFY(month->property("dropIndex").toInt() >= 0);
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::mouseRelease(window, Qt::LeftButton, {}, from);
    QCOMPARE(month->property("dropIndex").toInt(), -1);
}

void TestWeekDrag::aMovedEventStaysInSight()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    Clock::instance()->freeze(QDateTime(QDate(2026, 10, 7), QTime(13, 40)));
    SlowSample sample;
    // Only once, unlike the sample week's events, which every week has.
    EventDraft ferry;
    ferry.calendarId = sample.calendars().first().id;
    ferry.summary = u"Ferry"_s;
    ferry.start = QDateTime(QDate(2026, 10, 9), QTime(18, 0));
    ferry.end = ferry.start.addSecs(3600);
    sample.createEvent(ferry, [](const QString &) {});
    // As the app has it: changes wait in the queue a few seconds before they go out.
    QueuedSource source(sample, {});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{u"source"_s, QVariant::fromValue<CalendarSource *>(&source)}});
    engine.loadFromModule("Callie.Ui", "Main");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    window->resize(1280, 1300);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(800);
    const int hour = showEvening(window);
    QVERIFY(hour > 0);

    // How long, in the moment after letting go, no block shows the event anywhere.
    const auto unseenAfterDrop = [&] {
        int unseen = 0;
        for (int ms = 0; ms < 1500; ms += 25) {
            if (!findBlock(window->contentItem(), u"Ferry"_s))
                unseen += 25;
            QTest::qWait(25);
        }
        return unseen;
    };

    // A day later, within the week shown.
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Ferry"_s)));
    QPoint grip = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();
    const int column = int(block->width()) + 6;
    QTest::mousePress(window, Qt::LeftButton, {}, grip);
    move(window, grip, grip + QPoint(column, hour));
    QTest::mouseRelease(window, Qt::LeftButton, {}, grip + QPoint(column, hour));
    QCOMPARE(unseenAfterDrop(), 0);

    // Carried into next week.
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Ferry"_s)));
    grip = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();
    const QPoint right(window->width() - 4, grip.y());
    QTest::mousePress(window, Qt::LeftButton, {}, grip);
    move(window, grip, right);
    QTRY_VERIFY(window->property("focusDate").toDateTime().date() >= QDate(2026, 10, 12));
    move(window, right, grip);
    QTest::mouseRelease(window, Qt::LeftButton, {}, grip);
    // Not on the days read before the move, it still shows at once, while the change waits
    // to be sent, and the stand-in gives way to the event itself.
    QCOMPARE(unseenAfterDrop(), 0);
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Ferry"_s)) && block->isEnabled());
    QVERIFY(!source.changes().isEmpty());
}

void TestWeekDrag::aShortEventKeepsItsMiddleToGrab()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.loadFromModule("Callie.Ui", "EventBlock");
    const QDateTime start(QDate(2026, 10, 7), QTime(9, 0));
    std::unique_ptr<QObject> made(
        component.createWithInitialProperties({{u"summary"_s, u"Stand-up"_s},
                                               {u"location"_s, QString()},
                                               {u"joinUrl"_s, QUrl()},
                                               {u"calendarName"_s, u"Work"_s},
                                               {u"description"_s, QString()},
                                               {u"calendarColor"_s, QColor(Qt::magenta)},
                                               {u"start"_s, start},
                                               {u"end"_s, start.addSecs(15 * 60)},
                                               {u"declined"_s, false},
                                               {u"depth"_s, 0},
                                               {u"response"_s, QString()},
                                               {u"canEdit"_s, true}}));
    auto *block = qobject_cast<QQuickItem *>(made.get());
    QVERIFY2(block, qPrintable(component.errorString()));
    block->setSize({120, 60});
    auto *top = block->findChild<QQuickItem *>(u"topEdge"_s);
    auto *bottom = block->findChild<QQuickItem *>(u"bottomEdge"_s);
    QVERIFY(top && bottom);
    QCOMPARE(top->height(), 6.0);
    // Ten pixels, as a quarter hour can be next to another: the edges leave most of it to
    // grab, and the top one goes.
    block->setHeight(10);
    QVERIFY(!top->isVisible());
    QVERIFY(bottom->height() <= 2.5);
    QVERIFY(block->height() - bottom->height() >= 7);
}

void TestWeekDrag::aReadOnlyEventUnderneathLeavesTheDragAlone()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    // A long read-only event, such as one shared from someone else's calendar, with an
    // editable one stacked over it.
    component.setData(R"(
        import QtQuick
        import Callie.Ui
        Item {
            EventBlock {
                objectName: "under"; width: 300; height: 400; depth: 0; z: 1
                summary: "Working from home"; canEdit: false
                location: ""; joinUrl: ""; calendarName: ""; description: ""
                calendarColor: "magenta"; declined: false; response: ""
                start: new Date(2026, 10, 13, 9); end: new Date(2026, 10, 13, 17)
            }
            EventBlock {
                objectName: "over"; y: 100; width: 300; height: 100; depth: 1; z: 2
                summary: "Guild"; canEdit: true
                location: ""; joinUrl: ""; calendarName: ""; description: ""
                calendarColor: "magenta"; declined: false; response: ""
                start: new Date(2026, 10, 13, 9); end: new Date(2026, 10, 13, 17)
            }
        })"_ba,
                      QUrl());
    std::unique_ptr<QObject> made(component.create());
    auto *stack = qobject_cast<QQuickItem *>(made.get());
    QVERIFY2(stack, qPrintable(component.errorString()));
    QQuickWindow window;
    window.resize(300, 400);
    stack->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *over = stack->findChild<QQuickItem *>(u"over"_s);
    QVERIFY(over);

    const QPoint grab(150, 150);
    QTest::mousePress(&window, Qt::LeftButton, {}, grab);
    for (int i = 1; i <= 10; ++i) {
        QTest::mouseMove(&window, grab + QPoint(0, 4 * i));
        QTest::qWait(16);
    }
    QVERIFY(over->property("dragging").toBool());
    QTest::mouseRelease(&window, Qt::LeftButton, {}, grab + QPoint(0, 40));
    QTest::qWait(50);

    // Pulled on its own, the read-only one still says it cannot move.
    auto *under = stack->findChild<QQuickItem *>(u"under"_s);
    const QPoint alone(150, 320);
    QTest::mousePress(&window, Qt::LeftButton, {}, alone);
    QVERIFY(!under->property("refused").toBool());
    for (int i = 1; i <= 10; ++i) {
        QTest::mouseMove(&window, alone + QPoint(0, 4 * i));
        QTest::qWait(16);
    }
    QVERIFY(under->property("refused").toBool());
    QTest::mouseRelease(&window, Qt::LeftButton, {}, alone + QPoint(0, 40));
}

QTEST_MAIN(TestWeekDrag)
void TestWeekDrag::aRefusedMoveSaysWhyAndTheNextMoveLands()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    Clock::instance()->freeze(QDateTime(QDate(2026, 10, 7), QTime(13, 40)));
    RefusingOnce source;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{u"source"_s, QVariant::fromValue<CalendarSource *>(&source)}});
    engine.loadFromModule("Callie.Ui", "Main");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    window->resize(1280, 1300);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(500);
    const int hour = showEvening(window);
    QVERIFY(hour > 0);
    auto *tip = window->findChild<QObject *>(u"moveError"_s);
    QVERIFY(tip);

    // Refused, the event stays and the tip says why.
    const Event before = climbing(source);
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QPoint center = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();
    drag(window, center, center + QPoint(0, hour));
    QCOMPARE(climbing(source).start, before.start);
    QTRY_VERIFY(tip->property("visible").toBool());
    QCOMPARE(tip->property("text").toString(), u"The calendar refused the change"_s);

    // Clearing that error as the next move starts is no new failure: the move lands, and the
    // tip still says only what was refused.
    QTRY_VERIFY((block = findBlock(window->contentItem(), u"Climbing"_s)));
    QTest::qWait(300);
    center = block->mapToScene(QPointF(block->width() / 2, 10)).toPoint();
    drag(window, center, center + QPoint(0, hour));
    QTRY_COMPARE(climbing(source).start, before.start.addSecs(3600));
    QCOMPARE(tip->property("text").toString(), u"The calendar refused the change"_s);
}

void TestWeekDrag::hoursFitTheWorkingDay()
{
    QQuickStyle::setStyle(u"Basic"_s);
    QTemporaryDir dir;
    Settings settings(dir.filePath(u"s.ini"_s));
    SettingsForeign::s_instance = &settings;
    Clock::instance()->freeze(QDateTime(QDate(2026, 10, 7), QTime(13, 40)));
    SampleSource source;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{u"source"_s, QVariant::fromValue<CalendarSource *>(&source)}});
    engine.loadFromModule("Callie.Ui", "Main");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    window->resize(1280, 800);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(500);

    QQuickItem *week =
        findItem(window->contentItem(), "WeekView"_L1, [](QQuickItem *) { return true; });
    QVERIFY(week);
    const auto hour = [week] { return week->property("hourHeight").toInt(); };
    QQuickItem *grid = findItem(week, "QQuickFlickable"_L1, [&hour](QQuickItem *item) {
        return item->property("contentHeight").toInt() == 24 * hour();
    });
    QVERIFY(grid);
    // Minutes into the day at the top of the grid.
    const auto top = [grid, &hour] {
        return qRound(grid->property("contentY").toReal() * 60 / hour());
    };

    // Nine to five, with half an hour either side, fills the grid.
    QVERIFY(9 * hour() <= grid->height());
    QVERIFY(grid->height() < 9 * (hour() + 1));
    QCOMPARE(top(), 8 * 60 + 30);

    // A taller window draws taller hours, still from the same time.
    const int before = hour();
    window->resize(1280, 1100);
    QTRY_VERIFY(hour() > before);
    QVERIFY(9 * hour() <= grid->height());
    QCOMPARE(top(), 8 * 60 + 30);

    // A short one stops at the shortest hour, and scrolls to the rest.
    window->resize(1280, 500);
    QTRY_COMPARE(hour(), callie::AppTheme::instance()->minHourHeight());
    QCOMPARE(top(), 8 * 60 + 30);
}

#include "tst_weekdrag.moc"
