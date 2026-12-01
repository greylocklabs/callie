#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

using namespace Qt::StringLiterals;

class TestSettingsDoc : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void documentsEveryKey();
};

namespace {

QString readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll());
}

} // namespace

void TestSettingsDoc::documentsEveryKey()
{
    // Every key Settings reads, as `section/key`, has a row under its section in SETTINGS.md,
    // and those kept in local.ini say so in theirs.
    const QString source =
        readFile(QStringLiteral(CALLIE_SOURCE_DIR) + u"/src/core/Settings.cpp"_s);
    const QString doc = readFile(QStringLiteral(CALLIE_SOURCE_DIR) + u"/docs/SETTINGS.md"_s);
    QVERIFY(!source.isEmpty() && !doc.isEmpty());

    QHash<QString, QString> rows;
    QString section;
    static const QRegularExpression heading(uR"(^### \[(\w+)\])"_s);
    static const QRegularExpression row(uR"(^\| `(\w+)` +\|)"_s);
    for (const QString &line : doc.split(u'\n')) {
        if (const QRegularExpressionMatch m = heading.match(line); m.hasMatch())
            section = m.captured(1);
        else if (const QRegularExpressionMatch r = row.match(line); r.hasMatch())
            rows.insert(section + u'/' + r.captured(1), line);
    }

    static const QRegularExpression constant(uR"re(const QString (k\w+) = u"(\w+/\w+)"_s;)re"_s);
    QHash<QString, QString> keys;
    for (auto it = constant.globalMatch(source); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        keys.insert(m.captured(1), m.captured(2));
    }
    QVERIFY(keys.size() > 30);
    for (const QString &key : std::as_const(keys))
        QVERIFY2(rows.contains(key), qPrintable(key + u" is not in docs/SETTINGS.md"_s));

    static const QRegularExpression local(uR"(const QStringList kLocalKeys\{([^}]*)\})"_s);
    const QRegularExpressionMatch list = local.match(source);
    QVERIFY(list.hasMatch());
    for (QString name : list.captured(1).split(u',', Qt::SkipEmptyParts)) {
        name = name.trimmed();
        QVERIFY2(keys.contains(name), qPrintable(name));
        QVERIFY2(rows.value(keys.value(name)).contains(u"local.ini"_s),
                 qPrintable(keys.value(name) + u" does not say it is in local.ini"_s));
    }
}

QTEST_GUILESS_MAIN(TestSettingsDoc)
#include "tst_settingsdoc.moc"
