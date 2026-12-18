#include "AppTheme.h"
#include "DesktopTextScale.h"

#include "greylock/Color.h"
#include "greylock/ThemeLoader.h"
#include "greylock/ui/Theme.h"

#include <QSignalSpy>
#include <QTest>

#include <cmath>

using namespace callie;
using namespace Qt::StringLiterals;

/// Callie's own theme values, on top of core's shared Theme, which core's tests cover.
class TestAppTheme : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void changesWithTheSharedTheme();
    void calendarColorRespectsHarmonizeSetting();
    void stickerColorsShareTheCalendarHue();
    void unfittedInkPicksTheReadableOne();
    void readsTheDesktopsTextSize();
};

void TestAppTheme::changesWithTheSharedTheme()
{
    greylock::ui::Theme &theme = *greylock::ui::Theme::instance();
    AppTheme &appTheme = *AppTheme::instance();
    QSignalSpy changed(&appTheme, &AppTheme::changed);
    QSignalSpy scaled(&appTheme, &AppTheme::textScaleChanged);
    QVERIFY(theme.load(u"minimal"_s).isEmpty());
    QCOMPARE(changed.size(), 1);
    theme.setUserTextScale(1.5);
    QCOMPARE(scaled.size(), 1);
    QCOMPARE(appTheme.textDate(), 27);
    theme.setUserTextScale(1);
    QVERIFY(theme.load(u"callie"_s).isEmpty());
}

void TestAppTheme::calendarColorRespectsHarmonizeSetting()
{
    const AppTheme &theme = *AppTheme::instance();
    const QColor source("#039be5");
    QVariantMap settings = theme.calendar();
    QVERIFY(theme.calendarColor(source, settings) != source);

    settings[u"harmonize"_s] = false;
    QCOMPARE(theme.calendarColor(source, settings), source);
}

void TestAppTheme::stickerColorsShareTheCalendarHue()
{
    const AppTheme &theme = *AppTheme::instance();
    const QColor source(u"#5B8DEF"_s);
    const QVariantMap calendar = theme.calendar();
    const greylock::color::Oklch fill =
        greylock::color::toOklch(theme.calendarColor(source, calendar));
    const greylock::color::Oklch ink =
        greylock::color::toOklch(theme.calendarInk(source, calendar));
    const greylock::color::Oklch edge =
        greylock::color::toOklch(theme.calendarEdge(source, calendar));

    QVERIFY(ink.lightness < edge.lightness);
    QVERIFY(edge.lightness < fill.lightness);
    QVERIFY(std::abs(ink.hue - fill.hue) < 6);
    QVERIFY(std::abs(edge.hue - fill.hue) < 6);
    QVERIFY(greylock::color::contrastRatio(theme.calendarInk(source, calendar),
                                           theme.calendarColor(source, calendar)) >= 4.5);
}

void TestAppTheme::unfittedInkPicksTheReadableOne()
{
    const AppTheme &theme = *AppTheme::instance();
    QVariantMap calendar = theme.calendar();
    calendar.insert(u"harmonize"_s, false);

    QCOMPARE(theme.calendarInk(QColor(u"#ffe680"_s), calendar), QColor(0, 0, 0));
    QCOMPARE(theme.calendarInk(QColor(u"#202060"_s), calendar), QColor(255, 255, 255));
    QVERIFY(theme.calendarEdge(QColor(u"#ffe680"_s), calendar).lightness() <
            QColor(u"#ffe680"_s).lightness());
}

void TestAppTheme::readsTheDesktopsTextSize()
{
    QCOMPARE(DesktopTextScale::scaleFrom(std::nullopt, QString()), 1.0);
    // GNOME's Large Text, KDE's font a size up, and both.
    QCOMPARE(DesktopTextScale::scaleFrom(1.25, QString()), 1.25);
    QCOMPARE(DesktopTextScale::scaleFrom(1.0, u"Noto Sans,12,-1,5,50,0,0,0,0,0"_s), 1.2);
    QCOMPARE(DesktopTextScale::scaleFrom(1.25, u"Noto Sans,12"_s), 1.5);
    // What makes no sense is the usual size, and the scale stays in bounds.
    QCOMPARE(DesktopTextScale::scaleFrom(0.0, u"Noto Sans"_s), 1.0);
    QCOMPARE(DesktopTextScale::scaleFrom(5.0, QString()), 3.0);
}

QTEST_MAIN(TestAppTheme)
#include "tst_apptheme.moc"
