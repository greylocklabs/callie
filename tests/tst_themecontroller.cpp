#include "DesktopTextScale.h"
#include "ThemeController.h"

#include "greylock/Color.h"
#include "greylock/ThemeLoader.h"

#include <QDir>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

using namespace callie;
using namespace Qt::StringLiterals;

namespace {

void writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(contents);
}

} // namespace

class TestThemeController : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void scalesItsTextAsTheDesktopAndSettingsSay();
    void readsTheDesktopsTextSize();
    void startsWithDefaultTheme();
    void loadsAFileAndReloadsOnEdit();
    void brokenEditKeepsLastGoodTheme();
    void calendarColorRespectsHarmonizeSetting();
    void builtInIdIgnoresSameNamedFile();
    void stickerColorsShareTheCalendarHue();
    void unfittedInkPicksTheReadableOne();
    void everyBuiltInThemeReads();
    void bundledFontsAreAvailable();
};

void TestThemeController::startsWithDefaultTheme()
{
    QCOMPARE(ThemeController::instance()->name(), greylock::ThemeLoader::defaultTheme().name);
}

void TestThemeController::loadsAFileAndReloadsOnEdit()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("mine.toml"));
    writeFile(path, "[theme]\nname = \"Mine\"\n[colors]\naccent = \"#5b8def\"\n");

    ThemeController *theme = ThemeController::instance();
    QVERIFY(theme->load(path).isEmpty());
    QCOMPARE(theme->name(), QStringLiteral("Mine"));
    QCOMPARE(theme->accent(), QColor("#5b8def"));

    QSignalSpy changed(theme, &ThemeController::changed);
    writeFile(path, "[theme]\nname = \"Mine\"\n[colors]\naccent = \"#2fa98c\"\n");
    QVERIFY(changed.wait(3000));
    QCOMPARE(theme->accent(), QColor("#2fa98c"));
}

void TestThemeController::brokenEditKeepsLastGoodTheme()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("mine.toml"));
    writeFile(path, "[colors]\naccent = \"#5b8def\"\n");
    ThemeController *theme = ThemeController::instance();
    QVERIFY(theme->load(path).isEmpty());

    QSignalSpy changed(theme, &ThemeController::changed);
    writeFile(path, "[colors]\naccent = \n");
    QTest::qWait(500);
    QCOMPARE(changed.size(), 0);
    QCOMPARE(theme->accent(), QColor("#5b8def"));
}

void TestThemeController::calendarColorRespectsHarmonizeSetting()
{
    ThemeController *theme = ThemeController::instance();
    const QColor source("#039be5");
    QVariantMap settings = theme->calendar();
    QVERIFY(theme->calendarColor(source, settings) != source);

    settings[QStringLiteral("harmonize")] = false;
    QCOMPARE(theme->calendarColor(source, settings), source);
}

void TestThemeController::builtInIdIgnoresSameNamedFile()
{
    // A file called "callie" in the working directory must not be mistaken for
    // the built-in theme of that name and watched in its place.
    QTemporaryDir dir;
    const QString previous = QDir::currentPath();
    QDir::setCurrent(dir.path());
    const QString impostor = dir.filePath(QStringLiteral("callie"));
    writeFile(impostor, "not a theme");

    ThemeController *theme = ThemeController::instance();
    QVERIFY(theme->load(QStringLiteral("callie")).isEmpty());
    QSignalSpy changed(theme, &ThemeController::changed);
    writeFile(impostor, "[theme]\nname = \"Impostor\"\n");
    QTest::qWait(500);
    QCOMPARE(changed.size(), 0);
    QCOMPARE(theme->name(), QStringLiteral("Callie"));

    QDir::setCurrent(previous);
}

void TestThemeController::stickerColorsShareTheCalendarHue()
{
    ThemeController *theme = ThemeController::instance();
    const QColor source(QStringLiteral("#5B8DEF"));
    const QVariantMap calendar = theme->calendar();
    const greylock::color::Oklch fill =
        greylock::color::toOklch(theme->calendarColor(source, calendar));
    const greylock::color::Oklch ink =
        greylock::color::toOklch(theme->calendarInk(source, calendar));
    const greylock::color::Oklch edge =
        greylock::color::toOklch(theme->calendarEdge(source, calendar));

    QVERIFY(ink.lightness < edge.lightness);
    QVERIFY(edge.lightness < fill.lightness);
    QVERIFY(std::abs(ink.hue - fill.hue) < 6);
    QVERIFY(std::abs(edge.hue - fill.hue) < 6);
    QVERIFY(greylock::color::contrastRatio(theme->calendarInk(source, calendar),
                                           theme->calendarColor(source, calendar)) >= 4.5);
}

void TestThemeController::unfittedInkPicksTheReadableOne()
{
    ThemeController *theme = ThemeController::instance();
    QVariantMap calendar = theme->calendar();
    calendar.insert(QStringLiteral("harmonize"), false);

    QCOMPARE(theme->calendarInk(QColor(QStringLiteral("#ffe680")), calendar), QColor(0, 0, 0));
    QCOMPARE(theme->calendarInk(QColor(QStringLiteral("#202060")), calendar),
             QColor(255, 255, 255));
    QVERIFY(theme->calendarEdge(QColor(QStringLiteral("#ffe680")), calendar).lightness() <
            QColor(QStringLiteral("#ffe680")).lightness());
}

void TestThemeController::everyBuiltInThemeReads()
{
    ThemeController *theme = ThemeController::instance();
    for (const QString &id : greylock::ThemeLoader::builtInIds()) {
        QVERIFY2(theme->load(id).isEmpty(), qPrintable(id));
        // Text, accents and sticker ink all meet the contrast Callie asks of any theme.
        QVERIFY2(theme->warnings().isEmpty(),
                 qPrintable(id + u": "_s + theme->warnings().join(u"; "_s)));
        // A filled red button's label reads as body text does.
        QVERIFY2(greylock::color::contrastRatio(theme->dangerText(), theme->danger()) >= 4.5,
                 qPrintable(id));
        QCOMPARE(theme->dangerText() == theme->text() || theme->dangerText() == theme->bg(), true);
    }
    QVERIFY(theme->load(QStringLiteral("callie")).isEmpty());
}

void TestThemeController::bundledFontsAreAvailable()
{
    ThemeController::instance();
    // The bundled fonts, or the same typefaces installed on the system, which Qt then lists by
    // foundry, as "Nunito [NeWT]", rather than a stand-in.
    for (const QString &family : {QStringLiteral("Nunito"), QStringLiteral("Fraunces")}) {
        const QString found = QFontInfo(QFont(family)).family();
        QVERIFY2(found == family || found.startsWith(family + QStringLiteral(" [")),
                 qPrintable(found));
    }
}

void TestThemeController::scalesItsTextAsTheDesktopAndSettingsSay()
{
    ThemeController *theme = ThemeController::instance();
    QCOMPARE(theme->textLg(), 15);
    QSignalSpy changed(theme, &ThemeController::textScaleChanged);
    theme->setDesktopTextScale(1.25);
    theme->setUserTextScale(1.2);
    QCOMPARE(changed.size(), 2);
    QCOMPARE(theme->textScale(), 1.5);
    QCOMPARE(theme->textLg(), 23);
    QCOMPARE(theme->textSm(), 18);
    QCOMPARE(theme->textDate(), 27);
    // Spacing stays as it is.
    QCOMPARE(theme->space4(), 12);
    theme->setDesktopTextScale(1);
    theme->setUserTextScale(1);
    QCOMPARE(theme->textLg(), 15);
}

void TestThemeController::readsTheDesktopsTextSize()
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

QTEST_MAIN(TestThemeController)
#include "tst_themecontroller.moc"
