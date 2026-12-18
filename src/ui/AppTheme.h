#pragma once

#include "greylock/ThemeSpec.h"
#include "greylock/ui/Theme.h"

#include <QColor>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantMap>

namespace callie {

/// The `AppTheme` singleton: Callie's own visual values, as the calendar's colors and grid,
/// beside the `Theme` the apps share from core. It reads the same theme file, so it changes when
/// `Theme` does.
class AppTheme : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AppTheme)
    QML_SINGLETON

    /// `{harmonize, lightness, chroma}`; pass it to calendarColor().
    Q_PROPERTY(QVariantMap calendar READ calendar NOTIFY changed)
    /// The date at the head of a day in the week view.
    Q_PROPERTY(int textDate READ textDate NOTIFY textScaleChanged)
    /// Washes over day columns: a hint of pink on today, a shade on days off.
    Q_PROPERTY(QColor todayWash READ todayWash NOTIFY changed)
    Q_PROPERTY(QColor dayOffWash READ dayOffWash NOTIFY changed)
    /// Behind an invitation's answer on hover, where rows are already surfaceAlt.
    Q_PROPERTY(QColor answerHover READ answerHover NOTIFY changed)

    Q_PROPERTY(int minHourHeight READ minHourHeight CONSTANT)
    /// The week grid fits the working day, counted as at least `fitHours`,
    /// with `fitMargin` minutes either side.
    Q_PROPERTY(int fitHours READ fitHours CONSTANT)
    Q_PROPERTY(int fitMargin READ fitMargin CONSTANT)
    Q_PROPERTY(int gutterWidth READ gutterWidth CONSTANT)
    Q_PROPERTY(int allDayRowHeight READ allDayRowHeight CONSTANT)
    Q_PROPERTY(int snapMinutes READ snapMinutes CONSTANT)
    /// Stripes over an event answered "maybe": line width and the distance
    /// from one stripe to the next.
    Q_PROPERTY(int stripeWidth READ stripeWidth CONSTANT)
    Q_PROPERTY(int stripeStep READ stripeStep CONSTANT)
    /// The outline of a calendar mark left hollow for "maybe".
    Q_PROPERTY(int markRing READ markRing CONSTANT)
    /// The outline of an invitation still waiting for an answer.
    Q_PROPERTY(int inviteOutline READ inviteOutline CONSTANT)
    /// Colors offered for recoloring a calendar, as calendar colors that the
    /// theme turns into fills, in order around the color wheel.
    Q_PROPERTY(QStringList calendarPalette READ calendarPalette CONSTANT)
    /// How many ordinary columns' width today takes when it is given more room.
    Q_PROPERTY(qreal todayShare READ todayShare CONSTANT)
    /// The shortest an event block is drawn, so its title stays readable.
    Q_PROPERTY(int minEventHeight READ minEventHeight CONSTANT)
    /// How far an event steps in over the earlier events it overlaps.
    Q_PROPERTY(int cascadeIndent READ cascadeIndent CONSTANT)
    /// One event line in a month view day.
    Q_PROPERTY(int monthChipHeight READ monthChipHeight CONSTANT)
    Q_PROPERTY(int miniDaySize READ miniDaySize CONSTANT)

public:
    /// The process-wide instance, which QML also receives.
    static AppTheme *instance();
    static AppTheme *create(QQmlEngine *, QJSEngine *);

    /// A calendar's own color fitted to a theme. Call it as
    /// `AppTheme.calendarColor(color, AppTheme.calendar)`: QML cannot see what a C++
    /// call reads, so passing the settings is what makes the binding update.
    Q_INVOKABLE QColor calendarColor(const QColor &source, const QVariantMap &calendar) const;
    /// The ink drawn on calendarColor() and the edge under it, called the same way.
    Q_INVOKABLE QColor calendarInk(const QColor &source, const QVariantMap &calendar) const;
    Q_INVOKABLE QColor calendarEdge(const QColor &source, const QVariantMap &calendar) const;

    QVariantMap calendar() const;
    int textDate() const { return theme().scaled(18); }
    QColor todayWash() const { return theme().tint(spec().colors.accent, 0.04); }
    QColor answerHover() const { return theme().tint(spec().colors.accent, 0.22); }
    QColor dayOffWash() const
    {
        // Darker on a dark theme and on a light one alike.
        return theme().tint(spec().colors.edge, spec().dark ? 0.35 : 0.06);
    }

    int minHourHeight() const { return 48; }
    int fitHours() const { return 8; }
    int fitMargin() const { return 30; }
    int gutterWidth() const { return 52; }
    int allDayRowHeight() const { return 30; }
    int snapMinutes() const { return 15; }
    int stripeWidth() const { return 3; }
    int stripeStep() const { return 8; }
    int markRing() const { return 2; }
    int inviteOutline() const { return 2; }
    QStringList calendarPalette() const
    {
        return {QStringLiteral("#d50000"), QStringLiteral("#f4511e"), QStringLiteral("#f6bf26"),
                QStringLiteral("#33b679"), QStringLiteral("#009688"), QStringLiteral("#039be5"),
                QStringLiteral("#3f51b5"), QStringLiteral("#7986cb"), QStringLiteral("#8e24aa"),
                QStringLiteral("#e91e63"), QStringLiteral("#795548"), QStringLiteral("#616161")};
    }
    int minEventHeight() const { return 20; }
    int cascadeIndent() const { return 14; }
    qreal todayShare() const { return 1.6; }
    int monthChipHeight() const { return 20; }
    int miniDaySize() const { return 26; }

Q_SIGNALS:
    void changed();
    void textScaleChanged();

private:
    explicit AppTheme(QObject *parent = nullptr);
    [[nodiscard]] static greylock::ui::Theme &theme() { return *greylock::ui::Theme::instance(); }
    [[nodiscard]] static const greylock::ThemeSpec &spec() { return theme().spec(); }
};

} // namespace callie
