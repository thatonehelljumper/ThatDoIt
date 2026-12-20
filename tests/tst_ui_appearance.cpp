#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"

#include <QDir>
#include <QGuiApplication>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

using namespace ThatDoIt;

class UiAppearanceTest final : public QObject
{
    Q_OBJECT

    QTemporaryDir m_settingsDirectory;

private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("ThatDoItTests"));
        QCoreApplication::setApplicationName(QStringLiteral("UiAppearance"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
    }

    void init()
    {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void systemModeFollowsStyleHintsChanges()
    {
        auto *application = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
        QVERIFY(application != nullptr);
        QStyleHints *styleHints = application->styleHints();
        const Qt::ColorScheme originalScheme = styleHints->colorScheme();

        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        QCOMPARE(adapter.themeMode(), QStringLiteral("system"));
        if (originalScheme != Qt::ColorScheme::Unknown)
            QCOMPARE(adapter.effectiveDark(), originalScheme == Qt::ColorScheme::Dark);

        QSignalSpy appearanceSpy(&adapter, &RepositoryAdapter::appearanceChanged);
        styleHints->setColorScheme(Qt::ColorScheme::Dark);
        if (styleHints->colorScheme() != Qt::ColorScheme::Dark) {
            styleHints->setColorScheme(originalScheme);
            QSKIP("The current platform theme does not support color scheme requests.");
        }
        QTRY_VERIFY(adapter.effectiveDark());

        styleHints->setColorScheme(Qt::ColorScheme::Light);
        QTRY_VERIFY(!adapter.effectiveDark());
        QVERIFY(appearanceSpy.count() >= 1);

        adapter.setThemeMode(QStringLiteral("dark"));
        styleHints->setColorScheme(Qt::ColorScheme::Light);
        QTest::qWait(50);
        QVERIFY(adapter.effectiveDark());

        adapter.setThemeMode(QStringLiteral("light"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#4b3f8f"));
        QVERIFY(!adapter.effectiveDark());
        styleHints->setColorScheme(Qt::ColorScheme::Dark);
        QTest::qWait(50);
        QVERIFY(!adapter.effectiveDark());

        adapter.setThemeMode(QStringLiteral("dark"));
        adapter.setAccentColor(QStringLiteral("#ffffff"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#ffffff"));
        adapter.setThemeMode(QStringLiteral("light"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#000000"));
        adapter.setThemeMode(QStringLiteral("dark"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#ffffff"));

        adapter.setAccentColor(QStringLiteral("#7d3868"));
        QVERIFY(adapter.effectiveDark());
        adapter.setThemeMode(QStringLiteral("light"));
        QVERIFY(!adapter.effectiveDark());
        QCOMPARE(adapter.accentColor(), QStringLiteral("#7d3868"));
        adapter.setThemeMode(QStringLiteral("system"));
        QTRY_VERIFY(adapter.effectiveDark());
        QCOMPARE(adapter.accentColor(), QStringLiteral("#7d3868"));

        styleHints->setColorScheme(originalScheme == Qt::ColorScheme::Unknown ? Qt::ColorScheme::Light : originalScheme);
    }

};

QTEST_MAIN(UiAppearanceTest)

#include "tst_ui_appearance.moc"
