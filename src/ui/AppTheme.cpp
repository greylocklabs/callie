#include "AppTheme.h"

#include "greylock/Color.h"

#include <QCoreApplication>

namespace callie {

AppTheme::AppTheme(QObject *parent) : QObject(parent)
{
    // The values here come from the same theme file as the shared ones, so they change with them.
    connect(&theme(), &greylock::ui::Theme::changed, this, &AppTheme::changed);
    connect(&theme(), &greylock::ui::Theme::textScaleChanged, this, &AppTheme::textScaleChanged);
}

AppTheme *AppTheme::instance()
{
    static AppTheme *appTheme = new AppTheme(QCoreApplication::instance());
    return appTheme;
}

AppTheme *AppTheme::create(QQmlEngine *, QJSEngine *)
{
    AppTheme *appTheme = instance();
    QJSEngine::setObjectOwnership(appTheme, QJSEngine::CppOwnership);
    return appTheme;
}

QColor AppTheme::calendarColor(const QColor &source, const QVariantMap &calendar) const
{
    if (!calendar.value(QStringLiteral("harmonize")).toBool())
        return source;
    return greylock::color::harmonize(source,
                                      calendar.value(QStringLiteral("lightness")).toDouble(),
                                      calendar.value(QStringLiteral("chroma")).toDouble());
}

QColor AppTheme::calendarInk(const QColor &source, const QVariantMap &calendar) const
{
    if (!calendar.value(QStringLiteral("harmonize")).toBool()) {
        // An unfitted color can be anything, so pick whichever of black and
        // white reads better on it.
        const QColor black(0, 0, 0), white(255, 255, 255);
        return greylock::color::contrastRatio(black, source) >=
                       greylock::color::contrastRatio(white, source)
                   ? black
                   : white;
    }
    return greylock::color::harmonize(source,
                                      calendar.value(QStringLiteral("inkLightness")).toDouble(),
                                      calendar.value(QStringLiteral("inkChroma")).toDouble());
}

QColor AppTheme::calendarEdge(const QColor &source, const QVariantMap &calendar) const
{
    if (!calendar.value(QStringLiteral("harmonize")).toBool())
        return source.darker(150);
    return greylock::color::harmonize(source,
                                      calendar.value(QStringLiteral("edgeLightness")).toDouble(),
                                      calendar.value(QStringLiteral("edgeChroma")).toDouble());
}

QVariantMap AppTheme::calendar() const
{
    const greylock::ThemeSpec::Calendar &c = spec().calendar;
    return {{QStringLiteral("harmonize"), c.harmonize},
            {QStringLiteral("lightness"), c.lightness},
            {QStringLiteral("chroma"), c.chroma},
            {QStringLiteral("inkLightness"), c.inkLightness},
            {QStringLiteral("inkChroma"), c.inkChroma},
            {QStringLiteral("edgeLightness"), c.edgeLightness},
            {QStringLiteral("edgeChroma"), c.edgeChroma}};
}

} // namespace callie
