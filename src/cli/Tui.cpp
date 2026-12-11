#include "Tui.h"

#include "TuiState.h"
#include "greylock/cli/Palette.h"

#include "callie/KeyActions.h"
#include "callie/Settings.h"
#include "callie/Times.h"

#include <QCoreApplication>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <cstdio>

#include <fcntl.h>
#include <unistd.h>

#include <ftxui/component/component.hpp>
#include <ftxui/component/loop.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>
#include <ftxui/screen/string.hpp>
#include <ftxui/screen/terminal.hpp>

using namespace Qt::StringLiterals;

namespace callie::cli {

namespace {

using ftxui::Element;
using ftxui::Elements;

ftxui::Color rgb(const QColor &color)
{
    return ftxui::Color::RGB(uint8_t(color.red()), uint8_t(color.green()), uint8_t(color.blue()));
}

Element label(const QString &text)
{
    return ftxui::text(text.toStdString());
}

/// What the TUI draws with: the theme, and the times as the user reads them.
struct Look
{
    const Palette &palette;
    const Settings &settings;
    /// The terminal's width and height, in cells.
    int width = 80;
    int height = 24;
    const greylock::ThemeSpec::Colors &c = palette.colors();
};

QString when(const Event &event, const Look &look)
{
    if (event.allDay)
        return QObject::tr("all day");
    return QObject::tr("%1 to %2")
        .arg(look.settings.times()->time(event.start), look.settings.times()->time(event.end));
}

/// An event as a sticker, in its calendar's colors as the app draws it: hollow
/// until answered, struck through when declined.
Element sticker(const Event &event, const QString &text, const Look &look)
{
    using namespace ftxui;
    const QColor fill = look.palette.fill(event.color);
    Element body = label(u' ' + text + u' ');
    if (event.responseStatus == u"needsAction")
        body = body | color(rgb(look.palette.onPage(event.color))) | bold;
    else
        body = body | color(rgb(look.palette.ink(event.color))) | bgcolor(rgb(fill));
    if (event.declined)
        body = body | strikethrough;
    return body;
}

/// The marker beside the selected event.
Element marker(bool selected, const Look &look)
{
    using namespace ftxui;
    return selected ? text("▌") | color(rgb(look.c.accent)) : text(" ");
}

/// The widest of the events' times, so they line up.
int timeWidth(const TuiState &state, const Look &look)
{
    qsizetype widest = 0;
    for (const Event &event : state.events())
        widest = std::max(widest, when(event, look).size());
    return int(widest) + 2;
}

/// How many terminal cells `text` takes: two for wide characters, as emoji and CJK.
int cells(const QString &text)
{
    return ftxui::string_width(text.toStdString());
}

/// `text` in at most `width` cells, cut off with "..." when it does not fit.
QString fitted(const QString &text, int width)
{
    if (cells(text) <= width)
        return text;
    if (width <= 3)
        return QString(std::max(0, width), u'.');
    // Whole characters, a surrogate pair kept together, while they and the dots fit.
    QString kept;
    int used = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const qsizetype length = text.at(i).isHighSurrogate() && i + 1 < text.size() ? 2 : 1;
        const QString character = text.mid(i, length);
        const int wide = cells(character);
        if (used + wide > width - 3)
            break;
        kept += character;
        used += wide;
        i += length - 1;
    }
    return kept + u"..."_s;
}

Element eventRow(const TuiState &state, int index, int timeColumn, const Look &look)
{
    using namespace ftxui;
    const Event &event = state.events().at(index);
    const bool selected = index == state.selected();
    // Each part sized here rather than left for the layout to squeeze, so nothing moves as the
    // selection passes: the title first, then the place in what room is left, each cut with "...".
    // The page keeps a cell either side, the marker one more.
    const int room = std::max(0, look.width - 3 - timeColumn);
    const QString title = fitted(event.summary, std::max(0, room - 2));
    const int left = room - cells(title) - 2;
    const QString where = selected && !event.location.isEmpty() && left > 5
                              ? u"  "_s + fitted(event.location, left - 2)
                              : QString();
    Element row =
        hbox({marker(selected, look),
              label(when(event, look).leftJustified(timeColumn)) | color(rgb(look.c.textMuted)),
              sticker(event, title, look), label(where) | color(rgb(look.c.textFaint)), filler()});
    if (event.end <= state.now())
        row = row | dim;
    return selected ? row | focus : row;
}

QString dayHeading(QDate day, const TuiState &state)
{
    const QString name = QLocale().toString(day, u"dddd, MMMM d"_s);
    return day == state.today() ? QObject::tr("Today, %1").arg(name) : name;
}

Element empty(const QString &text, const Look &look)
{
    using namespace ftxui;
    return label(u"  "_s + text) | color(rgb(look.c.textFaint));
}

Element dayView(const TuiState &state, const Look &look)
{
    Elements rows;
    const int timeColumn = timeWidth(state, look);
    for (int i = 0; i < state.events().size(); ++i)
        rows.push_back(eventRow(state, i, timeColumn, look));
    if (rows.empty())
        rows.push_back(empty(QObject::tr("Nothing on this day."), look));
    return ftxui::vbox(std::move(rows));
}

Element agendaView(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    Elements rows;
    QDate current;
    const int timeColumn = timeWidth(state, look);
    for (int i = 0; i < state.events().size(); ++i) {
        const QDate day = state.dayOf(state.events().at(i));
        if (day != current) {
            current = day;
            if (!rows.empty())
                rows.push_back(text(""));
            rows.push_back(label(dayHeading(day, state)) | bold |
                           color(rgb(day == state.today() ? look.c.accent : look.c.text)));
        }
        rows.push_back(eventRow(state, i, timeColumn, look));
    }
    if (rows.empty())
        rows.push_back(
            empty(QObject::tr("Nothing in the next %n days.", nullptr, state.rangeDays()), look));
    return vbox(std::move(rows));
}

Element weekView(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    // Seven equal columns, whatever their events hold, between six rules and the margins.
    const int column = std::max(4, (look.width - 2 - 6) / 7);
    Elements names;
    Elements columns;
    for (int d = 0; d < 7; ++d) {
        const QDate day = state.rangeStart().addDays(d);
        const bool today = day == state.today();
        names.push_back(label(QLocale().toString(day, u"ddd d"_s)) | bold |
                        color(rgb(today ? look.c.accent : look.c.textMuted)) |
                        size(WIDTH, EQUAL, column));
        if (d < 6)
            names.push_back(text(" "));
        Elements cells;
        for (int i = 0; i < state.events().size(); ++i) {
            const Event &event = state.events().at(i);
            if (state.dayOf(event) != day)
                continue;
            const QString time =
                event.allDay ? QString() : look.settings.times()->time(event.start) + u' ';
            Element cell = hbox({marker(i == state.selected(), look),
                                 sticker(event, time + event.summary, look) | flex});
            if (event.end <= state.now())
                cell = cell | dim;
            cells.push_back(i == state.selected() ? cell | focus : cell);
        }
        columns.push_back(vbox(std::move(cells)) | size(WIDTH, EQUAL, column));
        if (d < 6)
            columns.push_back(separatorLight() | color(rgb(look.c.hairline)));
    }
    // The days' names stay at the top as their events scroll under them.
    return vbox({hbox(std::move(names)), hbox(std::move(columns)) | yframe | flex});
}

/// The day, or the week's days side by side, as half hours from the earliest event or eight to
/// the latest or six: each event where its times put it, beside those it overlaps, free time
/// left blank, and a line across today at the time it is.
Element gridView(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const Times &times = *look.settings.times();
    const int days = state.rangeDays();
    constexpr int kTimeColumn = 7;
    const int column = std::max(6, (look.width - 2 - kTimeColumn - (days - 1)) / days);

    // The hours shown: at least eight to six, and whatever the events need beyond.
    int first = 8 * 60, last = 18 * 60;
    for (const Event &event : state.events()) {
        if (event.allDay)
            continue;
        first = std::min(first, state.startMinute(event) / 60 * 60);
        const int end = state.dayOf(event) == times.date(event.end).date()
                            ? times.minutesIntoDay(event.end)
                            : 24 * 60;
        last = std::max(last, (end + 59) / 60 * 60);
    }
    const int rows = (last - first) / 30;

    // Each day's timed events in lanes, a later one beside any it overlaps.
    struct Placed
    {
        int index, lane, from, to;
    };
    QList<QList<Placed>> placed(days);
    QList<int> lanes(days, 1);
    Elements allDay;
    allDay.push_back(text(QString(kTimeColumn, u' ').toStdString()));
    for (int d = 0; d < days; ++d) {
        const QDate day = state.rangeStart().addDays(d);
        Elements top;
        QList<int> laneEnds;
        for (int i = 0; i < state.events().size(); ++i) {
            const Event &event = state.events().at(i);
            if (state.dayOf(event) != day)
                continue;
            if (event.allDay) {
                top.push_back(hbox({marker(i == state.selected(), look),
                                    sticker(event, event.summary, look) | flex}));
                continue;
            }
            const int from = (state.startMinute(event) - first) / 30;
            const int to =
                times.date(event.end).date() == day
                    ? std::max(from + 1, (times.minutesIntoDay(event.end) - first + 29) / 30)
                    : rows;
            int lane = 0;
            while (lane < laneEnds.size() && laneEnds.at(lane) > from)
                ++lane;
            if (lane == laneEnds.size())
                laneEnds.append(to);
            else
                laneEnds[lane] = to;
            placed[d].append({i, lane, from, to});
        }
        lanes[d] = std::max(1, int(laneEnds.size()));
        if (top.empty())
            top.push_back(text(""));
        allDay.push_back(vbox(std::move(top)) | size(WIDTH, EQUAL, column));
        if (d < days - 1)
            allDay.push_back(text(" "));
    }

    Elements lines;
    if (days > 1) {
        Elements names;
        names.push_back(text(QString(kTimeColumn, u' ').toStdString()));
        for (int d = 0; d < days; ++d) {
            const QDate day = state.rangeStart().addDays(d);
            names.push_back(label(QLocale().toString(day, u"ddd d"_s)) | bold |
                            color(rgb(day == state.today() ? look.c.accent : look.c.textMuted)) |
                            size(WIDTH, EQUAL, column));
            if (d < days - 1)
                names.push_back(text(" "));
        }
        lines.push_back(hbox(std::move(names)));
    }
    lines.push_back(hbox(std::move(allDay)));
    lines.push_back(separatorLight() | color(rgb(look.c.hairline)));
    // The days and their all-day events stay at the top as the hours scroll under them.
    Element pinned = vbox(std::move(lines));
    lines = {};

    const QDateTime now = state.now();
    for (int r = 0; r < rows; ++r) {
        const int minute = first + r * 30;
        Elements row;
        // The hour on its first half hour.
        row.push_back((minute % 60 == 0 ? label(times.hour(minute / 60)) : text("")) |
                      color(rgb(look.c.textMuted)) | size(WIDTH, EQUAL, kTimeColumn));
        for (int d = 0; d < days; ++d) {
            const QDate day = state.rangeStart().addDays(d);
            const bool nowHere = day == state.today() && times.minutesIntoDay(now) >= minute &&
                                 times.minutesIntoDay(now) < minute + 30;
            const int laneWidth = std::max(2, column / lanes.at(d));
            Elements cells;
            for (int lane = 0; lane < lanes.at(d); ++lane) {
                Element cell = nowHere ? text(QString(laneWidth, u'─').toStdString()) |
                                             color(rgb(look.c.accent))
                                       : text("");
                for (const Placed &p : placed.at(d)) {
                    if (p.lane != lane || r < p.from || r >= p.to)
                        continue;
                    const Event &event = state.events().at(p.index);
                    const bool selected = p.index == state.selected();
                    // The title on the event's first half hour; its color below, to its end.
                    cell = hbox(
                        {marker(selected && r == p.from, look),
                         sticker(event, r == p.from ? event.summary : QString(), look) | flex});
                    if (event.end <= now)
                        cell = cell | dim;
                    if (selected && r == p.from)
                        cell = cell | focus;
                }
                cells.push_back(cell | size(WIDTH, EQUAL, laneWidth));
            }
            row.push_back(hbox(std::move(cells)) | size(WIDTH, EQUAL, column));
            if (d < days - 1)
                row.push_back(separatorLight() | color(rgb(look.c.hairline)));
        }
        lines.push_back(hbox(std::move(row)));
    }
    return vbox({std::move(pinned), vbox(std::move(lines)) | yframe | flex});
}

/// The month as weeks of days, each day with its first events and how many more it has.
Element monthView(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const int column = std::max(4, (look.width - 2 - 6) / 7);
    const int month = state.day().month();
    // A day's first few events; the rest it counts.
    constexpr int kShown = 3;
    Elements weeks;
    Elements names;
    for (int d = 0; d < 7; ++d) {
        names.push_back(label(QLocale().toString(state.rangeStart().addDays(d), u"ddd"_s)) |
                        color(rgb(look.c.textMuted)) | size(WIDTH, EQUAL, column));
        if (d < 6)
            names.push_back(text(" "));
    }
    for (int w = 0; w < state.rangeDays() / 7; ++w) {
        weeks.push_back(separatorLight() | color(rgb(look.c.hairline)));
        Elements days;
        for (int d = 0; d < 7; ++d) {
            const QDate day = state.rangeStart().addDays(w * 7 + d);
            const bool today = day == state.today();
            Elements cells;
            Element number = label(QString::number(day.day())) | bold;
            cells.push_back(today                  ? number | color(rgb(look.c.accent))
                            : day.month() != month ? number | color(rgb(look.c.textFaint))
                                                   : number);
            int shown = 0, more = 0;
            for (int i = 0; i < state.events().size(); ++i) {
                const Event &event = state.events().at(i);
                if (state.dayOf(event) != day)
                    continue;
                // The selected event shows, though the day has more than fit.
                if (shown >= kShown && i != state.selected()) {
                    ++more;
                    continue;
                }
                ++shown;
                Element cell = hbox({marker(i == state.selected(), look),
                                     sticker(event, event.summary, look) | flex});
                if (event.end <= state.now() || day.month() != month)
                    cell = cell | dim;
                cells.push_back(i == state.selected() ? cell | focus : cell);
            }
            if (more > 0)
                cells.push_back(label(QObject::tr("+%n more", nullptr, more)) |
                                color(rgb(look.c.textMuted)));
            days.push_back(vbox(std::move(cells)) | size(WIDTH, EQUAL, column));
            if (d < 6)
                days.push_back(separatorLight() | color(rgb(look.c.hairline)));
        }
        weeks.push_back(hbox(std::move(days)));
    }
    // The weekday names stay at the top as the weeks scroll under them.
    return vbox({hbox(std::move(names)), vbox(std::move(weeks)) | yframe | flex});
}

QString title(const TuiState &state)
{
    if (state.mode() == TuiState::Mode::Found)
        return state.foundTitle();
    const QLocale locale;
    switch (state.view()) {
    case TuiState::View::Day: return dayHeading(state.day(), state);
    case TuiState::View::Week: {
        const QDate first = state.rangeStart(), last = first.addDays(6);
        return first.month() == last.month() ? QObject::tr("%1 to %2")
                                                   .arg(locale.toString(first, u"MMMM d"_s),
                                                        locale.toString(last, u"d, yyyy"_s))
                                             : QObject::tr("%1 to %2")
                                                   .arg(locale.toString(first, u"MMMM d"_s),
                                                        locale.toString(last, u"MMMM d, yyyy"_s));
    }
    case TuiState::View::Agenda: return QObject::tr("From %1").arg(dayHeading(state.day(), state));
    case TuiState::View::Month: return QLocale().toString(state.day(), u"MMMM yyyy"_s);
    }
    return {};
}

Element header(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    Elements tabs;
    const std::pair<TuiState::View, QString> views[] = {
        {TuiState::View::Day, QObject::tr("Day")},
        {TuiState::View::Week, QObject::tr("Week")},
        {TuiState::View::Month, QObject::tr("Month")},
        {TuiState::View::Agenda, QObject::tr("Agenda")}};
    for (const auto &[view, name] : views) {
        Element tab = label(u' ' + name + u' ');
        tabs.push_back(view == state.view() ? tab | bold | color(rgb(look.c.accentText)) |
                                                  bgcolor(rgb(look.c.accent))
                                            : tab | color(rgb(look.c.textMuted)));
    }
    return hbox({label(title(state)) | bold, filler(), hbox(std::move(tabs))});
}

/// Google's descriptions are HTML; the terminal shows their text.
QString plainText(QString html)
{
    static const QRegularExpression breaks(u"<br\\s*/?>|</p>|</div>|</li>"_s,
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tags(u"<[^>]*>"_s);
    html.replace(breaks, u"\n"_s).remove(tags);
    html.replace(u"&nbsp;"_s, u" "_s)
        .replace(u"&lt;"_s, u"<"_s)
        .replace(u"&gt;"_s, u">"_s)
        .replace(u"&quot;"_s, u"\""_s)
        .replace(u"&#39;"_s, u"'"_s)
        .replace(u"&amp;"_s, u"&"_s);
    return html.trimmed();
}

QString answerName(const QString &response)
{
    if (response == u"accepted")
        return QObject::tr("Yes");
    if (response == u"tentative")
        return QObject::tr("Maybe");
    if (response == u"declined")
        return QObject::tr("No");
    return QObject::tr("Not answered");
}

Element detailsView(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const std::optional<Event> found = state.current();
    if (!found)
        return text("");
    const Event &event = *found;
    const auto row = [&look](const QString &name, Element value) {
        return hbox({label(name.leftJustified(12)) | color(rgb(look.c.textMuted)), value | flex});
    };
    const QString day =
        QLocale().toString(look.settings.times()->date(event.start).date(), u"dddd, MMMM d"_s);
    Elements rows = {
        sticker(event, event.summary, look) | bold, text(""),
        row(QObject::tr("When"), label(event.allDay ? day : day + u", "_s + when(event, look)))};
    if (!event.recurrence.isEmpty())
        rows.push_back(row(QObject::tr("Repeats"), label(state.repeatWords(event))));
    if (!event.location.isEmpty())
        rows.push_back(row(QObject::tr("Where"), label(event.location)));
    for (const CalendarInfo &calendar : state.calendars()) {
        if (calendar.id == event.calendarId) {
            rows.push_back(row(QObject::tr("Calendar"),
                               hbox({text("● ") | color(rgb(look.palette.onPage(event.color))),
                                     label(calendar.displayName)})));
        }
    }
    if (!event.joinUrl().isEmpty())
        rows.push_back(row(QObject::tr("Call"), label(event.joinUrl().host())));
    if (event.canRespond)
        rows.push_back(row(QObject::tr("Your answer"), label(answerName(event.responseStatus))));
    if (!event.guests.isEmpty()) {
        Elements guests;
        for (const Guest &guest : event.guests) {
            QString name = guest.name.isEmpty() ? guest.email : guest.name;
            if (guest.optional)
                name = QObject::tr("%1, optional").arg(name);
            guests.push_back(hbox({label(name), label(u"  "_s + answerName(guest.response)) |
                                                    color(rgb(look.c.textFaint))}));
        }
        rows.push_back(row(QObject::tr("Guests"), vbox(std::move(guests))));
    }
    const QString notes = plainText(event.description);
    if (!notes.isEmpty()) {
        rows.push_back(text(""));
        for (const QString &line : notes.split(u'\n'))
            rows.push_back(paragraph(line.toStdString()));
    }
    // For debugging, with developer mode on, as the app shows them.
    if (look.settings.developerMode()) {
        rows.push_back(text(""));
        const auto id = [&](const QString &name, const QString &value) {
            rows.push_back(row(name, label(value) | color(rgb(look.c.textFaint))));
        };
        id(QObject::tr("Event"), event.eventId);
        id(QObject::tr("Series"), event.seriesId);
        id(QObject::tr("Calendar"), event.calendarId);
        id(QObject::tr("UID"), event.uid);
    }
    return vbox(std::move(rows));
}

/// The fields of the event being changed, the selected one marked.
Element editView(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const std::optional<Event> event = state.editing();
    if (!event)
        return text("");
    Elements rows = {sticker(*event, event->summary, look) | bold, text("")};
    const QList<TuiState::Field> fields = TuiState::fields();
    for (int i = 0; i < fields.size(); ++i) {
        const TuiState::Field field = fields.at(i);
        const bool selected = field == state.field();
        Element row = hbox(
            {marker(selected, look),
             label(TuiState::fieldName(field).leftJustified(12)) | color(rgb(look.c.textMuted)),
             label(state.fieldValue(*event, field)), filler()});
        rows.push_back(selected ? row | focus : row);
    }
    return vbox(std::move(rows));
}

Element foundView(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    Elements rows;
    for (int i = 0; i < state.found().size(); ++i) {
        const Event &event = state.found().at(i);
        const bool selected = i == state.foundSelected();
        const QString day = QLocale().toString(look.settings.times()->date(event.start).date(),
                                               u"ddd d MMM yyyy"_s);
        Element line = hbox({marker(selected, look),
                             label(day.leftJustified(16)) | color(rgb(look.c.textMuted)),
                             label((event.allDay ? QObject::tr("all day")
                                                 : look.settings.times()->time(event.start))
                                       .leftJustified(10)) |
                                 color(rgb(look.c.textMuted)),
                             sticker(event, event.summary, look), filler()});
        if (event.end <= state.now())
            line = line | dim;
        rows.push_back(selected ? line | focus : line);
    }
    if (state.found().isEmpty())
        rows.push_back(empty(QObject::tr("Nothing found."), look));
    return vbox(std::move(rows));
}

/// `window` over the page, with a cell of the page's color around it, so no line of what is
/// under it touches its border and joins it, as the week's column rules would.
ftxui::Element overPage(ftxui::Element window, const Look &look)
{
    using namespace ftxui;
    return hbox({text(" "), vbox({text(" "), std::move(window), text(" ")}), text(" ")}) |
           bgcolor(rgb(look.c.background)) | clear_under | center;
}

Element calendarsWindow(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    Elements rows;
    const QList<CalendarInfo> calendars = state.calendars();
    for (int i = 0; i < calendars.size(); ++i) {
        const CalendarInfo &calendar = calendars.at(i);
        const bool shown = state.calendarShown(calendar);
        rows.push_back(
            hbox({marker(i == state.calendarSelected(), look),
                  text(shown ? "● " : "○ ") | color(rgb(look.palette.onPage(calendar.color))),
                  label(calendar.displayName) | color(rgb(shown ? look.c.text : look.c.textFaint)),
                  text(" ")}));
    }
    if (rows.empty())
        rows.push_back(empty(QObject::tr("No calendars yet."), look));
    return overPage(window(label(QObject::tr(" Calendars ")) | bold, vbox(std::move(rows))) |
                        color(rgb(look.c.text)) | bgcolor(rgb(look.c.surface)),
                    look);
}

/// Places to take while Where is typed, or people while Guests is, just above the line being typed
/// and under its text, as vim's menu of words sits by the cursor.
Element offersMenu(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const QVariantList places = state.offers();
    Elements menu;
    for (int p = 0; p < places.size(); ++p) {
        const QVariantMap place = places.at(p).toMap();
        Element item = label(u' ' + place.value(u"label"_s).toString() + u' ');
        if (!place.value(u"past"_s).toBool())
            item = hbox({item, label(QObject::tr("map ")) | color(rgb(look.c.textFaint))});
        menu.push_back(p == state.offerSelected() ? item | bold | color(rgb(look.c.background)) |
                                                        bgcolor(rgb(look.c.accent))
                                                  : item | bgcolor(rgb(look.c.surface)));
    }
    if (menu.empty())
        return nullptr;
    // Under the typed text, past the field's prompt.
    const int prompt = int(QObject::tr("%1: ").arg(TuiState::fieldName(state.field())).size());
    return hbox({text(std::string(std::max(0, prompt - 1), ' ')), vbox(std::move(menu)), filler()});
}

/// The commands the line typed at `:` could be, just above it, each with what it takes and does,
/// as Jot's command line shows them; the one chosen marked.
Element commandMenu(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const QList<TuiState::Command> commands = state.commandMatches();
    if (commands.isEmpty())
        return nullptr;
    qsizetype widest = 0;
    for (const TuiState::Command &command : commands)
        widest = std::max(widest, (command.name + u' ' + command.argument).trimmed().size());
    // As many as fit over the page, around the one chosen.
    const int shown = std::min(int(commands.size()), std::max(3, look.height - 8));
    const int chosen = state.commandSelected();
    const int first = std::clamp(chosen - shown + 1, 0, int(commands.size()) - shown);
    Elements rows;
    for (int i = first; i < first + shown; ++i) {
        const TuiState::Command &command = commands.at(i);
        const QString name = (command.name + u' ' + command.argument).trimmed();
        Element row = hbox({label(u' ' + name.leftJustified(widest + 2)) | bold,
                            label(command.description + u' ')});
        rows.push_back(i == chosen
                           ? row | color(rgb(look.c.background)) | bgcolor(rgb(look.c.accent))
                           : row | color(rgb(look.c.text)) | bgcolor(rgb(look.c.surface)));
    }
    // Under the typed text, past the colon.
    return hbox({vbox(std::move(rows)), filler()});
}

/// Where `text` breaks to fit `width` cells a line: each line's first character, at a space where
/// there is one, mid-word only when a word is longer than a line.
QList<qsizetype> wrapStarts(const QString &text, int width)
{
    QList<qsizetype> starts{0};
    qsizetype start = 0;
    while (text.size() - start > width) {
        const qsizetype space = text.lastIndexOf(u' ', start + width);
        const qsizetype next = space > start ? space + 1 : start + width;
        starts.append(next);
        start = next;
    }
    return starts;
}

/// The quick add box: the line being typed, wrapped, and under it what Callie reads from it.
Element quickAddWindow(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const int width = std::max(24, std::min(64, look.width - 8));
    const QString line = state.input();
    const int at = state.cursor();
    Elements rows;
    const QList<qsizetype> starts = wrapStarts(line, width);
    for (qsizetype i = 0; i < starts.size(); ++i) {
        const qsizetype from = starts.at(i);
        const qsizetype to = i + 1 < starts.size() ? starts.at(i + 1) : line.size();
        const QString part = line.mid(from, to - from);
        const bool last = i + 1 == starts.size();
        if (at < from || at > to || (at == to && !last)) {
            rows.push_back(label(part));
            continue;
        }
        const qsizetype in = at - from;
        const Element cursor = in < part.size() ? label(part.mid(in, 1)) | inverted
                                                : text("█") | color(rgb(look.c.accent));
        rows.push_back(hbox({label(part.left(in)), cursor, label(part.mid(in + 1))}));
    }
    rows.push_back(separatorLight() | color(rgb(look.c.hairline)));

    const EventDraft draft = state.quickAddDraft();
    const auto row = [&look](const QString &name, const QString &value) {
        return hbox({label(name.leftJustified(10)) | color(rgb(look.c.textFaint)), label(value)});
    };
    if (draft.isValid()) {
        const Times &times = *look.settings.times();
        const QDate day = times.date(draft.start).date();
        QString when = QLocale().toString(day, u"dddd, MMMM d"_s);
        if (draft.allDay) {
            when += QObject::tr(", all day");
        } else {
            when += u", "_s +
                    QObject::tr("%1 to %2").arg(times.time(draft.start), times.time(draft.end));
            if (times.date(draft.end).date() != day)
                when += u' ' + QLocale().toString(times.date(draft.end).date(), u"MMMM d"_s);
        }
        rows.push_back(row(QObject::tr("Title"), draft.summary));
        rows.push_back(row(QObject::tr("When"), when));
        if (!draft.location.isEmpty())
            rows.push_back(row(QObject::tr("Where"), draft.location));
        rows.push_back(row(QObject::tr("Calendar"), state.newEventCalendar()));
    } else {
        rows.push_back(label(QObject::tr("Type an event, as Lunch tomorrow 12-1pm")) |
                       color(rgb(look.c.textFaint)));
    }
    for (Element &each : rows)
        each = hbox({text(" "), each | flex, text(" ")});
    return overPage(window(label(QObject::tr(" New event ")) | bold, vbox(std::move(rows))) |
                        size(WIDTH, EQUAL, width + 4) | color(rgb(look.c.text)) |
                        bgcolor(rgb(look.c.surface)),
                    look);
}

/// One row of what's new: its text, and whether it heads a section.
struct NotesRow
{
    QString text;
    bool heading = false;
};

/// What's new's Markdown read plainly as rows `width` cells wide: headings as they are, points
/// joined across their lines and wrapped under their bullets, code and emphasis marks dropped.
QList<NotesRow> notesRows(const QString &notes, int width)
{
    // Each block, with how deep its point is set: a point indented under another is its own.
    QList<std::pair<QString, int>> blocks;
    for (QString line : notes.split(u'\n')) {
        line.remove(u'`').remove(u"**"_s);
        const QString trimmed = line.trimmed();
        const bool indented = line.startsWith(u"  "_s);
        if (indented && trimmed.startsWith(u"- "_s))
            blocks.append({trimmed, 1});
        else if (indented && !blocks.isEmpty() && !trimmed.isEmpty())
            blocks.last().first += u' ' + trimmed;
        else
            blocks.append({trimmed, 0});
    }
    QList<NotesRow> rows;
    for (const auto &[block, depth] : std::as_const(blocks)) {
        if (block.startsWith(u'#')) {
            QString heading = block;
            heading.remove(QRegularExpression(u"^#+\\s*"_s));
            rows.append({heading, true});
            continue;
        }
        const bool point = block.startsWith(u"- "_s);
        const QString text = point ? block.mid(2) : block;
        const QString indent(depth * 2, u' ');
        const QString bullet = depth > 0 ? u"◦ "_s : u"• "_s;
        const int room = width - int(indent.size()) - (point ? 2 : 0);
        const QList<qsizetype> starts = wrapStarts(text, room);
        for (qsizetype i = 0; i < starts.size(); ++i) {
            const qsizetype to = i + 1 < starts.size() ? starts.at(i + 1) : text.size();
            const QString part = text.mid(starts.at(i), to - starts.at(i)).trimmed();
            rows.append({indent + (point ? (i == 0 ? bullet : u"  "_s) : QString()) + part, false});
        }
    }
    return rows;
}

/// What's new's width, and how many of its rows show at once, in a terminal so large.
int notesWidth(int terminalWidth)
{
    return std::max(24, std::min(76, terminalWidth - 8));
}

int notesShown(int terminalHeight)
{
    return std::max(4, terminalHeight - 10);
}

/// The notes of the release now running, after an upgrade, from the row in view.
Element whatsNewWindow(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const int width = notesWidth(look.width);
    const QList<NotesRow> rows = notesRows(state.whatsNewNotes(), width);
    const int shown = notesShown(look.height);
    const int top = std::min(state.whatsNewTop(), std::max(0, int(rows.size()) - shown));
    Elements view;
    for (qsizetype i = top; i < std::min<qsizetype>(rows.size(), top + shown); ++i)
        view.push_back(rows.at(i).heading
                           ? label(rows.at(i).text) | bold | color(rgb(look.c.accent))
                           : label(rows.at(i).text));
    view.push_back(text(""));
    view.push_back(label(QObject::tr("j k scroll   Esc close   %1 ? every release's notes")
                             .arg(look.settings.leaderKey() == u" " ? QObject::tr("Space")
                                                                    : look.settings.leaderKey())) |
                   color(rgb(look.c.textFaint)));
    for (Element &each : view)
        each = hbox({text(" "), each | flex, text(" ")});
    return overPage(
        window(label(QObject::tr(" What's new in %1 ").arg(state.whatsNewVersion())) | bold,
               vbox(std::move(view))) |
            size(WIDTH, EQUAL, width + 4) | color(rgb(look.c.text)) | bgcolor(rgb(look.c.surface)),
        look);
}

/// The keys for what is open, at the bottom right.
QString keysFor(const TuiState &state)
{
    switch (state.mode()) {
    case TuiState::Mode::Details: {
        const std::optional<Event> event = state.current();
        QStringList keys;
        if (event && event->canRespond)
            keys << QObject::tr("y yes   m maybe   n no");
        if (event && !event->joinUrl().isEmpty())
            keys << QObject::tr("o join");
        if (event && !event->location.isEmpty())
            keys << QObject::tr("M map");
        if (event && !event->webUrl.isEmpty())
            keys << QObject::tr("O page");
        if (event && (!event->joinUrl().isEmpty() || !event->webUrl.isEmpty()))
            keys << QObject::tr("c copy");
        if (event && event->canEdit)
            keys << QObject::tr("e change   x delete");
        keys << QObject::tr("Esc back");
        return keys.join(u"   "_s);
    }
    case TuiState::Mode::Confirming:
        if (state.askingSeriesOnly())
            return QObject::tr("f this and following   a all events   Esc cancel");
        if (state.askingChange())
            return QObject::tr("t this event   f this and following   a all events   Esc cancel");
        return state.askingScope() ? QObject::tr("t this event   a all events   Esc cancel")
                                   : QObject::tr("y delete   n keep");
    case TuiState::Mode::Editing:
        if (state.field() == TuiState::Field::AllDay)
            return QObject::tr("Enter switch   j k fields   u take back   Esc back");
        if (state.field() == TuiState::Field::Call)
            return QObject::tr("Enter link   Space switch   j k fields   u take back   Esc back");
        return QObject::tr("Enter change   j k fields   u take back   Esc back");
    case TuiState::Mode::Typing:
        switch (state.typing()) {
        case TuiState::Typing::NewEvent:
            return QObject::tr("Enter add and fill in the rest   Esc cancel");
        case TuiState::Typing::Search: return QObject::tr("Enter search   Esc cancel");
        case TuiState::Typing::Field:
            if (state.field() == TuiState::Field::Call)
                return QObject::tr("a link, yes for a new call, or empty for none   Enter save   "
                                   "Esc cancel");
            return state.field() == TuiState::Field::Guests
                       ? QObject::tr("address? optional   Tab people   Enter save   Esc cancel")
                       : QObject::tr("Enter save   Esc cancel");
        case TuiState::Typing::Move: return QObject::tr("Enter move   Esc cancel");
        case TuiState::Typing::Command:
            return QObject::tr("Tab complete   Up Down choose   Enter run   Esc cancel");
        case TuiState::Typing::Date: return QObject::tr("Enter go   Esc cancel");
        case TuiState::Typing::Save: return QObject::tr("Enter save   Esc cancel");
        }
        break;
    case TuiState::Mode::Found: return QObject::tr("Enter go to it   Esc back");
    case TuiState::Mode::Calendars: return QObject::tr("Space show or hide   Esc back");
    case TuiState::Mode::Browse: break;
    }
    return QObject::tr("? keys   q quit");
}

/// What the keys after the leader do, from the keys' table, as many as fit in `room` cells.
QString leaderHint(int room)
{
    QString hint;
    for (const KeyAction &action : keyActionsFor(KeyAction::Where::Terminal)) {
        if (action.inCard || action.leader.isEmpty())
            continue;
        const QString part =
            action.leader + u' ' + (action.brief.isEmpty() ? action.label.toLower() : action.brief);
        const QString longer = hint.isEmpty() ? part : hint + u"  "_s + part;
        if (longer.size() > room)
            break;
        hint = longer;
    }
    return hint;
}

Element footer(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    Element left = label(state.syncStatus()) |
                   color(rgb(state.syncFailed() ? look.c.danger : look.c.textMuted));
    if (!state.message().isEmpty())
        left = label(state.message()) |
               color(rgb(state.messageIsError() ? look.c.danger : look.c.accent));
    if (state.mode() == TuiState::Mode::Confirming)
        left = label(state.question()) | bold | color(rgb(look.c.danger));
    if (state.count() > 0)
        left = label(QString::number(state.count())) | bold | color(rgb(look.c.accent));
    // A new event's line is typed in its own box over the calendar.
    if (state.mode() == TuiState::Mode::Typing && state.typing() != TuiState::Typing::NewEvent) {
        QString prompt;
        switch (state.typing()) {
        case TuiState::Typing::NewEvent: prompt = QObject::tr("New event: "); break;
        case TuiState::Typing::Search: prompt = QObject::tr("Search: "); break;
        case TuiState::Typing::Field:
            prompt = QObject::tr("%1: ").arg(TuiState::fieldName(state.field()));
            break;
        case TuiState::Typing::Move: prompt = QObject::tr("Move to: "); break;
        case TuiState::Typing::Command: prompt = u":"_s; break;
        case TuiState::Typing::Date: prompt = QObject::tr("Go to: "); break;
        case TuiState::Typing::Save: prompt = QObject::tr("Save as: "); break;
        }
        // The cursor on the character it is before, or after the line's end.
        const QString line = state.input();
        const int at = state.cursor();
        const Element cursor = at < line.size() ? label(line.mid(at, 1)) | inverted
                                                : text("█") | color(rgb(look.c.accent));
        left = hbox({label(prompt) | bold | color(rgb(look.c.accent)), label(line.left(at)), cursor,
                     label(line.mid(at + 1))});
    }
    return hbox({left, filler()});
}

/// The keys that work now, on a line of their own so the status line keeps its width: after the
/// leader, what each key after it does.
Element keysLine(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    if (state.pending() == u"leader")
        return hbox({label(leaderHint(look.width - 2)) | color(rgb(look.c.accent)), filler()});
    return hbox({label(keysFor(state)) | color(rgb(look.c.textFaint)), filler()});
}

Element help(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    // The commands, with what each takes and does, as the menu at : lists them.
    if (state.helpCommands()) {
        qsizetype widest = 0;
        for (const TuiState::Command &command : TuiState::commands())
            widest =
                std::max(widest, (command.name + u' ' + command.argument).trimmed().size() + 1);
        Elements rows;
        for (const TuiState::Command &command : TuiState::commands())
            rows.push_back(hbox({text(" "),
                                 label((u':' + (command.name + u' ' + command.argument).trimmed())
                                           .leftJustified(widest + 2)) |
                                     bold | color(rgb(look.c.accent)),
                                 label(command.description), text(" ")}));
        rows.push_back(text(""));
        rows.push_back(label(QObject::tr(" Tab keys   Esc close ")) | color(rgb(look.c.textFaint)));
        return overPage(window(label(QObject::tr(" Commands ")) | bold, vbox(std::move(rows))) |
                            color(rgb(look.c.text)) | bgcolor(rgb(look.c.surface)),
                        look);
    }
    // From the keys' table the app reads too, so both list the same keys for what they share:
    // the list's keys, or in an event's details its own, in two columns to fit 80 by 24.
    const bool details = state.mode() == TuiState::Mode::Details;
    const QString leader = look.settings.leaderKey();
    QList<std::pair<QString, QString>> keys;
    for (const KeyAction &action : keyActionsFor(KeyAction::Where::Terminal)) {
        if (action.inCard != details)
            continue;
        QString key = action.leader.isEmpty() ? action.vi : leader + u' ' + action.leader;
        // The command line opens on Space when : is the leader.
        if (action.id == u"commandLine" && leader == u":")
            key = u"Space"_s;
        // A column has room for a few words, so h and l say what they step by in this view.
        QString what = action.label;
        if (action.id == u"previous" || action.id == u"next") {
            const bool next = action.id == u"next";
            switch (state.view()) {
            case TuiState::View::Day:
                what = next ? QObject::tr("Next day") : QObject::tr("Previous day");
                break;
            case TuiState::View::Month:
                what = next ? QObject::tr("Next month") : QObject::tr("Previous month");
                break;
            case TuiState::View::Week:
            case TuiState::View::Agenda:
                what = next ? QObject::tr("Next week") : QObject::tr("Previous week");
                break;
            }
        }
        if (!key.isEmpty())
            keys.append({key, what});
    }
    // As wide as the longest key and a gap, so each description lines up in both columns.
    qsizetype width = 0;
    for (const auto &[key, label] : keys)
        width = std::max(width, key.size());
    Elements rows;
    for (const auto &[key, what] : keys)
        rows.push_back(
            hbox({text(" "), label(key.leftJustified(width + 2)) | bold | color(rgb(look.c.accent)),
                  label(what), text(" ")}));
    const auto half = rows.begin() + (rows.size() + 1) / 2;
    Elements left(rows.begin(), half);
    Elements right(half, rows.end());
    const QString title =
        details ? QObject::tr(" Keys in an event's details ") : QObject::tr(" Keys ");
    // Set apart by space alone, with no rule to cross the border.
    return overPage(
        window(label(title) | bold,
               vbox({hbox({vbox(std::move(left)), text("  "), vbox(std::move(right))}), text(""),
                     label(QObject::tr(" Tab commands   Esc close ")) |
                         color(rgb(look.c.textFaint))})) |
            color(rgb(look.c.text)) | bgcolor(rgb(look.c.surface)),
        look);
}

Element render(const TuiState &state, const Look &look)
{
    using namespace ftxui;
    const bool confirming = state.mode() == TuiState::Mode::Confirming;
    // What a question about the event was asked from stays in view while it is asked.
    const bool editing =
        state.mode() == TuiState::Mode::Editing ||
        (state.mode() == TuiState::Mode::Typing && state.typing() == TuiState::Typing::Field) ||
        (confirming && state.askingChange() && state.confirmingFrom() == TuiState::Mode::Editing);
    const bool details =
        state.mode() == TuiState::Mode::Details || (confirming && !state.askingChange()) ||
        (state.mode() == TuiState::Mode::Typing && state.typing() == TuiState::Typing::Save);
    const bool found = state.mode() == TuiState::Mode::Found ||
                       (state.mode() == TuiState::Mode::Typing &&
                        state.typing() == TuiState::Typing::Search && !state.input().isEmpty());
    Element body = editing                                  ? editView(state, look)
                   : details                                ? detailsView(state, look)
                   : found                                  ? foundView(state, look)
                   : state.grid()                           ? gridView(state, look)
                   : state.view() == TuiState::View::Week   ? weekView(state, look)
                   : state.view() == TuiState::View::Month  ? monthView(state, look)
                   : state.view() == TuiState::View::Agenda ? agendaView(state, look)
                                                            : dayView(state, look);
    // The grid, the week and the month scroll under headings of their own; the rest scroll whole.
    const bool headed = !editing && !details && !found &&
                        (state.grid() || state.view() == TuiState::View::Week ||
                         state.view() == TuiState::View::Month);
    Elements parts = {header(state, look), separatorLight() | color(rgb(look.c.hairline)),
                      headed ? body | flex : body | yframe | flex};
    // The keys, ruled off from the line typed, with the menus right above that line.
    parts.push_back(keysLine(state, look));
    parts.push_back(separatorLight() | color(rgb(look.c.hairline)));
    if (Element menu = offersMenu(state, look))
        parts.push_back(menu);
    if (Element menu = commandMenu(state, look))
        parts.push_back(menu);
    parts.push_back(footer(state, look));
    Element page = vbox(std::move(parts));
    Element screen = hbox({text(" "), page | flex, text(" ")}) | color(rgb(look.c.text)) |
                     bgcolor(rgb(look.c.background));
    if (!state.whatsNewVersion().isEmpty())
        return dbox({screen, whatsNewWindow(state, look)});
    if (state.helpShown())
        return dbox({screen, help(state, look)});
    if (state.mode() == TuiState::Mode::Calendars)
        return dbox({screen, calendarsWindow(state, look)});
    if (state.mode() == TuiState::Mode::Typing && state.typing() == TuiState::Typing::NewEvent)
        return dbox({screen, quickAddWindow(state, look)});
    return screen;
}

/// Puts `text` on the clipboard: through wl-copy or xclip when there is one, or else by asking
/// the terminal, which most do for an OSC 52 sequence.
void copyToClipboard(const QString &text)
{
    const std::pair<QString, QStringList> tools[] = {
        {u"wl-copy"_s, {}}, {u"xclip"_s, {u"-selection"_s, u"clipboard"_s}}};
    for (const auto &[tool, arguments] : tools) {
        if (QStandardPaths::findExecutable(tool).isEmpty())
            continue;
        QProcess process;
        process.start(tool, arguments);
        process.write(text.toUtf8());
        process.closeWriteChannel();
        if (process.waitForFinished(2000) && process.exitCode() == 0)
            return;
    }
    std::fputs(("\033]52;c;" + text.toUtf8().toBase64() + "\a").constData(), stdout);
    std::fflush(stdout);
}

/// The name TuiState gives a key, or nothing for one it does not take.
QString keyName(const ftxui::Event &event)
{
    using ftxui::Event;
    if (event == Event::ArrowLeft)
        return u"Left"_s;
    if (event == Event::ArrowRight)
        return u"Right"_s;
    if (event == Event::ArrowUp)
        return u"Up"_s;
    if (event == Event::ArrowDown)
        return u"Down"_s;
    if (event == Event::Home)
        return u"Home"_s;
    if (event == Event::End)
        return u"End"_s;
    if (event == Event::Return)
        return u"Enter"_s;
    if (event == Event::Escape)
        return u"Escape"_s;
    if (event == Event::Tab)
        return u"Tab"_s;
    if (event == Event::TabReverse)
        return u"Shift+Tab"_s;
    if (event == Event::Backspace)
        return u"Backspace"_s;
    if (event == Event::Delete)
        return u"Delete"_s;
    // Ctrl and a letter comes as that letter's control character.
    if (const std::string input = event.input();
        input.size() == 1 && input[0] >= 1 && input[0] <= 26)
        return u"Ctrl+"_s + QChar(u'A' + input[0] - 1);
    if (event.is_character())
        return QString::fromStdString(event.character());
    return {};
}

} // namespace

int whatsNewLastTop(const TuiState &state, int width, int height)
{
    return std::max(0, int(notesRows(state.whatsNewNotes(), notesWidth(width)).size()) -
                           notesShown(height));
}

QString renderTui(const TuiState &state, const Settings &settings, const Palette &palette,
                  int width, int height)
{
    auto screen =
        ftxui::Screen::Create(ftxui::Dimension::Fixed(width), ftxui::Dimension::Fixed(height));
    ftxui::Render(screen, render(state, Look{palette, settings, width, height}));
    // Without the escape codes for colors and styles.
    static const QRegularExpression codes(u"\x1b\\[[0-9;?]*[A-Za-z]"_s);
    return QString::fromStdString(screen.ToString()).remove(codes).remove(u'\r');
}

QuietStderr::QuietStderr()
{
    std::fflush(stderr);
    const int nowhere = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (nowhere < 0)
        return;
    m_saved = ::fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 0);
    if (m_saved >= 0)
        ::dup2(nowhere, STDERR_FILENO);
    ::close(nowhere);
}

QuietStderr::~QuietStderr()
{
    if (m_saved < 0)
        return;
    std::fflush(stderr);
    ::dup2(m_saved, STDERR_FILENO);
    ::close(m_saved);
}

int runTui(TuiState &state, const Settings &settings, const Palette &palette)
{
    const QuietStderr quiet;
    auto screen = ftxui::ScreenInteractive::Fullscreen();
    auto view = ftxui::Renderer([&] {
        const ftxui::Dimensions size = ftxui::Terminal::Size();
        // Less the header, its rule, the keys, their rule and the status line.
        state.setVisibleRows(size.dimy - 5);
        state.setWhatsNewLastTop(whatsNewLastTop(state, size.dimx, size.dimy));
        return render(state, Look{palette, settings, size.dimx, size.dimy});
    });
    auto keyed = ftxui::CatchEvent(view, [&](const ftxui::Event &event) {
        const QString key = keyName(event);
        if (key.isEmpty())
            return false;
        state.press(key);
        if (state.quitRequested())
            screen.ExitLoopClosure()();
        return true;
    });
    // Qt runs the loop, so syncs and changes go on while FTXUI draws a step at a time.
    ftxui::Loop loop(&screen, keyed);
    QTimer tick;
    tick.setInterval(15);
    QObject::connect(&tick, &QTimer::timeout, &tick, [&loop] {
        loop.RunOnce();
        if (loop.HasQuitted())
            QCoreApplication::quit();
    });
    QObject::connect(&state, &TuiState::changed, &tick,
                     [&screen] { screen.PostEvent(ftxui::Event::Custom); });
    QObject::connect(&state, &TuiState::openRequested, &tick, [](const QUrl &url) {
        QProcess::startDetached(u"xdg-open"_s, {url.toString()});
    });
    QObject::connect(&state, &TuiState::copyRequested, &tick, &copyToClipboard);
    tick.start();
    return QCoreApplication::exec();
}

} // namespace callie::cli
