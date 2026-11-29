#pragma once

#include "greylock/ThemeSpec.h"

#include <QColor>
#include <QEasingCurve>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantList>

#include <cmath>

class QFileSystemWatcher;

namespace callie {

/// The `Theme` singleton QML reads every visual value from. Theme-driven values
/// come from the active theme file and change together; spacing, type sizes and
/// grid metrics are constants, because they are product decisions.
class ThemeController : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Theme)
    QML_SINGLETON

    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    /// Every color token as `{name, color}`, for the gallery.
    Q_PROPERTY(QVariantList swatches READ swatches NOTIFY changed)
    /// `{harmonize, lightness, chroma}`; pass it to calendarColor().
    Q_PROPERTY(QVariantMap calendar READ calendar NOTIFY changed)

    Q_PROPERTY(QColor bg READ bg NOTIFY changed)
    Q_PROPERTY(QColor surface READ surface NOTIFY changed)
    Q_PROPERTY(QColor surfaceAlt READ surfaceAlt NOTIFY changed)
    Q_PROPERTY(QColor hairline READ hairline NOTIFY changed)
    Q_PROPERTY(QColor border READ border NOTIFY changed)
    Q_PROPERTY(QColor text READ text NOTIFY changed)
    Q_PROPERTY(QColor textMuted READ textMuted NOTIFY changed)
    Q_PROPERTY(QColor textFaint READ textFaint NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor accentText READ accentText NOTIFY changed)
    Q_PROPERTY(QColor danger READ danger NOTIFY changed)
    Q_PROPERTY(QColor edge READ edge NOTIFY changed)
    Q_PROPERTY(QColor accentEdge READ accentEdge NOTIFY changed)

    Q_PROPERTY(int radiusSm READ radiusSm NOTIFY changed)
    Q_PROPERTY(int radiusMd READ radiusMd NOTIFY changed)
    Q_PROPERTY(int radiusLg READ radiusLg NOTIFY changed)
    Q_PROPERTY(int radiusXl READ radiusXl NOTIFY changed)
    Q_PROPERTY(int stickerEdge READ stickerEdge NOTIFY changed)

    /// The shadow under menus, popovers and tooltips; `shadowColor` carries its opacity.
    Q_PROPERTY(QColor shadowColor READ shadowColor NOTIFY changed)
    Q_PROPERTY(int shadowBlur READ shadowBlur NOTIFY changed)
    Q_PROPERTY(int shadowOffset READ shadowOffset NOTIFY changed)

    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY changed)
    Q_PROPERTY(QString displayFontFamily READ displayFontFamily NOTIFY changed)
    Q_PROPERTY(QString monoFontFamily READ monoFontFamily NOTIFY changed)
    /// Font weights for strong, bold and heavy text.
    Q_PROPERTY(int weightStrong READ weightStrong NOTIFY changed)
    Q_PROPERTY(int weightBold READ weightBold NOTIFY changed)
    Q_PROPERTY(int weightHeavy READ weightHeavy NOTIFY changed)

    Q_PROPERTY(int durFast READ durFast NOTIFY changed)
    Q_PROPERTY(int durMed READ durMed NOTIFY changed)
    Q_PROPERTY(int durSlow READ durSlow NOTIFY changed)
    /// For color and opacity changes, which should never overshoot.
    Q_PROPERTY(int easing READ easing CONSTANT)
    /// For things arriving or settling, with `bounce` as the overshoot.
    Q_PROPERTY(int easingBounce READ easingBounce NOTIFY changed)
    Q_PROPERTY(qreal bounce READ bounce NOTIFY changed)

    Q_PROPERTY(int space1 READ space1 CONSTANT)
    Q_PROPERTY(int space2 READ space2 CONSTANT)
    Q_PROPERTY(int space3 READ space3 CONSTANT)
    Q_PROPERTY(int space4 READ space4 CONSTANT)
    Q_PROPERTY(int space5 READ space5 CONSTANT)
    Q_PROPERTY(int space6 READ space6 CONSTANT)
    Q_PROPERTY(int space7 READ space7 CONSTANT)

    /// How much larger than the theme's own its text is drawn: the desktop's text size times
    /// the Text size setting. The text sizes below follow it.
    Q_PROPERTY(qreal textScale READ textScale NOTIFY textScaleChanged)
    Q_PROPERTY(int textXs READ textXs NOTIFY textScaleChanged)
    Q_PROPERTY(int textSm READ textSm NOTIFY textScaleChanged)
    Q_PROPERTY(int textMd READ textMd NOTIFY textScaleChanged)
    Q_PROPERTY(int textBase READ textBase NOTIFY textScaleChanged)
    Q_PROPERTY(int textLg READ textLg NOTIFY textScaleChanged)
    Q_PROPERTY(int textDate READ textDate NOTIFY textScaleChanged)
    Q_PROPERTY(int textXl READ textXl NOTIFY textScaleChanged)
    Q_PROPERTY(int textDisplay READ textDisplay NOTIFY textScaleChanged)
    Q_PROPERTY(int text2xl READ text2xl NOTIFY textScaleChanged)

    /// Washes over day columns: a hint of pink on today, a shade on days off.
    Q_PROPERTY(QColor todayWash READ todayWash NOTIFY changed)
    Q_PROPERTY(QColor dayOffWash READ dayOffWash NOTIFY changed)
    /// Behind an invitation's answer on hover, where rows are already surfaceAlt.
    Q_PROPERTY(QColor answerHover READ answerHover NOTIFY changed)
    /// A destructive button armed for its second click: filled with danger,
    /// on an edge of it, with ink that reads on it.
    Q_PROPERTY(QColor dangerEdge READ dangerEdge NOTIFY changed)
    Q_PROPERTY(QColor dangerText READ dangerText NOTIFY changed)

    Q_PROPERTY(int minHourHeight READ minHourHeight CONSTANT)
    /// The week grid fits the working day, counted as at least `fitHours`,
    /// with `fitMargin` minutes either side.
    Q_PROPERTY(int fitHours READ fitHours CONSTANT)
    Q_PROPERTY(int fitMargin READ fitMargin CONSTANT)
    Q_PROPERTY(int gutterWidth READ gutterWidth CONSTANT)
    Q_PROPERTY(int allDayRowHeight READ allDayRowHeight CONSTANT)
    Q_PROPERTY(int snapMinutes READ snapMinutes CONSTANT)
    /// How long the leader key waits before showing what can follow it, in ms.
    Q_PROPERTY(int whichKeyDelay READ whichKeyDelay CONSTANT)
    /// Stripes over an event answered "maybe": line width and the distance
    /// from one stripe to the next.
    Q_PROPERTY(int stripeWidth READ stripeWidth CONSTANT)
    Q_PROPERTY(int stripeStep READ stripeStep CONSTANT)
    /// The outline of a calendar mark left hollow for "maybe".
    Q_PROPERTY(int markRing READ markRing CONSTANT)
    /// The widest a search box opens, on a large window.
    Q_PROPERTY(int searchWidth READ searchWidth CONSTANT)
    /// The outline of an invitation still waiting for an answer.
    Q_PROPERTY(int inviteOutline READ inviteOutline CONSTANT)
    /// Colors offered for recoloring a calendar, as calendar colors that the
    /// theme turns into fills, in order around the color wheel.
    Q_PROPERTY(QStringList calendarPalette READ calendarPalette CONSTANT)
    /// The grab strip along a frameless window's edges. Anything scrollable at
    /// an edge keeps its handle clear of it.
    Q_PROPERTY(int resizeBorder READ resizeBorder CONSTANT)
    /// How many ordinary columns' width today takes when it is given more room.
    Q_PROPERTY(qreal todayShare READ todayShare CONSTANT)
    /// The shortest an event block is drawn, so its title stays readable.
    Q_PROPERTY(int minEventHeight READ minEventHeight CONSTANT)
    /// How far an event steps in over the earlier events it overlaps.
    Q_PROPERTY(int cascadeIndent READ cascadeIndent CONSTANT)
    /// How far the logo sits above center, so its face, not its ears, lines up
    /// with the title beside it.
    Q_PROPERTY(int logoLift READ logoLift CONSTANT)
    /// A lighter line for glyphs with several strokes, or beside text.
    Q_PROPERTY(qreal fineGlyphStroke READ fineGlyphStroke CONSTANT)
    /// How far past and declined events fade.
    Q_PROPERTY(qreal fadedOpacity READ fadedOpacity CONSTANT)
    Q_PROPERTY(int sidebarWidth READ sidebarWidth CONSTANT)
    /// A row in a list such as the sidebar's calendars.
    Q_PROPERTY(int listRowHeight READ listRowHeight CONSTANT)
    /// The small line icons beside list text, and their stroke.
    Q_PROPERTY(int smallGlyphSize READ smallGlyphSize CONSTANT)
    Q_PROPERTY(qreal smallGlyphStroke READ smallGlyphStroke CONSTANT)
    /// One event line in a month view day.
    Q_PROPERTY(int monthChipHeight READ monthChipHeight CONSTANT)
    Q_PROPERTY(int miniDaySize READ miniDaySize CONSTANT)

public:
    /// The process-wide instance, which QML also receives.
    static ThemeController *instance();
    static ThemeController *create(QQmlEngine *, QJSEngine *);

    /// Applies an installed theme by id, or a theme file by path, and watches a
    /// file for edits. On failure the current theme stays and errors are returned.
    QStringList load(const QString &idOrPath);

    [[nodiscard]] const greylock::ThemeSpec &spec() const { return m_spec; }

    Q_INVOKABLE QColor tint(const QColor &color, qreal alpha) const;
    /// A calendar's own color fitted to a theme. Call it as
    /// `Theme.calendarColor(color, Theme.calendar)`: QML cannot see what a C++
    /// call reads, so passing the settings is what makes the binding update.
    Q_INVOKABLE QColor calendarColor(const QColor &source, const QVariantMap &calendar) const;
    /// The ink drawn on calendarColor() and the edge under it, called the same way.
    Q_INVOKABLE QColor calendarInk(const QColor &source, const QVariantMap &calendar) const;
    Q_INVOKABLE QColor calendarEdge(const QColor &source, const QVariantMap &calendar) const;
    Q_INVOKABLE double contrast(const QColor &a, const QColor &b) const;

    QVariantList swatches() const;
    QVariantMap calendar() const;

    QString name() const { return m_spec.name; }
    bool dark() const { return m_spec.dark; }
    QStringList warnings() const { return m_warnings; }

    QColor bg() const { return m_spec.colors.background; }
    QColor surface() const { return m_spec.colors.surface; }
    QColor surfaceAlt() const { return m_spec.colors.surfaceAlt; }
    QColor hairline() const { return m_spec.colors.hairline; }
    QColor border() const { return m_spec.colors.border; }
    QColor text() const { return m_spec.colors.text; }
    QColor textMuted() const { return m_spec.colors.textMuted; }
    QColor textFaint() const { return m_spec.colors.textFaint; }
    QColor accent() const { return m_spec.colors.accent; }
    QColor accentText() const { return m_spec.colors.accentText; }
    QColor danger() const { return m_spec.colors.danger; }
    QColor edge() const { return m_spec.colors.edge; }
    QColor accentEdge() const { return m_spec.colors.accentEdge; }

    int radiusSm() const { return m_spec.shape.radiusSmall; }
    int radiusMd() const { return m_spec.shape.radius; }
    int radiusLg() const { return m_spec.shape.radiusLarge; }
    int radiusXl() const { return m_spec.shape.radiusXLarge; }
    int stickerEdge() const { return m_spec.shape.stickerEdge; }

    QColor shadowColor() const;
    int shadowBlur() const { return m_spec.shadow.blur; }
    int shadowOffset() const { return m_spec.shadow.offset; }

    QString fontFamily() const { return m_spec.type.family; }
    QString displayFontFamily() const { return m_spec.type.displayFamily; }
    QString monoFontFamily() const { return m_spec.type.monoFamily; }
    int weightStrong() const { return m_spec.type.weightStrong; }
    int weightBold() const { return m_spec.type.weightBold; }
    int weightHeavy() const { return m_spec.type.weightHeavy; }

    int durFast() const { return m_spec.motion.durationFast; }
    int durMed() const { return m_spec.motion.duration; }
    int durSlow() const { return m_spec.motion.durationSlow; }
    int easing() const { return QEasingCurve::OutCubic; }
    int easingBounce() const;
    qreal bounce() const { return m_spec.motion.bounce; }

    int space1() const { return 2; }
    int space2() const { return 4; }
    int space3() const { return 8; }
    int space4() const { return 12; }
    int space5() const { return 16; }
    int space6() const { return 24; }
    int space7() const { return 32; }

    qreal textScale() const { return m_desktopTextScale * m_userTextScale; }
    /// The desktop's text size, 1 for its usual.
    void setDesktopTextScale(qreal scale);
    /// The Text size setting, 1 for the theme's own.
    void setUserTextScale(qreal scale);
    int textXs() const { return scaled(11); }
    int textSm() const { return scaled(12); }
    int textMd() const { return scaled(13); }
    int textBase() const { return scaled(14); }
    int textLg() const { return scaled(15); }
    int textDate() const { return scaled(18); }
    int textXl() const { return scaled(20); }
    int textDisplay() const { return scaled(22); }
    int text2xl() const { return scaled(28); }

    QColor todayWash() const;
    QColor answerHover() const;
    QColor dangerEdge() const;
    QColor dangerText() const;
    QColor dayOffWash() const;

    int minHourHeight() const { return 48; }
    int fitHours() const { return 8; }
    int fitMargin() const { return 30; }
    int gutterWidth() const { return 52; }
    int allDayRowHeight() const { return 30; }
    int snapMinutes() const { return 15; }
    int whichKeyDelay() const { return 300; }
    int stripeWidth() const { return 3; }
    int stripeStep() const { return 8; }
    int markRing() const { return 2; }
    int searchWidth() const { return 560; }
    int inviteOutline() const { return 2; }
    QStringList calendarPalette() const
    {
        return {QStringLiteral("#d50000"), QStringLiteral("#f4511e"), QStringLiteral("#f6bf26"),
                QStringLiteral("#33b679"), QStringLiteral("#009688"), QStringLiteral("#039be5"),
                QStringLiteral("#3f51b5"), QStringLiteral("#7986cb"), QStringLiteral("#8e24aa"),
                QStringLiteral("#e91e63"), QStringLiteral("#795548"), QStringLiteral("#616161")};
    }
    int resizeBorder() const { return 6; }
    qreal fadedOpacity() const { return 0.5; }
    int minEventHeight() const { return 20; }
    int cascadeIndent() const { return 14; }
    qreal fineGlyphStroke() const { return 1.6; }
    int logoLift() const { return 1; }
    qreal todayShare() const { return 1.6; }
    int sidebarWidth() const { return 240; }
    int listRowHeight() const { return 28; }
    int smallGlyphSize() const { return 10; }
    qreal smallGlyphStroke() const { return 1.6; }
    int monthChipHeight() const { return 20; }
    int miniDaySize() const { return 26; }

Q_SIGNALS:
    void changed();
    void textScaleChanged();

private:
    explicit ThemeController(QObject *parent = nullptr);
    void reloadWatchedFile();
    [[nodiscard]] int scaled(int pixels) const { return int(std::lround(pixels * textScale())); }
    qreal m_desktopTextScale = 1;
    qreal m_userTextScale = 1;

    greylock::ThemeSpec m_spec;
    QStringList m_warnings;
    QString m_watchedPath;
    QFileSystemWatcher *m_watcher;
};

} // namespace callie
