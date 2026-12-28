#include "Clock.h"
#include "EventActions.h"
#include "EventModelForeign.h"
#include "FakeHttpServer.h"
#include "ReleaseInfo.h"
#include "callie/PlaceSearch.h"

#include "callie/ContactBook.h"
#include "callie/SampleSource.h"
#include "callie/Settings.h"
#include "greylock/UpdateCheck.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QtQml/qqmlextensionplugin.h>

#include <functional>
#include <utility>

Q_IMPORT_QML_PLUGIN(Callie_UiPlugin)
Q_IMPORT_QML_PLUGIN(Greylock_UiPlugin)

using namespace callie;
using namespace Qt::StringLiterals;

namespace {

/// SampleSource that also notes how widely each change was asked to apply.
/// Takes the links the app opens, so a test sees them and no browser starts.
class OpenedLinks : public QObject
{
    Q_OBJECT

public:
    QList<QUrl> links;

public Q_SLOTS:
    void open(const QUrl &url) { links.append(url); }
};

class RecordingSource : public SampleSource
{
public:
    /// "respond", "delete" or "move", then "series" or "one"; or "update"
    /// with the scope and whether the repeat changes.
    QStringList calls;
    /// How many reminders each calendar keeps, or 0 for any number.
    int reminderLimit = 0;

    QList<CalendarInfo> calendars() const override
    {
        QList<CalendarInfo> calendars = SampleSource::calendars();
        for (CalendarInfo &calendar : calendars)
            calendar.reminderLimit = reminderLimit;
        return calendars;
    }
    void respond(const Event &event, const QString &status, bool wholeSeries, Created done) override
    {
        calls.append(u"respond "_s + (wholeSeries ? u"series"_s : u"one"_s));
        SampleSource::respond(event, status, wholeSeries, std::move(done));
    }
    void deleteEvent(const Event &event, bool wholeSeries, Created done) override
    {
        calls.append(u"delete "_s + (wholeSeries ? u"series"_s : u"one"_s));
        SampleSource::deleteEvent(event, wholeSeries, std::move(done));
    }
    void moveEvent(const Event &event, const QDateTime &start, const QDateTime &end,
                   bool wholeSeries, Created done) override
    {
        calls.append(u"move "_s + (wholeSeries ? u"series"_s : u"one"_s));
        SampleSource::moveEvent(event, start, end, wholeSeries, std::move(done));
    }
    void updateEvent(const Event &event, const EventEdit &edit, EditScope scope,
                     Created done) override
    {
        calls.append(u"update "_s + (scope == EditScope::ThisEvent ? u"one"_s : u"more"_s) +
                     (edit.recurrence ? u" repeat"_s : QString()));
        SampleSource::updateEvent(event, edit, scope, std::move(done));
    }
    void transferEvent(const Event &event, const QString &calendarId, Created done) override
    {
        calls.append(u"transfer "_s + calendarId);
        SampleSource::transferEvent(event, calendarId, std::move(done));
    }
};

/// The first visible item under `item` whose class starts with `type` and
/// whose `property` reads `value`.
QQuickItem *find(QQuickItem *item, const char *type, const char *property, const QString &value)
{
    if (QString::fromLatin1(item->metaObject()->className()).startsWith(QLatin1StringView(type)) &&
        item->property(property).toString() == value && item->isVisible())
        return item;
    for (QQuickItem *child : item->childItems()) {
        if (QQuickItem *found = find(child, type, property, value))
            return found;
    }
    return nullptr;
}

void click(QQuickWindow *window, QQuickItem *item)
{
    QTest::mouseClick(window, Qt::LeftButton, {},
                      item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

Event named(SampleSource &source, const QString &summary)
{
    const QDateTime from(QDate(2026, 10, 5), QTime(0, 0));
    for (const Event &e :
         source.eventsBetween(from, from.addDays(7), QTimeZone::systemTimeZone())) {
        if (e.summary == summary)
            return e;
    }
    return {};
}

} // namespace

class TestEventEdit : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase() { QQuickStyle::setStyle(u"Basic"_s); }
    void init();
    void cleanup();
    void cardTurnsIntoAFormAndSaves();
    void movedSeriesGetsItsRuleRewritten();
    void overnightKeepsItsLength();
    void copyPastesUnderThePointer();
    void viKeysDriveTheWindow();
    void foundEventsOpenInTheViewShown();
    void agendaScrollsWithKeys();
    void clickOutsideOnlyCloses();
    void topOfACascadeOpens();
    void titleBarFitsNarrowWindows();
    void buttonsTellTheirShortcuts();
    void newerReleaseIsOffered();
    void guestsComeFromSuggestions();
    void guestsCanBeMadeOptional();
    void remindersAreSetInMoreOptions();
    void aSeriesMovesToAnotherCalendar();
    void theCallSwitchOffersZoomOnceChosen();
    void placesComeFromSuggestions();
    void callsInNotesJoinWithoutAVideoCall();
    void trayAsksWhichOccurrences();
    void developerModeShowsIds();
    void cardTextCanBeSelectedAndCopied();
    void longNotesScrollInTheCard();
    void linksOpenOnOneClickOnly();
    void customRepeatsAreWritten();
    void detachedOccurrencesChangeAlone();
    void aCalendarLinkOpensItsSubscription();

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<RecordingSource> m_source;
    std::unique_ptr<ContactBook> m_contacts;
    std::unique_ptr<FakeHttpServer> m_photon;
    std::unique_ptr<PlaceSearch> m_places;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;

    /// Clicks the event, then Edit on its card, and gives back the form.
    QQuickItem *openEditor(const QString &summary)
    {
        QQuickItem *block = nullptr;
        if (!QTest::qWaitFor([&] {
                return (block = find(m_window->contentItem(), "EventBlock", "summary", summary));
            }))
            return nullptr;
        QTest::qWait(300);
        click(m_window, block);
        QQuickItem *edit = nullptr;
        if (!QTest::qWaitFor([&] {
                return (edit = find(m_window->contentItem(), "StickerButton", "text", u"Edit"_s));
            }))
            return nullptr;
        QTest::qWait(300);
        click(m_window, edit);
        QQuickItem *form = nullptr;
        return QTest::qWaitFor([&] {
            return (form = find(m_window->contentItem(), "EventEditor", "title", summary));
        })
                   ? form
                   : nullptr;
    }
};

void TestEventEdit::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_settings = std::make_unique<Settings>(m_dir->filePath(u"s.ini"_s));
    SettingsForeign::s_instance = m_settings.get();
    // A working day of almost the whole day keeps the hours short, so every
    // event the tests click is on screen.
    m_settings->setWorkStart(0);
    m_settings->setWorkEnd(23 * 60);
    Clock::instance()->freeze(QDateTime(QDate(2026, 10, 7), QTime(13, 40)));
    m_source = std::make_unique<RecordingSource>();
    m_contacts = std::make_unique<ContactBook>(QString());
    m_contacts->setSource(m_source.get());
    ContactBookForeign::s_instance = m_contacts.get();
    m_photon = std::make_unique<FakeHttpServer>();
    m_places = std::make_unique<PlaceSearch>();
    m_places->setSource(m_source.get());
    m_places->setServer(m_photon->url(u"/"_s));
    m_places->setDelay(0);
    PlaceSearchForeign::s_instance = m_places.get();
    m_engine = std::make_unique<QQmlApplicationEngine>();
    m_engine->setInitialProperties(
        {{u"source"_s, QVariant::fromValue<CalendarSource *>(m_source.get())}});
    m_engine->loadFromModule("Callie.Ui", "Main");
    QVERIFY(!m_engine->rootObjects().isEmpty());
    m_window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().first());
    m_window->resize(1280, 1300);
    QVERIFY(QTest::qWaitForWindowExposed(m_window));
    // Shortcuts only work in the active window.
    m_window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(m_window));
}

void TestEventEdit::cleanup()
{
    m_engine.reset();
    ContactBookForeign::s_instance = nullptr;
    PlaceSearchForeign::s_instance = nullptr;
    m_places.reset();
    m_photon.reset();
    m_contacts.reset();
    m_source.reset();
}

void TestEventEdit::cardTurnsIntoAFormAndSaves()
{
    // Popups live in the overlay, which is under the window's content too.
    QQuickItem *overlay = m_window->contentItem();
    QVERIFY(openEditor(u"Climbing"_s));

    // A new title and place, saved.
    QQuickItem *title = find(overlay, "Field", "placeholderText", u"Title"_s);
    QVERIFY(title);
    title->setProperty("text", u"Bouldering"_s);
    QMetaObject::invokeMethod(title, "textEdited");
    QQuickItem *where = find(overlay, "Field", "placeholderText", u"Where"_s);
    QVERIFY(where);
    where->setProperty("text", u"The Cave"_s);
    QMetaObject::invokeMethod(where, "textEdited");
    QQuickItem *save = find(overlay, "StickerButton", "text", u"Save"_s);
    QVERIFY(save);
    QTest::qWait(100);
    click(m_window, save);

    QTRY_COMPARE(named(*m_source, u"Bouldering"_s).location, u"The Cave"_s);
    // Climbing does not repeat, so nothing asked which occurrences.
    QVERIFY(named(*m_source, u"Climbing"_s).summary.isEmpty());
}

void TestEventEdit::movedSeriesGetsItsRuleRewritten()
{
    QQuickItem *form = openEditor(u"Standup"_s);
    QVERIFY(form);
    const QDateTime day = form->property("startDay").toDateTime();
    const QDateTime end = form->property("endDay").toDateTime();

    // A day later, across a week boundary or not, the rule names the new day.
    form->setProperty("startDay", day.date().addDays(1).startOfDay());
    form->setProperty("endDay", end.date().addDays(1).startOfDay());
    const auto changes = [form](const QString &scope) {
        QVariant result;
        QMetaObject::invokeMethod(form, "changes", Q_RETURN_ARG(QVariant, result),
                                  Q_ARG(QVariant, scope));
        return result.toMap();
    };
    const QString code = QLocale(QLocale::C)
                             .dayName(day.date().addDays(1).dayOfWeek(), QLocale::ShortFormat)
                             .left(2)
                             .toUpper();
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             QStringList{u"RRULE:FREQ=WEEKLY;BYDAY="_s + code});
    // One occurrence moves alone, leaving the rule.
    QVERIFY(!changes(u"this"_s).contains(u"recurrence"_s));
    QVERIFY(changes(u"this"_s).contains(u"start"_s));

    // So every choice is offered.
    QVERIFY(QMetaObject::invokeMethod(form, "save"));
    QTRY_VERIFY(find(m_window->contentItem(), "StickerButton", "text", u"All events"_s));
    QVERIFY(find(m_window->contentItem(), "StickerButton", "text", u"This event"_s));
    // A new repeat belongs to the series, so one occurrence cannot take it,
    // not even by saving again while asked.
    form->setProperty("repeat", u"daily"_s);
    QTRY_VERIFY(!find(m_window->contentItem(), "StickerButton", "text", u"This event"_s));
    std::vector<std::unique_ptr<QSignalSpy>> updates;
    for (EventActions *actions : m_window->findChildren<EventActions *>())
        updates.push_back(std::make_unique<QSignalSpy>(actions, &EventActions::updated));
    QVERIFY(!updates.empty());
    QVERIFY(QMetaObject::invokeMethod(form, "save"));
    QVERIFY(form->property("asking").toBool());
    for (const auto &spy : updates)
        QVERIFY(spy->isEmpty());

    // An end before the start cannot be saved.
    form->setProperty("endDay", day.date().addDays(-1).startOfDay());
    QVariant valid;
    QVERIFY(QMetaObject::invokeMethod(form, "valid", Q_RETURN_ARG(QVariant, valid)));
    QCOMPARE(valid, QVariant(false));
}

void TestEventEdit::overnightKeepsItsLength()
{
    QQuickItem *form = openEditor(u"Climbing"_s);
    QVERIFY(form);
    // 22:00 to 02:00 the next day, then started an hour later.
    const QDateTime day = form->property("startDay").toDateTime();
    form->setProperty("startMinutes", 22 * 60);
    form->setProperty("endDay", day.date().addDays(1).startOfDay());
    form->setProperty("endMinutes", 2 * 60);
    QVERIFY(QMetaObject::invokeMethod(form, "moveStart", Q_ARG(QVariant, 23 * 60)));
    QCOMPARE(form->property("endDay").toDateTime().date(), day.date().addDays(1));
    QCOMPARE(form->property("endMinutes").toInt(), 3 * 60);
}

void TestEventEdit::copyPastesUnderThePointer()
{
    QQuickItem *week = find(m_window->contentItem(), "WeekView", "visible", u"true"_s);
    QVERIFY(week);
    const int hour = week->property("hourHeight").toInt();
    QVERIFY(hour > 0);
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = find(m_window->contentItem(), "EventBlock", "summary", u"Climbing"_s)));
    QTest::qWait(300);
    const Event original = named(*m_source, u"Climbing"_s);
    // The day before, two hours later: over the grid at the block's top edge.
    const QPoint target = block->mapToScene(QPointF(-block->width() / 2, 1 + 2 * hour)).toPoint();

    click(m_window, block);
    QTRY_VERIFY(find(m_window->contentItem(), "StickerButton", "text", u"Duplicate"_s));
    // Copying needs the card fully open.
    QTest::qWait(400);
    QTest::keySequence(m_window, QKeySequence::Copy);
    QTRY_VERIFY(!m_window->property("copiedEvent").isNull());
    QTest::keyClick(m_window, Qt::Key_Escape);
    QTest::mouseMove(m_window, target);
    QTest::qWait(100);
    QTest::keySequence(m_window, QKeySequence::Paste);

    const QDateTime from(QDate(2026, 10, 5), QTime(0, 0));
    QList<Event> copies;
    QTRY_VERIFY_WITH_TIMEOUT(
        [&] {
            copies.clear();
            for (const Event &e :
                 m_source->eventsBetween(from, from.addDays(7), QTimeZone::systemTimeZone())) {
                if (e.summary == u"Climbing" && e.eventId != original.eventId)
                    copies.append(e);
            }
            return copies.size() == 1;
        }(),
        5000);
    QCOMPARE(copies.first().start, original.start.addDays(-1).addSecs(2 * 3600));
    QCOMPARE(copies.first().end, original.end.addDays(-1).addSecs(2 * 3600));
}

void TestEventEdit::viKeysDriveTheWindow()
{
    m_settings->setViMode(true);
    m_settings->setLeaderTimeout(0);

    // The leader, a pause that shows what can follow it, then a view.
    QTest::keyClick(m_window, ',');
    QTRY_VERIFY(find(m_window->contentItem(), "WhichKey", "visible", u"true"_s));
    QTest::keyClick(m_window, 'm');
    QCOMPARE(m_settings->view(), u"month"_s);
    QVERIFY(!find(m_window->contentItem(), "WhichKey", "visible", u"true"_s));

    // Keys typed into a text field stay there.
    QTest::keyClick(m_window, '/');
    QQuickItem *search = nullptr;
    QTRY_VERIFY((search = m_window->activeFocusItem()) && search->inherits("QQuickTextInput"));
    QTest::keyClick(m_window, ',');
    QTest::keyClick(m_window, 'w');
    QCOMPARE(search->property("text").toString(), u",w"_s);
    QCOMPARE(m_settings->view(), u"month"_s);
    QTest::keyClick(m_window, Qt::Key_Escape);

    // Nor while an event's card is open.
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = find(m_window->contentItem(), "MonthChip", "visible", u"true"_s)));
    click(m_window, block);
    QTRY_VERIFY(find(m_window->contentItem(), "StickerButton", "text", u"Duplicate"_s));
    QTest::qWait(400);
    QTest::keyClick(m_window, ',');
    QTest::keyClick(m_window, 'w');
    QCOMPARE(m_settings->view(), u"month"_s);
    QTest::keyClick(m_window, Qt::Key_Escape);

    // With Space as the leader, a focused button still takes Space.
    m_settings->setLeaderKey(u" "_s);
    QQuickItem *today = find(m_window->contentItem(), "StickerButton", "text", u"Today"_s);
    QVERIFY(today);
    today->forceActiveFocus();
    QTest::keyClick(m_window, Qt::Key_Space);
    QObject *router = nullptr;
    for (QObject *o : m_window->findChildren<QObject *>()) {
        if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"callie::KeyRouter"_s) &&
            o->property("window").value<QObject *>() == m_window)
            router = o;
    }
    QVERIFY(router);
    QCOMPARE(router->property("pending").toString(), QString());

    // Off again, the keys do nothing.
    m_settings->setViMode(false);
    QTRY_VERIFY(!m_window->activeFocusItem() ||
                !m_window->activeFocusItem()->inherits("QQuickTextInput"));
    QTest::keyClick(m_window, ',');
    QTest::keyClick(m_window, 'w');
    QCOMPARE(m_settings->view(), u"month"_s);
}

void TestEventEdit::foundEventsOpenInTheViewShown()
{
    // As a search result, or a reminder, asks to see the event.
    m_settings->setView(u"month"_s);
    const Event climbing = named(*m_source, u"Climbing"_s);
    QTRY_VERIFY(find(m_window->contentItem(), "MonthView", "visible", u"true"_s));
    QVERIFY(QMetaObject::invokeMethod(m_window, "revealEvent", Q_ARG(QVariant, climbing.start),
                                      Q_ARG(QVariant, climbing.uid),
                                      Q_ARG(QVariant, climbing.start)));
    QCOMPARE(m_settings->view(), u"month"_s);
    const auto cardOpen = [this] {
        for (QObject *o : m_window->findChildren<QObject *>()) {
            if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"EventDetails"_s) &&
                o->property("opened").toBool())
                return o->property("summary").toString();
        }
        return QString();
    };
    QTRY_COMPARE(cardOpen(), u"Climbing"_s);
}

void TestEventEdit::agendaScrollsWithKeys()
{
    m_settings->setViMode(true);
    m_settings->setView(u"agenda"_s);
    QQuickItem *list = nullptr;
    QTRY_VERIFY((list = find(m_window->contentItem(), "QQuickListView", "visible", u"true"_s)));
    m_window->resize(1280, 400);
    QTest::qWait(200);
    const qreal top = list->property("contentY").toReal();
    QTest::keyClick(m_window, 'j');
    QTRY_VERIFY(list->property("contentY").toReal() > top);
    QTest::keyClick(m_window, 'k');
    QTRY_COMPARE(list->property("contentY").toReal(), top);
}

namespace {

/// The summary on the event card that is open, or empty.
QString openCard(QQuickWindow *window)
{
    for (QObject *o : window->findChildren<QObject *>()) {
        if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"EventDetails"_s) &&
            o->property("opened").toBool())
            return o->property("summary").toString();
    }
    return {};
}

} // namespace

void TestEventEdit::clickOutsideOnlyCloses()
{
    QQuickItem *climbing = nullptr;
    QTRY_VERIFY((climbing = find(m_window->contentItem(), "EventBlock", "summary", u"Climbing"_s)));
    QQuickItem *lunch =
        find(m_window->contentItem(), "EventBlock", "summary", u"Lunch with Alex"_s);
    QVERIFY(lunch);
    QTest::qWait(300);
    click(m_window, climbing);
    QTRY_COMPARE(openCard(m_window), u"Climbing"_s);
    QTest::qWait(300);
    // Another event, outside the card: the card closes, and nothing else opens.
    click(m_window, lunch);
    QTRY_COMPARE(openCard(m_window), QString());
    QTest::qWait(500);
    QCOMPARE(openCard(m_window), QString());
}

void TestEventEdit::topOfACascadeOpens()
{
    // Wednesday's quick sync sits over the vendor call, over the roadmap workshop.
    QQuickItem *top = nullptr;
    QTRY_VERIFY(
        (top = find(m_window->contentItem(), "EventBlock", "summary", u"Quick sync w/ Sam"_s)));
    QTest::qWait(300);
    click(m_window, top);
    QTRY_COMPARE(openCard(m_window), u"Quick sync w/ Sam"_s);
    QTest::qWait(300);
    QCOMPARE(openCard(m_window), u"Quick sync w/ Sam"_s);
}

void TestEventEdit::buttonsTellTheirShortcuts()
{
    QQuickItem *today = find(m_window->contentItem(), "StickerButton", "text", u"Today"_s);
    QVERIFY(today);
    QCOMPARE(today->property("tip").toString(), u"Go to today (Alt+Home)"_s);
    // In vi mode its single key too.
    m_settings->setViMode(true);
    QTRY_COMPARE(today->property("tip").toString(), u"Go to today (Alt+Home or t)"_s);
    m_settings->setViMode(false);
    QQuickItem *week = find(m_window->contentItem(), "PillButton", "label", u"Week"_s);
    QVERIFY(week);
    QCOMPARE(week->property("tip").toString(), u"Week view (Ctrl+2)"_s);

    // Help keeps quiet beside its own open menu.
    QQuickItem *help = find(m_window->contentItem(), "StickerButton", "text", u"?"_s);
    QVERIFY(help);
    QCOMPARE(help->property("tip").toString(), u"Help, shortcuts and about"_s);
    QTest::qWait(300);
    click(m_window, help);
    QTRY_VERIFY(help->property("tip").toString().isEmpty());
}

void TestEventEdit::newerReleaseIsOffered()
{
    // GitHub said yesterday that 9.9.9 is out.
    greylock::UpdateCheck check(m_dir->filePath(u"latest-release.json"_s));
    check.setDevel(false);
    {
        QFile file(m_dir->filePath(u"latest-release.json"_s));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(QJsonObject{{u"version"_s, u"9.9.9"_s},
                                             {u"page"_s, u"https://example.com/v9.9.9"_s},
                                             {u"asked"_s, QDateTime::currentDateTimeUtc().toString(
                                                              Qt::ISODateWithMs)}})
                       .toJson());
    }
    auto *release = m_engine->singletonInstance<ReleaseInfo *>("Callie.Ui", "Release");
    QVERIFY(release);
    QVERIFY(release->update().isEmpty());
    release->watchForUpdates(m_settings.get(), &check);
    QCOMPARE(release->update(), u"9.9.9"_s);

    // The ? menu offers it, and says how to install it.
    QQuickItem *help = find(m_window->contentItem(), "StickerButton", "text", u"?"_s);
    QVERIFY(help);
    QTest::qWait(300);
    click(m_window, help);
    QObject *entry = nullptr;
    for (QObject *o : m_window->findChildren<QObject *>()) {
        if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"MenuEntry"_s) &&
            o->property("text").toString() == u"Update to Callie 9.9.9..."_s)
            entry = o;
    }
    QVERIFY(entry);
    QTRY_VERIFY(entry->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(entry, "triggered"));
    QTRY_VERIFY(find(m_window->contentItem(), "QQuickText", "text", u"callie upgrade"_s));

    // Turned off, it says nothing.
    m_settings->setCheckForUpdates(false);
    QCOMPARE(release->update(), QString());
}

void TestEventEdit::titleBarFitsNarrowWindows()
{
    // Every control in the title bar, wherever it sits in the item tree.
    const std::function<void(QQuickItem *, QList<QRectF> &)> controls =
        [&controls](QQuickItem *item, QList<QRectF> &found) {
            const QString type = QString::fromLatin1(item->metaObject()->className());
            if (!item->isVisible() || item->width() <= 0)
                return;
            if (type.startsWith(u"StickerButton"_s) || type.startsWith(u"PillButton"_s) ||
                type.startsWith(u"QQuickAbstractButton"_s)) {
                const QRectF box = item->mapRectToScene(item->boundingRect());
                if (box.top() < 56)
                    found.append(box);
                return;
            }
            for (QQuickItem *child : item->childItems())
                controls(child, found);
        };
    // What is wrong with the bar at this width, or nothing.
    QObject *root = m_engine->rootObjects().first();
    auto *leading = root->findChild<QQuickItem *>(u"leading"_s);
    auto *trailing = root->findChild<QQuickItem *>(u"trailing"_s);
    QVERIFY(leading && trailing);
    const auto problem = [&](int width) -> QString {
        QList<QRectF> boxes;
        controls(m_window->contentItem(), boxes);
        if (boxes.size() < 6)
            return u"controls are missing"_s;
        std::sort(boxes.begin(), boxes.end(),
                  [](const QRectF &a, const QRectF &b) { return a.left() < b.left(); });
        for (qsizetype i = 1; i < boxes.size(); ++i) {
            if (boxes.at(i - 1).right() > boxes.at(i).left() + 0.5)
                return u"controls overlap at x %1"_s.arg(boxes.at(i).left());
        }
        if (boxes.last().right() > width)
            return u"controls run off the edge"_s;
        // Nor do the bar's two ends, titles included.
        if (leading->mapToScene({leading->width(), 0}).x() > trailing->mapToScene({}).x())
            return u"the title bar's ends meet"_s;
        return {};
    };
    // Every width, narrowing then widening, since what fits depends on what
    // the bar shows: a month's name, or a week across two months, which is longer.
    const QList<std::pair<QString, QDate>> titles = {{u"week"_s, QDate(2026, 10, 7)},
                                                     {u"week"_s, QDate(2026, 9, 30)},
                                                     {u"day"_s, QDate(2026, 9, 30)},
                                                     {u"month"_s, QDate(2026, 9, 30)}};
    for (const auto &[view, day] : titles) {
        m_settings->setView(view);
        m_window->setProperty("focusDate", day.startOfDay());
        QList<int> widths;
        for (int width = 1300; width >= 600; width -= 5)
            widths.append(width);
        for (int width = 605; width <= 1300; width += 5)
            widths.append(width);
        for (int width : std::as_const(widths)) {
            m_window->resize(width, 600);
            // Let the resize land before checking, then give any folds time.
            QTest::qWait(20);
            QTRY_COMPARE_WITH_TIMEOUT(problem(width), QString(), 2000);
        }
        // Wide again, nothing stays folded.
        QTRY_COMPARE(m_window->property("squeeze").toInt(), 0);
    }

    // Paging leaves the arrows where they were, even with short month names.
    m_window->resize(800, 600);
    QTest::qWait(100);
    QQuickItem *next = find(m_window->contentItem(), "StickerButton", "glyph", u"chevron-right"_s);
    QVERIFY(next);
    m_settings->setView(u"month"_s);
    QTest::qWait(50);
    const qreal arrow = next->mapToScene(QPointF()).x();
    for (int month = 0; month < 12; ++month) {
        click(m_window, next);
        QTest::qWait(50);
        QCOMPARE(next->mapToScene(QPointF()).x(), arrow);
    }

    // Narrow, the sidebar is a button away.
    QQuickItem *menu = find(m_window->contentItem(), "StickerButton", "glyph", u"menu"_s);
    QVERIFY(menu);
    click(m_window, menu);
    QTRY_VERIFY([this] {
        for (QObject *o : m_window->findChildren<QObject *>()) {
            if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"Sidebar"_s) &&
                o->property("visible").toBool())
                return true;
        }
        return false;
    }());
    // Wide again, the drawer closes and the sidebar is back in its place.
    auto *drawer = m_window->findChild<QObject *>(u"sidebarDrawer"_s);
    QVERIFY(drawer);
    QVERIFY(drawer->property("visible").toBool());
    m_window->resize(1280, 600);
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QTRY_VERIFY(!find(m_window->contentItem(), "StickerButton", "glyph", u"menu"_s));
}

void TestEventEdit::guestsComeFromSuggestions()
{
    QQuickItem *form = openEditor(u"Climbing"_s);
    QVERIFY(form);
    QQuickItem *guest =
        find(m_window->contentItem(), "Field", "placeholderText", u"Add guests by name or email"_s);
    QVERIFY(guest);
    // Priya is a guest at the sample's calls, so typing her name finds her.
    QTRY_VERIFY(!m_contacts->suggest(u"pri"_s, {}).isEmpty());
    guest->setProperty("text", u"pri"_s);
    QMetaObject::invokeMethod(guest, "textEdited");
    QTRY_VERIFY(!guest->property("suggestions").toList().isEmpty());
    QMetaObject::invokeMethod(guest, "accepted");
    QCOMPARE(form->property("guests").toStringList(), QStringList{u"priya@example.com"_s});
    QCOMPARE(guest->property("text").toString(), QString());

    // A name that matches no one is not taken for an address.
    guest->setProperty("text", u"Nobody Here"_s);
    QMetaObject::invokeMethod(guest, "textEdited");
    QMetaObject::invokeMethod(guest, "accepted");
    QCOMPARE(form->property("guests").toStringList(), QStringList{u"priya@example.com"_s});
    QCOMPARE(guest->property("text").toString(), u"Nobody Here"_s);

    // A whole address that matches no one goes in as typed.
    guest->setProperty("text", u"sam@new.example"_s);
    QMetaObject::invokeMethod(guest, "textEdited");
    QMetaObject::invokeMethod(guest, "accepted");
    QCOMPARE(form->property("guests").toStringList(),
             (QStringList{u"priya@example.com"_s, u"sam@new.example"_s}));

    // A suggestion can be clicked, without the click reaching the view under the card.
    guest->forceActiveFocus();
    guest->setProperty("text", u"jor"_s);
    QMetaObject::invokeMethod(guest, "textEdited");
    QQuickItem *jordan = nullptr;
    QTRY_VERIFY(
        (jordan = find(m_window->contentItem(), "QQuickText", "text", u"jordan@example.com"_s)));
    QTest::qWait(600);
    click(m_window, jordan);
    QTRY_COMPARE(
        form->property("guests").toStringList(),
        (QStringList{u"priya@example.com"_s, u"sam@new.example"_s, u"jordan@example.com"_s}));
    QVERIFY(form->isVisible());
}

void TestEventEdit::guestsCanBeMadeOptional()
{
    // Jordan is optional at the sample's calls.
    QQuickItem *form = openEditor(u"Standup"_s);
    QVERIFY(form);
    QCOMPARE(form->property("optionalGuests").toStringList(), QStringList{u"jordan@example.com"_s});
    QVERIFY(find(m_window->contentItem(), "QQuickText", "text", u"optional"_s));

    // Clicking a guest's address makes them optional, and again makes them required.
    QQuickItem *priya = find(m_window->contentItem(), "QQuickText", "text", u"priya@example.com"_s);
    QVERIFY(priya);
    click(m_window, priya);
    QTRY_COMPARE(form->property("optionalGuests").toStringList(),
                 (QStringList{u"jordan@example.com"_s, u"priya@example.com"_s}));
    QQuickItem *jordan =
        find(m_window->contentItem(), "QQuickText", "text", u"jordan@example.com"_s);
    QVERIFY(jordan);
    click(m_window, jordan);
    QTRY_COMPARE(form->property("optionalGuests").toStringList(),
                 QStringList{u"priya@example.com"_s});

    QVariant changes;
    QMetaObject::invokeMethod(form, "changes", Q_RETURN_ARG(QVariant, changes),
                              Q_ARG(QVariant, u"this"_s));
    const QVariantMap c = changes.toMap();
    QCOMPARE(c.value(u"optionalGuests"_s).toStringList(), QStringList{u"priya@example.com"_s});
    QVERIFY(!c.contains(u"guests"_s));
}

void TestEventEdit::remindersAreSetInMoreOptions()
{
    // Its calendar keeps two.
    m_source->reminderLimit = 2;
    // The sample says nothing of its reminders, so its calendar's own stand.
    QQuickItem *form = openEditor(u"Dentist"_s);
    QVERIFY(form);
    QVERIFY(form->property("remindersDefault").toBool());
    form->setProperty("moreOptions", true);
    const auto changes = [form] {
        QVariant result;
        QMetaObject::invokeMethod(form, "changes", Q_RETURN_ARG(QVariant, result),
                                  Q_ARG(QVariant, u"this"_s));
        return result.toMap();
    };
    QVERIFY(!changes().contains(u"reminders"_s));

    // Picked from the menu, in order, they are the event's own.
    auto *add = form->findChild<QQuickItem *>(u"addReminder"_s);
    QVERIFY(add);
    QMetaObject::invokeMethod(add, "activated", Q_ARG(QVariant, 60));
    QMetaObject::invokeMethod(add, "activated", Q_ARG(QVariant, 10));
    QVERIFY(!form->property("remindersDefault").toBool());
    QCOMPARE(changes().value(u"reminders"_s).toList(), (QVariantList{10, 60}));
    // Two is all it keeps, so no more are offered.
    QTRY_VERIFY(!add->isVisible());

    // Clicked, one comes off.
    QQuickItem *hour = nullptr;
    QTRY_VERIFY(
        (hour = find(m_window->contentItem(), "StickerButton", "text", u"1 hour before"_s)));
    // The form runs past the test's window, so the button is pressed as a click would.
    QMetaObject::invokeMethod(hour, "clicked");
    QTRY_COMPARE(changes().value(u"reminders"_s).toList(), QVariantList{10});
    QTRY_VERIFY(add->isVisible());

    // Default goes back to the calendar's own, which is no change here.
    auto *standard = form->findChild<QQuickItem *>(u"defaultReminders"_s);
    QVERIFY(standard);
    QMetaObject::invokeMethod(standard, "clicked");
    QTRY_VERIFY(form->property("remindersDefault").toBool());
    QVERIFY(!changes().contains(u"reminders"_s) && !changes().contains(u"calendarReminders"_s));
}

void TestEventEdit::aSeriesMovesToAnotherCalendar()
{
    QQuickItem *form = openEditor(u"Standup"_s);
    QVERIFY(form);
    form->setProperty("moreOptions", true);
    QQuickItem *choice = nullptr;
    QTRY_VERIFY(
        (choice = find(m_window->contentItem(), "Dropdown", "objectName", u"calendarChoice"_s)));
    QTRY_VERIFY(choice->isVisible());
    QCOMPARE(choice->property("currentValue").toString(), u"work"_s);
    QCOMPARE(form->property("calendarChoices").toList().size(), 3);
    // Read again when an event is opened, so a calendar hidden since is not offered.
    m_settings->setCalendarVisible(u"focus"_s, false);
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, form->property("event"))));
    QCOMPARE(form->property("calendarChoices").toList().size(), 2);
    m_settings->setCalendarVisible(u"focus"_s, true);

    // All that changes is the calendar, which takes the whole series without asking.
    QMetaObject::invokeMethod(choice, "activated", Q_ARG(QVariant, u"personal"_s));
    QCOMPARE(form->property("calendar").toString(), u"personal"_s);
    m_source->calls.clear();
    QVERIFY(QMetaObject::invokeMethod(form, "save"));
    QVERIFY(!form->property("asking").toBool());
    QTRY_COMPARE(m_source->calls, QStringList{u"transfer personal"_s});
}

void TestEventEdit::theCallSwitchOffersZoomOnceChosen()
{
    QQuickItem *form = openEditor(u"Climbing"_s);
    QVERIFY(form);
    QVERIFY(find(m_window->contentItem(), "Toggle", "text", u"Add a Google Meet"_s));
    m_settings->addZoomAccount(u"sam@example.com"_s);
    m_settings->setVideoCallService(u"zoom"_s);
    QTRY_VERIFY(find(m_window->contentItem(), "Toggle", "text", u"Add a Zoom meeting"_s));
    // With two, it names the one the event's calendar's account has.
    m_settings->addZoomAccount(u"sam@home.example"_s);
    const QString climbing = form->property("calendar").toString();
    const QString expected = climbing == u"personal" ? u"sam@home.example"_s : u"sam@example.com"_s;
    QTRY_VERIFY(find(m_window->contentItem(), "Toggle", "text",
                     u"Add a Zoom meeting (%1)"_s.arg(expected)));
    m_settings->removeZoomAccount(u"sam@home.example"_s);
    // A Zoom link in Where is the event's call only while the switch makes Zoom meetings.
    QVariantMap typed = form->property("event").toMap();
    typed.insert(u"location"_s, u"Room 4 https://zoom.us/j/1"_s);
    typed.insert(u"conferenceUrl"_s, QUrl());
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, typed)));
    QVERIFY(form->property("hadCall").toBool());
    m_settings->setVideoCallService(u"calendar"_s);
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, typed)));
    QVERIFY(!form->property("hadCall").toBool());
    m_settings->setVideoCallService(u"calendar"_s);
    m_settings->removeZoomAccount(u"sam@example.com"_s);
}

void TestEventEdit::placesComeFromSuggestions()
{
    m_photon->respond(200,
                      R"({"features":[{"properties":{"name":"Studio Rosa","city":"Leeds"}}]})");
    QQuickItem *form = openEditor(u"Climbing"_s);
    QVERIFY(form);
    QQuickItem *overlay = m_window->contentItem();
    QQuickItem *where = find(overlay, "Field", "placeholderText", u"Where"_s);
    QVERIFY(where);
    where->forceActiveFocus();

    // Down before any suggestion has come picks nothing for Enter to take.
    QTest::failOnWarning(QRegularExpression(u"TypeError"_s));
    m_places->setDelay(200);
    where->setProperty("text", u"ros"_s);
    QMetaObject::invokeMethod(where, "textEdited");
    QTest::keyClick(m_window, Qt::Key_Down);
    QTRY_VERIFY(!m_places->results().isEmpty());
    QTest::keyClick(m_window, Qt::Key_Return);
    QCOMPARE(form->property("place").toString(), u"ros"_s);

    // Escape while only searching closes the card, not the editor.
    m_places->clear();
    m_places->setDelay(100000);
    where->setProperty("text", u"zzz"_s);
    QMetaObject::invokeMethod(where, "textEdited");
    QVERIFY(m_places->results().isEmpty());
    QVERIFY(m_places->searching());
    QTest::keyClick(m_window, Qt::Key_Escape);
    QVERIFY(!m_places->searching());
    QTest::qWait(300);
    QVERIFY(form->isVisible());
    m_places->setDelay(0);

    where->setProperty("text", u"stu"_s);
    QMetaObject::invokeMethod(where, "textEdited");
    // The last search's places stay while this one runs, so wait for its answer.
    QTRY_VERIFY(!m_places->searching());

    // The sample's own studio, then OpenStreetMap's, credited.
    QQuickItem *own = nullptr;
    QQuickItem *found = nullptr;
    QTRY_VERIFY((found = find(overlay, "QQuickText", "text", u"Studio Rosa, Leeds"_s)));
    // In the suggestions' card, not the week under it.
    QQuickItem *card = found->parentItem()->parentItem()->parentItem();
    QVERIFY((own = find(card, "QQuickText", "text", u"Studio"_s)));
    QTRY_VERIFY(own->mapToScene({}).y() < found->mapToScene({}).y());
    QVERIFY(find(overlay, "QQuickText", "text", u"Places from OpenStreetMap"_s));

    // Apart from the click on Edit, so the two are not taken for a double click.
    QTest::qWait(600);
    click(m_window, found);
    QTRY_VERIFY(!find(overlay, "QQuickText", "text", u"Studio Rosa, Leeds"_s));
    QQuickItem *save = find(overlay, "StickerButton", "text", u"Save"_s);
    QVERIFY(save);
    QTest::qWait(100);
    click(m_window, save);
    QTRY_COMPARE(named(*m_source, u"Climbing"_s).location, u"Studio Rosa, Leeds"_s);
}

void TestEventEdit::callsInNotesJoinWithoutAVideoCall()
{
    EventDraft draft;
    draft.calendarId = m_source->calendars().first().id;
    draft.summary = u"Pairing"_s;
    draft.description = u"Join at https://acme.zoom.us/j/123"_s;
    draft.start = QDateTime(QDate(2026, 10, 8), QTime(8, 0));
    draft.end = draft.start.addSecs(1800);
    m_source->createEvent(draft, [](const QString &) {});

    // The card offers to join the call found in the notes...
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = find(m_window->contentItem(), "EventBlock", "summary", u"Pairing"_s)));
    QTest::qWait(300);
    click(m_window, block);
    QTRY_VERIFY(find(m_window->contentItem(), "StickerButton", "text", u"Join Zoom call"_s));

    // ...but it is no video call of the event's own to turn off.
    QQuickItem *edit = find(m_window->contentItem(), "StickerButton", "text", u"Edit"_s);
    QVERIFY(edit);
    QTest::qWait(600);
    click(m_window, edit);
    QQuickItem *form = nullptr;
    QTRY_VERIFY((form = find(m_window->contentItem(), "EventEditor", "title", u"Pairing"_s)));
    QVERIFY(!form->property("videoCall").toBool());
}

void TestEventEdit::trayAsksWhichOccurrences()
{
    for (QObject *o : m_window->findChildren<QObject *>()) {
        if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"InvitesTray"_s))
            QVERIFY(QMetaObject::invokeMethod(o, "open"));
    }
    // Berlin sync, a repeating invitation, comes first.
    QQuickItem *yes = nullptr;
    QTRY_VERIFY((yes = find(m_window->contentItem(), "PillButton", "label", u"Yes"_s)));
    QTest::qWait(300);
    click(m_window, yes);
    QQuickItem *one = nullptr;
    QTRY_VERIFY((one = find(m_window->contentItem(), "PillButton", "label", u"This event"_s)));
    QVERIFY(find(m_window->contentItem(), "PillButton", "label", u"All events"_s));
    // Past the double-click interval, so the second click is a click of its own.
    QTest::qWait(600);
    click(m_window, one);

    const auto answer = [this](QDate day) {
        const QDateTime from(day, QTime(0, 0));
        for (const Event &e :
             m_source->eventsBetween(from, from.addDays(1), QTimeZone::systemTimeZone())) {
            if (e.summary == u"Berlin sync")
                return e.responseStatus;
        }
        return QString();
    };
    // Only the next one is answered; the series still waits.
    QTRY_COMPARE(answer(QDate(2026, 10, 13)), u"accepted"_s);
    QCOMPARE(answer(QDate(2026, 10, 20)), u"needsAction"_s);
}

void TestEventEdit::developerModeShowsIds()
{
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = find(m_window->contentItem(), "EventBlock", "summary", u"Dentist"_s)));
    QTest::qWait(300);
    click(m_window, block);
    QTRY_VERIFY(find(m_window->contentItem(), "StickerButton", "text", u"Duplicate"_s));
    // Off by default.
    QVERIFY(!find(m_window->contentItem(), "StickerButton", "text", u"Copy as JSON"_s));

    m_settings->setDeveloperMode(true);
    QQuickItem *json = nullptr;
    QTRY_VERIFY((json = find(m_window->contentItem(), "StickerButton", "text", u"Copy as JSON"_s)));
    QVERIFY(find(m_window->contentItem(), "SelectableText", "text", u"sample-3-16-0-2026-10-07"_s));
    QTest::qWait(300);
    click(m_window, json);
    // A slow machine can still be handling the click when the clipboard is read.
    const auto copied = [] {
        return QJsonDocument::fromJson(QGuiApplication::clipboard()->text().toUtf8()).object();
    };
    QTRY_COMPARE(copied()[u"summary"].toString(), u"Dentist"_s);
    QCOMPARE(copied()[u"eventId"].toString(), u"sample-3-16-0-2026-10-07"_s);
}

void TestEventEdit::cardTextCanBeSelectedAndCopied()
{
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = find(m_window->contentItem(), "EventBlock", "summary", u"Dentist"_s)));
    QTest::qWait(300);
    click(m_window, block);
    QQuickItem *title = nullptr;
    QTRY_VERIFY((title = find(m_window->contentItem(), "SelectableText", "text", u"Dentist"_s)));

    // Part of the title, selected and copied, rather than the whole event.
    QGuiApplication::clipboard()->clear();
    title->forceActiveFocus();
    QVERIFY(QMetaObject::invokeMethod(title, "select", Q_ARG(int, 0), Q_ARG(int, 4)));
    QTest::keySequence(m_window, QKeySequence::Copy);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), u"Dent"_s);

    // Escape clears the selection first, and only then closes the card.
    QTest::keyClick(m_window, Qt::Key_Escape);
    QTRY_COMPARE(title->property("selectedText").toString(), QString());
    QVERIFY(title->isVisible());
    QTest::keyClick(m_window, Qt::Key_Escape);
    QTRY_VERIFY(!find(m_window->contentItem(), "SelectableText", "text", u"Dentist"_s));
}

void TestEventEdit::linksOpenOnOneClickOnly()
{
    OpenedLinks opened;
    for (const QString &scheme : {u"https"_s, u"http"_s, u"geo"_s})
        QDesktopServices::setUrlHandler(scheme, &opened, "open");
    const auto unset = qScopeGuard([] {
        for (const QString &scheme : {u"https"_s, u"http"_s, u"geo"_s})
            QDesktopServices::unsetUrlHandler(scheme);
    });
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = find(m_window->contentItem(), "EventBlock", "summary", u"Dentist"_s)));
    QTest::qWait(300);
    click(m_window, block);
    QQuickItem *where = nullptr;
    QTRY_VERIFY((where = find(m_window->contentItem(), "SelectableText", "text", u"Clinic"_s)));
    QTest::qWait(300);

    // One click opens the place once the double-click time has passed.
    click(m_window, where);
    QTRY_COMPARE(opened.links.size(), 1);

    // A double click selects the word instead, and opens nothing.
    const QPoint middle =
        where->mapToScene(QPointF(where->width() / 4, where->height() / 2)).toPoint();
    QTest::mouseDClick(m_window, Qt::LeftButton, {}, middle);
    QTRY_COMPARE(where->property("selectedText").toString(), u"Clinic"_s);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() * 2);
    QCOMPARE(opened.links.size(), 1);
}

void TestEventEdit::longNotesScrollInTheCard()
{
    QQuickItem *block = nullptr;
    QTRY_VERIFY((block = find(m_window->contentItem(), "EventBlock", "summary", u"Dentist"_s)));
    QTest::qWait(300);
    click(m_window, block);
    QQuickItem *title = nullptr;
    QTRY_VERIFY((title = find(m_window->contentItem(), "SelectableText", "text", u"Dentist"_s)));
    QQuickItem *scroller = title;
    while (scroller &&
           !QString::fromLatin1(scroller->metaObject()->className()).startsWith("QQuickFlickable"))
        scroller = scroller->parentItem();
    QVERIFY(scroller);
    QObject *card = scroller->parent();
    while (card && !card->property("description").isValid())
        card = card->parent();
    QVERIFY(card);

    // Notes far taller than the window are shown whole, and the card scrolls to them.
    QStringList lines;
    for (int i = 1; i <= 200; ++i)
        lines << u"Line %1 of the notes"_s.arg(i);
    card->setProperty("description", lines.join(u'\n'));
    QTRY_VERIFY(find(m_window->contentItem(), "SelectableText", "text", lines.join(u'\n')));
    QTRY_VERIFY(scroller->property("contentHeight").toReal() > scroller->height());
    QVERIFY(scroller->height() <= m_window->height());
}

void TestEventEdit::detachedOccurrencesChangeAlone()
{
    QQuickItem *form = openEditor(u"Climbing"_s);
    QVERIFY(form);
    // Climbing as one occurrence of a series, first still part of it.
    QVariantMap occurrence = form->property("event").toMap();
    occurrence.insert(u"seriesId"_s, u"climbing"_s);
    occurrence.insert(u"recurrence"_s, QStringList{u"RRULE:FREQ=WEEKLY;BYDAY=FR"_s});
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, occurrence)));
    QTRY_VERIFY(find(m_window->contentItem(), "QQuickText", "text", u"Repeats"_s));

    // Then changed on its own in Google, so it has no repeat of its own to change.
    QVariantMap detached = occurrence;
    detached.insert(u"detached"_s, true);
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, detached)));
    QVERIFY(!form->property("repeating").toBool());
    QTRY_VERIFY(!find(m_window->contentItem(), "QQuickText", "text", u"Repeats"_s));

    form->setProperty("title", u"Bouldering"_s);
    QVERIFY(QMetaObject::invokeMethod(form, "save"));
    QVERIFY(!form->property("asking").toBool());
    QVERIFY(!find(m_window->contentItem(), "StickerButton", "text", u"This event"_s));
    QTRY_COMPARE(m_source->calls, QStringList{u"update one"_s});

    // Its card answers and deletes it alone, without asking.
    QObject *card = nullptr;
    for (QObject *o : m_window->findChildren<QObject *>()) {
        if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"EventDetails"_s))
            card = o;
    }
    QVERIFY(card);
    card->setProperty("event", detached);
    QVERIFY(!card->property("repeats").toBool());
    QVERIFY(QMetaObject::invokeMethod(card, "act", Q_ARG(QVariant, u"accepted"_s)));
    QVERIFY(card->property("pending").toString().isEmpty());
    QTRY_COMPARE(m_source->calls.size(), 2);
    QVERIFY(QMetaObject::invokeMethod(card, "act", Q_ARG(QVariant, u"delete"_s)));
    QTRY_COMPARE(m_source->calls.size(), 3);

    // And dragging moves it alone too.
    QObject *mover = nullptr;
    for (QObject *o : m_window->findChildren<QObject *>()) {
        if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"EventMover"_s))
            mover = o;
    }
    QVERIFY(mover);
    QQuickItem *block = find(m_window->contentItem(), "EventBlock", "summary", u"Dentist"_s);
    QVERIFY(block);
    const QDateTime start = detached.value(u"start"_s).toDateTime();
    QVERIFY(QMetaObject::invokeMethod(mover, "move", Q_ARG(QVariant, QVariant::fromValue(block)),
                                      Q_ARG(QVariant, detached), Q_ARG(QVariant, start),
                                      Q_ARG(QVariant, start.addSecs(3600))));
    QTRY_COMPARE(m_source->calls,
                 (QStringList{u"update one"_s, u"respond one"_s, u"delete one"_s, u"move one"_s}));
}

void TestEventEdit::customRepeatsAreWritten()
{
    QQuickItem *form = openEditor(u"Climbing"_s);
    QVERIFY(form);
    const auto changes = [form](const QString &scope) {
        QVariant result;
        QMetaObject::invokeMethod(form, "changes", Q_RETURN_ARG(QVariant, result),
                                  Q_ARG(QVariant, scope));
        return result.toMap();
    };

    // Every two weeks, from a one-off Friday.
    QVERIFY(QMetaObject::invokeMethod(form, "startCustom"));
    const QVariant everyTwo = QVariantMap{{u"interval"_s, 2}};
    QVERIFY(QMetaObject::invokeMethod(form, "setCustom", Q_ARG(QVariant, everyTwo)));
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=FR"_s});
    QTRY_VERIFY(
        find(m_window->contentItem(), "StickerButton", "text", u"Every 2 weeks on Friday"_s));

    // A rule Google wrote its own way is not rewritten unless changed.
    QVariant event = form->property("event");
    QVariantMap own = event.toMap();
    own.insert(u"recurrence"_s, QStringList{u"RRULE:FREQ=WEEKLY;BYDAY=FR,MO;INTERVAL=2"_s});
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, own)));
    QCOMPARE(form->property("repeat").toString(), u"custom"_s);
    QVERIFY(!changes(u"all"_s).contains(u"recurrence"_s));
    // Changed here, it is written the form's way, deleted days and all.
    own.insert(u"recurrence"_s, QStringList{u"RRULE:FREQ=WEEKLY;BYDAY=FR,MO;INTERVAL=2"_s,
                                            u"EXDATE:20261016T210000Z"_s});
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, own)));
    const QVariant fourTimes = QVariantMap{{u"count"_s, 4}};
    QVERIFY(QMetaObject::invokeMethod(form, "setCustom", Q_ARG(QVariant, fourTimes)));
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             (QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,FR;COUNT=4"_s,
                          u"EXDATE:20261016T210000Z"_s}));

    // In developer mode the rule can be typed, and is saved as typed.
    m_settings->setDeveloperMode(true);
    QQuickItem *raw = nullptr;
    QTRY_VERIFY((raw = find(m_window->contentItem(), "Field", "placeholderText",
                            u"RRULE:FREQ=WEEKLY;BYDAY=MO"_s)));
    const QStringList typed{u"RRULE:FREQ=WEEKLY;WKST=SU;BYDAY=FR"_s, u"EXDATE:20261023T210000Z"_s};
    raw->setProperty("text", typed.join(u' '));
    QMetaObject::invokeMethod(raw, "editingFinished");
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(), typed);
    // What is not a rule is put back rather than saved.
    raw->setProperty("text", u"FREQ=DAILY"_s);
    QMetaObject::invokeMethod(raw, "editingFinished");
    QCOMPARE(raw->property("text").toString(), typed.join(u' '));
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(), typed);
    // A change in the form after typing keeps the typed deleted day.
    QVERIFY(QMetaObject::invokeMethod(form, "setCustom", Q_ARG(QVariant, everyTwo)));
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             (QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=FR;WKST=SU"_s,
                          u"EXDATE:20261023T210000Z"_s}));

    // A series moved a day later moves its rule's days with it.
    own.insert(u"recurrence"_s, QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2"_s});
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, own)));
    form->setProperty("startDay", form->property("startDay").toDateTime().addDays(1));
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=SA"_s});

    // So does one made custom here before the move.
    own.insert(u"recurrence"_s, QStringList{u"RRULE:FREQ=WEEKLY;BYDAY=FR"_s});
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, own)));
    QCOMPARE(form->property("repeat").toString(), u"weekly"_s);
    QVERIFY(QMetaObject::invokeMethod(form, "startCustom"));
    QVERIFY(QMetaObject::invokeMethod(form, "setCustom", Q_ARG(QVariant, everyTwo)));
    form->setProperty("startDay", form->property("startDay").toDateTime().addDays(1));
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=SA"_s});
    // The form shows the day it saves, and picking another day adds just that one.
    QCOMPARE(form->property("custom").toMap().value(u"weekdays"_s).toList(), QVariantList{6});
    const QVariant saturdayAndSunday = QVariantMap{{u"weekdays"_s, QVariantList{6, 7}}};
    QVERIFY(QMetaObject::invokeMethod(form, "setCustom", Q_ARG(QVariant, saturdayAndSunday)));
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=SA,SU"_s});

    // A monthly rule's day follows the start too, on the button as well.
    own.insert(u"recurrence"_s, QStringList{u"RRULE:FREQ=MONTHLY;INTERVAL=2;BYMONTHDAY=9"_s});
    QVERIFY(QMetaObject::invokeMethod(form, "load", Q_ARG(QVariant, own)));
    QCOMPARE(form->property("repeat").toString(), u"custom"_s);
    form->setProperty("startDay", form->property("startDay").toDateTime().addDays(1));
    QCOMPARE(form->property("customLines").toStringList(),
             QStringList{u"RRULE:FREQ=MONTHLY;INTERVAL=2;BYMONTHDAY=10"_s});
    QTRY_VERIFY(
        find(m_window->contentItem(), "StickerButton", "text", u"Every 2 months on day 10"_s));

    // Switched to weekly, the form holds the start's day, which is what it saves.
    const QVariant weekly = QVariantMap{{u"frequency"_s, u"weekly"_s}};
    QVERIFY(QMetaObject::invokeMethod(form, "setCustom", Q_ARG(QVariant, weekly)));
    QCOMPARE(form->property("custom").toMap().value(u"weekdays"_s).toList(), QVariantList{6});
    QCOMPARE(changes(u"all"_s).value(u"recurrence"_s).toStringList(),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=SA"_s});
}

void TestEventEdit::aCalendarLinkOpensItsSubscription()
{
    // As a browser hands one over, or one is dropped on the window.
    const QVariantList urls{QUrl(u"webcal://example.com/holidays.ics"_s)};
    QMetaObject::invokeMethod(m_window, "openFiles", Q_ARG(QVariant, QVariant(urls)));
    const auto dialog = [this]() -> QObject * {
        for (QObject *o : m_window->findChildren<QObject *>()) {
            if (QString::fromLatin1(o->metaObject()->className()).startsWith(u"SubscribeDialog"))
                return o;
        }
        return nullptr;
    };
    QTRY_VERIFY(dialog());
    QCOMPARE(dialog()->property("link").toString(), u"webcal://example.com/holidays.ics"_s);
    QTRY_VERIFY(dialog()->property("opened").toBool());
}

QTEST_MAIN(TestEventEdit)
#include "tst_eventedit.moc"
