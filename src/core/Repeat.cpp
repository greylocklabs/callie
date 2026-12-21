#include "callie/Repeat.h"

#include <QCoreApplication>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace callie::Repeat {

namespace {

const char *const kDays[] = {"MO", "TU", "WE", "TH", "FR", "SA", "SU"};

QString dayCode(QDate date)
{
    return QString::fromLatin1(kDays[date.dayOfWeek() - 1]);
}

// Which of its kind in the month the day is: 1 for the first Tuesday, and
// -1 for the last, which every month has.
int weekOfMonth(QDate date)
{
    if (date.addDays(7).month() != date.month())
        return -1;
    return (date.day() - 1) / 7 + 1;
}

// Names the words' context for lupdate as well as for the lookup.
struct Words
{
    Q_DECLARE_TR_FUNCTIONS(Repeat)
};

} // namespace

QStringList choices()
{
    return {u"none"_s,    u"daily"_s,          u"weekdays"_s, u"weekly"_s,
            u"monthly"_s, u"monthlyWeekday"_s, u"yearly"_s};
}

QStringList rule(const QString &choice, QDate start)
{
    QString line;
    if (choice == u"daily")
        line = u"FREQ=DAILY"_s;
    else if (choice == u"weekdays")
        line = u"FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR"_s;
    else if (choice == u"weekly")
        line = u"FREQ=WEEKLY;BYDAY="_s + dayCode(start);
    else if (choice == u"monthly")
        line = u"FREQ=MONTHLY;BYMONTHDAY="_s + QString::number(start.day());
    else if (choice == u"monthlyWeekday")
        line = u"FREQ=MONTHLY;BYDAY="_s + QString::number(weekOfMonth(start)) + dayCode(start);
    else if (choice == u"yearly")
        line = u"FREQ=YEARLY"_s;
    else
        return {};
    return {u"RRULE:"_s + line};
}

QString choiceOf(const QStringList &recurrence, QDate start)
{
    if (recurrence.isEmpty())
        return u"none"_s;
    for (const QString &choice : choices()) {
        if (choice != u"none" && rule(choice, start) == recurrence)
            return choice;
    }
    // Google writes plain weekly and yearly rules without the day.
    if (recurrence == QStringList{u"RRULE:FREQ=WEEKLY"_s})
        return u"weekly"_s;
    return u"custom"_s;
}

QString describe(const QString &choice, QDate start)
{
    const QLocale locale;
    const QString weekday = locale.dayName(start.dayOfWeek());
    if (choice == u"none")
        return Words::tr("Does not repeat");
    if (choice == u"daily")
        return Words::tr("Daily");
    if (choice == u"weekdays")
        return Words::tr("Every weekday");
    if (choice == u"weekly")
        return Words::tr("Weekly on %1").arg(weekday);
    if (choice == u"monthly")
        return Words::tr("Monthly on day %1").arg(start.day());
    if (choice == u"monthlyWeekday") {
        static const char *const kWhich[] = {
            QT_TRANSLATE_NOOP("Repeat", "first"), QT_TRANSLATE_NOOP("Repeat", "second"),
            QT_TRANSLATE_NOOP("Repeat", "third"), QT_TRANSLATE_NOOP("Repeat", "fourth")};
        const int week = weekOfMonth(start);
        const QString which = week < 0 ? Words::tr("last") : Words::tr(kWhich[week - 1]);
        return Words::tr("Monthly on the %1 %2").arg(which, weekday);
    }
    if (choice == u"yearly")
        return Words::tr("Yearly on %1").arg(locale.toString(start, u"MMMM d"_s));
    return Words::tr("Custom");
}

namespace {

int dayFromCode(const QString &code)
{
    for (int day = 1; day <= 7; ++day) {
        if (code == QLatin1StringView(kDays[day - 1]))
            return day;
    }
    return 0;
}

} // namespace

std::optional<Custom> custom(const QStringList &recurrence, QDate start, const QTimeZone &zone)
{
    QString rrule;
    for (const QString &line : recurrence) {
        if (!line.startsWith(u"RRULE:"_s, Qt::CaseInsensitive))
            continue;
        // Two rules cannot be said in one form.
        if (!rrule.isEmpty())
            return std::nullopt;
        rrule = line.mid(6);
    }
    if (rrule.isEmpty())
        return std::nullopt;

    Custom c;
    QString byDay;
    QString byMonthDay;
    QString byMonth;
    for (const QString &part : rrule.split(u';', Qt::SkipEmptyParts)) {
        const QString name = part.section(u'=', 0, 0).toUpper();
        const QString value = part.section(u'=', 1);
        if (name == u"FREQ") {
            static const QStringList kFrequencies = {u"DAILY"_s, u"WEEKLY"_s, u"MONTHLY"_s,
                                                     u"YEARLY"_s};
            if (!kFrequencies.contains(value.toUpper()))
                return std::nullopt;
            c.frequency = value.toLower();
        } else if (name == u"INTERVAL") {
            c.interval = value.toInt();
            if (c.interval < 1)
                return std::nullopt;
        } else if (name == u"COUNT") {
            c.count = value.toInt();
            if (c.count < 1)
                return std::nullopt;
        } else if (name == u"UNTIL") {
            if (value.size() == 8) {
                c.until = QDate::fromString(value, u"yyyyMMdd"_s);
            } else {
                QDateTime until = QDateTime::fromString(value.chopped(value.endsWith(u'Z')),
                                                        u"yyyyMMdd'T'HHmmss"_s);
                until.setTimeZone(value.endsWith(u'Z') ? QTimeZone::UTC : zone);
                c.until = until.toTimeZone(zone).date();
            }
            if (!c.until.isValid())
                return std::nullopt;
        } else if (name == u"BYDAY") {
            byDay = value.toUpper();
        } else if (name == u"BYMONTHDAY") {
            byMonthDay = value;
        } else if (name == u"BYMONTH") {
            byMonth = value;
        } else if (name == u"WKST") {
            if (dayFromCode(value.toUpper()) == 0)
                return std::nullopt;
            if (value.toUpper() != u"MO")
                c.weekStart = value.toUpper();
        } else {
            return std::nullopt;
        }
    }

    // A month or a day of the month only restates the start where the rule
    // already falls in it: a yearly rule's month, a monthly one's day, or a
    // yearly one's day with its month (alone, the day is in every month).
    if (!byMonth.isEmpty() && (c.frequency != u"yearly" || byMonth.toInt() != start.month()))
        return std::nullopt;
    if (!byMonthDay.isEmpty() && c.frequency != u"monthly" &&
        (c.frequency != u"yearly" || byMonth.isEmpty()))
        return std::nullopt;

    if (c.frequency == u"weekly") {
        for (const QString &code : byDay.split(u',', Qt::SkipEmptyParts)) {
            const int day = dayFromCode(code);
            if (day == 0)
                return std::nullopt;
            c.weekdays << day;
        }
        if (c.weekdays.isEmpty())
            c.weekdays << start.dayOfWeek();
        std::sort(c.weekdays.begin(), c.weekdays.end());
    } else if (c.frequency == u"monthly") {
        // Only the start's own day, or its own weekday of the month.
        if (!byDay.isEmpty()) {
            if (byDay != QString::number(weekOfMonth(start)) + dayCode(start) ||
                !byMonthDay.isEmpty())
                return std::nullopt;
            c.onWeekday = true;
        } else if (!byMonthDay.isEmpty() && byMonthDay.toInt() != start.day()) {
            return std::nullopt;
        }
    } else if (!byDay.isEmpty() || (!byMonthDay.isEmpty() && byMonthDay.toInt() != start.day())) {
        return std::nullopt;
    }
    if (c.count > 0 && c.until.isValid())
        return std::nullopt;
    return c;
}

Custom shifted(Custom custom, int days)
{
    for (int &day : custom.weekdays)
        day = ((day - 1 + days) % 7 + 7) % 7 + 1;
    std::sort(custom.weekdays.begin(), custom.weekdays.end());
    return custom;
}

QStringList rule(const Custom &c, QDate start, bool allDay, const QTimeZone &zone)
{
    QStringList parts{u"FREQ="_s + c.frequency.toUpper()};
    if (c.interval > 1)
        parts << u"INTERVAL="_s + QString::number(c.interval);
    if (c.frequency == u"weekly") {
        QList<int> days = c.weekdays;
        if (days.isEmpty())
            days << start.dayOfWeek();
        std::sort(days.begin(), days.end());
        QStringList codes;
        for (int day : days)
            codes << QString::fromLatin1(kDays[day - 1]);
        parts << u"BYDAY="_s + codes.join(u',');
        if (!c.weekStart.isEmpty())
            parts << u"WKST="_s + c.weekStart;
    } else if (c.frequency == u"monthly") {
        parts << (c.onWeekday ? u"BYDAY="_s + QString::number(weekOfMonth(start)) + dayCode(start)
                              : u"BYMONTHDAY="_s + QString::number(start.day()));
    }
    if (c.count > 0) {
        parts << u"COUNT="_s + QString::number(c.count);
    } else if (c.until.isValid()) {
        // The whole last day counts, wherever the event's own clock is.
        parts << u"UNTIL="_s + (allDay ? c.until.toString(u"yyyyMMdd"_s)
                                       : QDateTime(c.until, QTime(23, 59, 59), zone)
                                             .toUTC()
                                             .toString(u"yyyyMMdd'T'HHmmss'Z'"_s));
    }
    return {u"RRULE:"_s + parts.join(u';')};
}

QString describe(const Custom &c, QDate start)
{
    const QLocale locale;
    QString every;
    if (c.frequency == u"daily")
        every = c.interval == 1 ? Words::tr("Daily") : Words::tr("Every %1 days").arg(c.interval);
    else if (c.frequency == u"weekly")
        every = c.interval == 1 ? Words::tr("Weekly") : Words::tr("Every %1 weeks").arg(c.interval);
    else if (c.frequency == u"monthly")
        every =
            c.interval == 1 ? Words::tr("Monthly") : Words::tr("Every %1 months").arg(c.interval);
    else
        every = c.interval == 1 ? Words::tr("Yearly") : Words::tr("Every %1 years").arg(c.interval);

    QString on;
    if (c.frequency == u"weekly") {
        QStringList names;
        for (int day : c.weekdays.isEmpty() ? QList<int>{start.dayOfWeek()} : c.weekdays)
            names << locale.dayName(day);
        on = names.size() == 1
                 ? names.first()
                 : Words::tr("%1 and %2")
                       .arg(names.mid(0, names.size() - 1).join(u", "_s), names.last());
        on = Words::tr(" on %1").arg(on);
    } else if (c.frequency == u"monthly") {
        static const char *const kWhich[] = {
            QT_TRANSLATE_NOOP("Repeat", "first"), QT_TRANSLATE_NOOP("Repeat", "second"),
            QT_TRANSLATE_NOOP("Repeat", "third"), QT_TRANSLATE_NOOP("Repeat", "fourth")};
        const int week = weekOfMonth(start);
        on = c.onWeekday ? Words::tr(" on the %1 %2")
                               .arg(week < 0 ? Words::tr("last") : Words::tr(kWhich[week - 1]),
                                    locale.dayName(start.dayOfWeek()))
                         : Words::tr(" on day %1").arg(start.day());
    }

    QString ends;
    if (c.count > 0)
        ends = Words::tr(", %n times", nullptr, c.count);
    else if (c.until.isValid())
        ends = Words::tr(", until %1").arg(locale.toString(c.until, u"MMM d, yyyy"_s));
    return every + on + ends;
}

namespace {

/// The weekday `word` names, in English or the user's language, in full or cut short; 0 if none.
int weekdayNamed(const QString &word)
{
    for (const QLocale &locale : {QLocale::c(), QLocale()}) {
        for (int day = 1; day <= 7; ++day) {
            const QString name = locale.dayName(day).toLower();
            if (word == name || (word.size() >= 2 && name.startsWith(word)))
                return day;
        }
    }
    return 0;
}

QDate dateNamed(const QString &text)
{
    for (const QLocale &locale : {QLocale::c(), QLocale()}) {
        for (const QString &format : {u"yyyy-MM-dd"_s, u"MMM d, yyyy"_s, u"MMMM d, yyyy"_s,
                                      u"MMM d yyyy"_s, u"MMMM d yyyy"_s}) {
            if (const QDate date = locale.toDate(text, format); date.isValid())
                return date;
        }
    }
    return {};
}

} // namespace

namespace {

/// A repeat in words, and what follows its "on", if anything.
struct Spoken
{
    Custom custom;
    QString on;
};

std::optional<Spoken> readWords(const QString &text)
{
    QString rest = text.trimmed().toLower();
    Custom c;
    // How it ends comes last, after a comma or not.
    static const QRegularExpression times(u"[,\\s]+(?:for\\s+)?(\\d+)\\s+times?$"_s);
    static const QRegularExpression until(u"[,\\s]+until\\s+(.+)$"_s);
    if (const QRegularExpressionMatch m = times.match(rest); m.hasMatch()) {
        c.count = m.captured(1).toInt();
        // None, or more than can be counted, would leave it repeating for ever.
        if (c.count < 1)
            return std::nullopt;
        rest = rest.left(m.capturedStart()).trimmed();
    } else if (const QRegularExpressionMatch u = until.match(rest); u.hasMatch()) {
        c.until = dateNamed(u.captured(1).trimmed());
        if (!c.until.isValid())
            return std::nullopt;
        rest = rest.left(u.capturedStart()).trimmed();
    }
    // Then how often: daily, weekly, monthly, yearly, or every so many of them.
    static const QRegularExpression often(
        u"^(?:(daily|weekly|monthly|yearly)|every\\s+(?:(\\d+)\\s+)?(day|week|month|year)s?)\\b"_s);
    const QRegularExpressionMatch m = often.match(rest);
    if (!m.hasMatch())
        return std::nullopt;
    static const QHash<QString, QString> kinds = {{u"day"_s, u"daily"_s},
                                                  {u"week"_s, u"weekly"_s},
                                                  {u"month"_s, u"monthly"_s},
                                                  {u"year"_s, u"yearly"_s}};
    c.frequency = !m.captured(1).isEmpty() ? m.captured(1) : kinds.value(m.captured(3));
    c.interval = m.captured(2).isEmpty() ? 1 : m.captured(2).toInt();
    if (c.interval < 1)
        return std::nullopt;
    rest = rest.mid(m.capturedEnd()).trimmed();
    if (rest.isEmpty())
        return Spoken{c, {}};
    if (!rest.startsWith(u"on "_s))
        return std::nullopt;
    return Spoken{c, rest.mid(3).trimmed()};
}

/// The day of the month `text` names, as "day 26" or "the 26th"; 0 if none.
int monthDayNamed(const QString &text)
{
    static const QRegularExpression day(u"^(?:day|the)\\s+(\\d{1,2})(?:st|nd|rd|th)?$"_s);
    const QRegularExpressionMatch m = day.match(text);
    const int number = m.hasMatch() ? m.captured(1).toInt() : 0;
    return number >= 1 && number <= 31 ? number : 0;
}

/// Which of its weekdays in the month `text` names, as "the second tuesday": the week, -1 for
/// the last, and the weekday.
std::optional<std::pair<int, int>> monthWeekdayNamed(const QString &text)
{
    static const QRegularExpression which(u"^the\\s+(first|second|third|fourth|last)\\s+(\\S+)$"_s);
    static const QStringList kOrdinals = {u"first"_s, u"second"_s, u"third"_s, u"fourth"_s};
    const QRegularExpressionMatch w = which.match(text);
    const int weekday = w.hasMatch() ? weekdayNamed(w.captured(2)) : 0;
    if (weekday == 0)
        return std::nullopt;
    const int week = w.captured(1) == u"last" ? -1 : int(kOrdinals.indexOf(w.captured(1))) + 1;
    return std::pair{week, weekday};
}

/// Whether `day` is in `week` of its month among its weekdays: 1 for the first, -1 for the
/// last. A fourth that is also the last is both.
bool inWeek(QDate day, int week)
{
    return week < 0 ? weekOfMonth(day) < 0 : (day.day() - 1) / 7 + 1 == week;
}

/// The month and day `text` names, as "december 21" or "dec 21", in a leap year; invalid if
/// none.
QDate yearDayNamed(const QString &text)
{
    for (const QLocale &locale : {QLocale::c(), QLocale()}) {
        for (const QString &format : {u"MMMM d yyyy"_s, u"MMM d yyyy"_s}) {
            if (const QDate date = locale.toDate(text + u" 2000"_s, format); date.isValid())
                return date;
        }
    }
    return {};
}

} // namespace

std::optional<Custom> parse(const QString &text, QDate start)
{
    const std::optional<Spoken> words = readWords(text);
    if (!words)
        return std::nullopt;
    Custom c = words->custom;
    const QString &rest = words->on;
    if (rest.isEmpty())
        return c;
    if (c.frequency == u"weekly") {
        for (const QString &word : rest.split(
                 QRegularExpression(u"[,\\s]+(?:and\\s+)?|\\s+and\\s+"_s), Qt::SkipEmptyParts)) {
            const int day = weekdayNamed(word);
            if (day == 0)
                return std::nullopt;
            if (!c.weekdays.contains(day))
                c.weekdays.append(day);
        }
        std::ranges::sort(c.weekdays);
        // On its own day alone says no more than weekly.
        if (c.weekdays == QList<int>{start.dayOfWeek()})
            c.weekdays.clear();
        return c;
    }
    // A month's or a year's repeat falls on the start's own day, which dayFor() moves it to.
    if (c.frequency == u"monthly") {
        if (const int day = monthDayNamed(rest))
            return day == start.day() ? std::optional(c) : std::nullopt;
        if (const auto place = monthWeekdayNamed(rest)) {
            if (!inWeek(start, place->first) || place->second != start.dayOfWeek())
                return std::nullopt;
            c.onWeekday = true;
            return c;
        }
    }
    if (c.frequency == u"yearly") {
        if (const QDate day = yearDayNamed(rest); day.isValid())
            return day.month() == start.month() && day.day() == start.day() ? std::optional(c)
                                                                            : std::nullopt;
    }
    return std::nullopt;
}

QDate dayFor(const QString &text, QDate start)
{
    const std::optional<Spoken> words = readWords(text);
    if (!words || words->on.isEmpty())
        return start;
    const QString &frequency = words->custom.frequency;
    // Eight years reach the next February 29th.
    const auto first = [start](const auto &matches) {
        for (QDate day = start; day <= start.addYears(8); day = day.addDays(1)) {
            if (matches(day))
                return day;
        }
        return start;
    };
    if (frequency == u"monthly") {
        if (const int number = monthDayNamed(words->on))
            return first([number](QDate day) { return day.day() == number; });
        if (const auto place = monthWeekdayNamed(words->on))
            return first([place](QDate day) {
                return inWeek(day, place->first) && day.dayOfWeek() == place->second;
            });
    }
    if (frequency == u"yearly") {
        if (const QDate named = yearDayNamed(words->on); named.isValid())
            return first([named](QDate day) {
                return day.month() == named.month() && day.day() == named.day();
            });
    }
    return start;
}

} // namespace callie::Repeat
