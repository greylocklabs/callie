#include "callie/Repeat.h"

#include <QTest>

using namespace callie;
using namespace Qt::StringLiterals;

class TestRepeat : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void customReadsWhatTheFormCanSay();
    void customLeavesOtherRulesAlone();
    void customWritesItsRule();
    void customInWords();
    void customMovesWithItsStart();
    void choicesBecomeRules();
    void rulesAreReadBack();
    void choicesInWords();
    void parsesTypedRepeats();
    void findsTheDayARepeatNames();
};

void TestRepeat::customMovesWithItsStart()
{
    Repeat::Custom c;
    c.weekdays = {1, 7}; // Monday and Sunday
    QCOMPARE(Repeat::shifted(c, 1).weekdays, (QList<int>{1, 2}));
    QCOMPARE(Repeat::shifted(c, -8).weekdays, (QList<int>{6, 7}));
    // Kept for any rule, ready for when it turns weekly.
    c.frequency = u"monthly"_s;
    QCOMPARE(Repeat::shifted(c, 1).weekdays, (QList<int>{1, 2}));
}

void TestRepeat::choicesBecomeRules()
{
    const QDate tuesday(2026, 10, 13); // the second Tuesday of October
    QVERIFY(Repeat::rule(u"none"_s, tuesday).isEmpty());
    QCOMPARE(Repeat::rule(u"weekly"_s, tuesday), QStringList{u"RRULE:FREQ=WEEKLY;BYDAY=TU"_s});
    QCOMPARE(Repeat::rule(u"monthly"_s, tuesday),
             QStringList{u"RRULE:FREQ=MONTHLY;BYMONTHDAY=13"_s});
    QCOMPARE(Repeat::rule(u"monthlyWeekday"_s, tuesday),
             QStringList{u"RRULE:FREQ=MONTHLY;BYDAY=2TU"_s});
    // The last Tuesday is the last, whichever number it is.
    QCOMPARE(Repeat::rule(u"monthlyWeekday"_s, QDate(2026, 10, 27)),
             QStringList{u"RRULE:FREQ=MONTHLY;BYDAY=-1TU"_s});
    QCOMPARE(Repeat::rule(u"weekdays"_s, tuesday),
             QStringList{u"RRULE:FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR"_s});
}

void TestRepeat::rulesAreReadBack()
{
    const QDate tuesday(2026, 10, 13);
    for (const QString &choice : Repeat::choices())
        QCOMPARE(Repeat::choiceOf(Repeat::rule(choice, tuesday), tuesday), choice);
    QCOMPARE(Repeat::choiceOf({u"RRULE:FREQ=WEEKLY"_s}, tuesday), u"weekly"_s);
    QCOMPARE(Repeat::choiceOf({u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=TU"_s}, tuesday), u"custom"_s);
    // A rule read from another day is not that day's choice.
    QCOMPARE(Repeat::choiceOf(Repeat::rule(u"weekly"_s, tuesday), tuesday.addDays(1)), u"custom"_s);
}

void TestRepeat::choicesInWords()
{
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    const QDate tuesday(2026, 10, 13);
    QCOMPARE(Repeat::describe(u"weekly"_s, tuesday), u"Weekly on Tuesday"_s);
    QCOMPARE(Repeat::describe(u"monthlyWeekday"_s, tuesday), u"Monthly on the second Tuesday"_s);
    QCOMPARE(Repeat::describe(u"monthlyWeekday"_s, QDate(2026, 10, 27)),
             u"Monthly on the last Tuesday"_s);
    QCOMPARE(Repeat::describe(u"yearly"_s, tuesday), u"Yearly on October 13"_s);
}

void TestRepeat::customReadsWhatTheFormCanSay()
{
    // Wednesday 7 October 2026, the first Wednesday of the month.
    const QDate start(2026, 10, 7);
    const QTimeZone york("America/New_York");
    const auto read = [&](const char *line) {
        return Repeat::custom({QString::fromLatin1(line)}, start, york);
    };
    Repeat::Custom weekly;
    weekly.interval = 2;
    weekly.weekdays = {1, 3};
    QCOMPARE(*read("RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=WE,MO"), weekly);

    Repeat::Custom monthly;
    monthly.frequency = u"monthly"_s;
    monthly.onWeekday = true;
    monthly.count = 6;
    QCOMPARE(*read("RRULE:FREQ=MONTHLY;BYDAY=1WE;COUNT=6"), monthly);

    // A UTC until is the day it falls on in the event's zone.
    const auto daily = read("RRULE:FREQ=DAILY;UNTIL=20261201T035959Z");
    QVERIFY(daily);
    QCOMPARE(daily->frequency, u"daily"_s);
    QCOMPARE(daily->until, QDate(2026, 11, 30));
    QCOMPARE(read("RRULE:FREQ=YEARLY;UNTIL=20301007")->until, QDate(2030, 10, 7));
    // Weekly with no days is on the start's own.
    QCOMPARE(read("RRULE:FREQ=WEEKLY")->weekdays, QList<int>{3});
    // Lines other than the rule, such as deleted days, do not stop it.
    QVERIFY(Repeat::custom({u"RRULE:FREQ=DAILY"_s, u"EXDATE:20261009T133000Z"_s}, start, york));
    // The start's own month and day restate a yearly rule.
    QCOMPARE(read("RRULE:FREQ=YEARLY;BYMONTH=10;BYMONTHDAY=7")->frequency, u"yearly"_s);
    // A week starting on Sunday is kept, since it moves which weeks count.
    const auto sundays = read("RRULE:FREQ=WEEKLY;INTERVAL=2;WKST=SU;BYDAY=SU,MO");
    QVERIFY(sundays);
    QCOMPARE(sundays->weekStart, u"SU"_s);
    QCOMPARE(Repeat::rule(*sundays, start, false, york),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,SU;WKST=SU"_s});
    QVERIFY(read("RRULE:FREQ=WEEKLY;WKST=MO;BYDAY=MO")->weekStart.isEmpty());
}

void TestRepeat::customLeavesOtherRulesAlone()
{
    const QDate start(2026, 10, 7);
    const QTimeZone york("America/New_York");
    for (const char *line :
         {"RRULE:FREQ=MONTHLY;BYMONTHDAY=1,15", "RRULE:FREQ=MONTHLY;BYDAY=3WE",
          "RRULE:FREQ=WEEKLY;BYHOUR=9", "RRULE:FREQ=HOURLY",
          "RRULE:FREQ=DAILY;COUNT=3;UNTIL=20261201", "RRULE:FREQ=YEARLY;BYMONTH=3",
          // Filters that only look like the start's own month or day.
          "RRULE:FREQ=DAILY;BYMONTH=10", "RRULE:FREQ=MONTHLY;BYMONTH=10",
          "RRULE:FREQ=DAILY;BYMONTHDAY=7", "RRULE:FREQ=WEEKLY;BYMONTHDAY=1,15",
          "RRULE:FREQ=WEEKLY;WKST=XX", "RRULE:FREQ=YEARLY;BYMONTHDAY=7"})
        QVERIFY2(!Repeat::custom({QString::fromLatin1(line)}, start, york), line);
    QVERIFY(!Repeat::custom({}, start, york));
}

void TestRepeat::customWritesItsRule()
{
    const QDate start(2026, 10, 7);
    const QTimeZone york("America/New_York");
    Repeat::Custom c;
    c.interval = 2;
    c.weekdays = {5, 1};
    c.until = QDate(2026, 12, 1);
    // The whole last day, in the event's zone.
    QCOMPARE(Repeat::rule(c, start, false, york),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,FR;UNTIL=20261202T045959Z"_s});
    QCOMPARE(Repeat::rule(c, start, true, york),
             QStringList{u"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,FR;UNTIL=20261201"_s});
    Repeat::Custom monthly;
    monthly.frequency = u"monthly"_s;
    monthly.count = 3;
    QCOMPARE(Repeat::rule(monthly, start, false, york),
             QStringList{u"RRULE:FREQ=MONTHLY;BYMONTHDAY=7;COUNT=3"_s});
    // What it writes, it reads back the same, its days in order.
    c.weekdays = {1, 5};
    QCOMPARE(*Repeat::custom(Repeat::rule(c, start, false, york), start, york), c);
}

void TestRepeat::customInWords()
{
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    const QDate start(2026, 10, 7);
    Repeat::Custom c;
    c.interval = 2;
    c.weekdays = {1, 3, 5};
    c.count = 5;
    QCOMPARE(Repeat::describe(c, start),
             u"Every 2 weeks on Monday, Wednesday and Friday, 5 times"_s);
    Repeat::Custom monthly;
    monthly.frequency = u"monthly"_s;
    monthly.onWeekday = true;
    monthly.until = QDate(2027, 3, 3);
    QCOMPARE(Repeat::describe(monthly, start),
             u"Monthly on the first Wednesday, until Mar 3, 2027"_s);
}

void TestRepeat::findsTheDayARepeatNames()
{
    const auto restore = qScopeGuard([was = QLocale()] { QLocale::setDefault(was); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    // A Monday.
    const QDate start(2026, 12, 21);
    QCOMPARE(Repeat::dayFor(u"Monthly on day 26"_s, start), QDate(2026, 12, 26));
    QCOMPARE(Repeat::dayFor(u"monthly on the 26th"_s, start), QDate(2026, 12, 26));
    QCOMPARE(Repeat::dayFor(u"monthly on the 5th, 6 times"_s, start), QDate(2027, 1, 5));
    QCOMPARE(Repeat::dayFor(u"every 2 months on the second tuesday"_s, start), QDate(2027, 1, 12));
    QCOMPARE(Repeat::dayFor(u"Monthly on the last Monday"_s, start), QDate(2026, 12, 28));
    // The fourth Monday, which is also the last.
    QCOMPARE(Repeat::dayFor(u"monthly on the fourth monday"_s, start), QDate(2026, 12, 28));
    QVERIFY(Repeat::parse(u"monthly on the fourth monday"_s, QDate(2026, 12, 28)));
    QCOMPARE(Repeat::dayFor(u"yearly on march 3"_s, start), QDate(2027, 3, 3));
    QCOMPARE(Repeat::dayFor(u"Yearly on February 29"_s, start), QDate(2028, 2, 29));
    // Its own day, no day, a week's days or no repeat at all leave it where it is.
    for (const QString &text : {u"monthly on day 21"_s, u"monthly"_s, u"weekly on tue thu"_s,
                                u"daily"_s, u"fortnightly"_s, u"monthly on day 40"_s})
        QCOMPARE(Repeat::dayFor(text, start), start);

    // Moved there, each reads as a repeat on its start's own day.
    QCOMPARE(Repeat::parse(u"monthly on the 26th"_s, QDate(2026, 12, 26)),
             Repeat::parse(u"monthly"_s, QDate(2026, 12, 26)));
    QVERIFY(Repeat::parse(u"Yearly on December 21"_s, start));
    QVERIFY(!Repeat::parse(u"Yearly on December 22"_s, start));
}

void TestRepeat::parsesTypedRepeats()
{
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    // A Wednesday, the first of its month.
    const QDate start(2026, 10, 7);
    std::optional<Repeat::Custom> c =
        Repeat::parse(u"every 2 weeks on mon wed until 2027-03-01"_s, start);
    QVERIFY(c);
    QCOMPARE(c->frequency, u"weekly"_s);
    QCOMPARE(c->interval, 2);
    QCOMPARE(c->weekdays, (QList<int>{1, 3}));
    QCOMPARE(c->until, QDate(2027, 3, 1));

    // What describe() writes reads back as it was.
    Repeat::Custom written;
    written.interval = 2;
    written.weekdays = {1, 3, 5};
    written.count = 5;
    QCOMPARE(Repeat::parse(Repeat::describe(written, start), start), written);
    Repeat::Custom monthly;
    monthly.frequency = u"monthly"_s;
    monthly.onWeekday = true;
    monthly.until = QDate(2027, 3, 3);
    QCOMPARE(Repeat::parse(Repeat::describe(monthly, start), start), monthly);
    monthly.onWeekday = false;
    QCOMPARE(Repeat::parse(Repeat::describe(monthly, start), start), monthly);

    c = Repeat::parse(u"Every 3 days, 10 times"_s, start);
    QVERIFY(c);
    QCOMPARE(c->frequency, u"daily"_s);
    QCOMPARE(c->interval, 3);
    QCOMPARE(c->count, 10);
    QCOMPARE(Repeat::parse(u"yearly"_s, start)->frequency, u"yearly"_s);
    QCOMPARE(Repeat::parse(u"every month"_s, start)->frequency, u"monthly"_s);
    // On its own weekday alone is plain weekly.
    QVERIFY(Repeat::parse(u"weekly on wednesday"_s, start)->weekdays.isEmpty());

    // What the form cannot say, or words it cannot read, are not taken.
    for (const QString &wrong :
         {u"fortnightly"_s, u"every 0 weeks"_s, u"weekly on someday"_s, u"monthly on day 14"_s,
          u"monthly on the second wednesday"_s, u"daily until whenever"_s, u"daily on monday"_s,
          u"daily, 0 times"_s, u"daily, 99999999999 times"_s})
        QVERIFY2(!Repeat::parse(wrong, start), qPrintable(wrong));
}

QTEST_GUILESS_MAIN(TestRepeat)
#include "tst_repeat.moc"
