#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"

#include <QtTest>

using namespace ThatDoIt;

class UiRepositoryTest : public QObject
{
    Q_OBJECT

    static Entry makeEntry(
        const Id &spaceId, const QDate &date, const QString &text,
        Entry::Kind kind = Entry::Kind::Point, const Id &parentId = Id())
    {
        Entry entry;
        entry.id = createId();
        entry.spaceId = spaceId;
        entry.parentId = parentId;
        entry.kind = kind;
        entry.text = text;
        entry.date = date;
        entry.createdAt = QDateTime::currentDateTimeUtc();
        return entry;
    }

    static QVector<Entry> topLevel(const QVector<Entry> &entries)
    {
        QVector<Entry> result;
        for (const Entry &entry : entries) {
            if (entry.isTopLevel())
                result.push_back(entry);
        }
        return result;
    }

private slots:
    void sharedSeedState()
    {
        MockAppRepository repository;
        QCOMPARE(repository.spaces().size(), 4);
        QVERIFY(repository.space(MockAppRepository::builtInDiaryId()).has_value());
        QVERIFY(!repository.entries(MockAppRepository::builtInDiaryId(), QDate::currentDate(), true).isEmpty());
        QVERIFY(!repository.upcomingEntries(QDate::currentDate(), 10).isEmpty());
        QVERIFY(!repository.search(QStringLiteral("макет")).isEmpty());
    }

    void creationIsFirstAndMoveUsesSameRecords()
    {
        MockAppRepository repository;
        const QDate date(2027, 3, 4);
        const Id spaceId = MockAppRepository::builtInDiaryId();
        Entry first = makeEntry(spaceId, date, QStringLiteral("Первая"));
        Entry second = makeEntry(spaceId, date, QStringLiteral("Вторая"));
        QString error;
        QVERIFY2(repository.createEntry(first, &error), qPrintable(error));
        QVERIFY2(repository.createEntry(second, &error), qPrintable(error));

        auto values = topLevel(repository.entries(spaceId, date, true));
        QCOMPARE(values.size(), 2);
        QCOMPARE(values.at(0).id, second.id);
        QCOMPARE(values.at(1).id, first.id);

        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        QVERIFY(adapter.moveEntry(second.id, 1));
        values = topLevel(repository.entries(spaceId, date, true));
        QCOMPARE(values.at(0).id, first.id);
        QCOMPARE(values.at(1).id, second.id);
        QCOMPARE(values.size(), 2);
    }

    void completionIsGroupedAndOnlyFiltersView()
    {
        MockAppRepository repository;
        const QDate date(2027, 3, 5);
        const Id spaceId = MockAppRepository::builtInDiaryId();
        Entry parent = makeEntry(spaceId, date, QStringLiteral("Родитель"), Entry::Kind::Task);
        QString error;
        QVERIFY(repository.createEntry(parent, &error));
        Entry first = makeEntry(spaceId, date, QStringLiteral("Один"), Entry::Kind::Task, parent.id);
        Entry second = makeEntry(spaceId, date, QStringLiteral("Два"), Entry::Kind::Task, parent.id);
        QVERIFY(repository.createEntry(first, &error));
        QVERIFY(repository.createEntry(second, &error));

        QVERIFY(repository.setEntryCompleted(parent.id, true, &error));
        QVERIFY(repository.entry(first.id)->isCompleted());
        QVERIFY(repository.entry(second.id)->isCompleted());
        QVERIFY(repository.entries(spaceId, date, false).isEmpty());
        QCOMPARE(repository.entries(spaceId, date, true).size(), 3);
        QCOMPARE(repository.daySummary(spaceId, date).total, 1);
        QCOMPARE(repository.daySummary(spaceId, date).completed, 1);

        QVERIFY(repository.setEntryCompleted(first.id, false, &error));
        QVERIFY(!repository.entry(parent.id)->isCompleted());
        QVERIFY(repository.setEntryCompleted(first.id, true, &error));
        QVERIFY(repository.entry(parent.id)->isCompleted());

        Entry tooDeep = makeEntry(spaceId, date, QStringLiteral("Глубже"), Entry::Kind::Task, first.id);
        QVERIFY(!repository.createEntry(tooDeep));
    }

    void movingDateKeepsIdentityChildrenAndHistory()
    {
        MockAppRepository repository;
        const Id spaceId = MockAppRepository::builtInDiaryId();
        const QDate oldDate = QDate::currentDate().addDays(-10);
        const QDate newDate = QDate::currentDate().addDays(10);
        Entry parent = makeEntry(spaceId, oldDate, QStringLiteral("Старая запись"), Entry::Kind::Point);
        QString error;
        QVERIFY(repository.createEntry(parent, &error));
        Entry child = makeEntry(spaceId, oldDate, QStringLiteral("Подпункт"), Entry::Kind::Point, parent.id);
        QVERIFY(repository.createEntry(child, &error));
        QVERIFY(repository.setEntryCompleted(parent.id, true, &error));

        const auto history = repository.history(spaceId, QDate::currentDate(), 30);
        bool found = false;
        for (const DaySummary &summary : history) {
            if (summary.date == oldDate) {
                found = true;
                QCOMPARE(summary.total, 1);
                QCOMPARE(summary.completed, 1);
            }
        }
        QVERIFY(found);

        QVERIFY(repository.setEntryDate(parent.id, newDate, &error));
        QCOMPARE(repository.entry(parent.id)->date, newDate);
        QCOMPARE(repository.entry(child.id)->date, newDate);
        QVERIFY(repository.entries(spaceId, oldDate, true).isEmpty());
        QCOMPARE(repository.entries(spaceId, newDate, true).size(), 2);
        QCOMPARE(repository.entries(spaceId, newDate, true).at(0).id, parent.id);
    }

    void adapterSupportsRealMockScenarios()
    {
        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("1.2.3"));
        const QSignalSpy revisions(&adapter, &RepositoryAdapter::revisionChanged);
        const QString date = QStringLiteral("2027-04-01");
        const QString id = adapter.createEntry(adapter.diarySpaceId(), date, true,
            QStringLiteral("Задача через адаптер"), QStringLiteral("Описание"), QStringLiteral("12:40"));
        QVERIFY(!id.isEmpty());
        QVERIFY(revisions.count() > 0);
        QCOMPARE(adapter.entry(id).value(QStringLiteral("time")).toString(), QStringLiteral("12:40"));
        QVERIFY(adapter.setEntryDescription(id, QStringLiteral("Изменено")));
        QCOMPARE(adapter.search(QStringLiteral("Изменено")).size(), 1);
        QVERIFY(adapter.setEntryDate(id, QStringLiteral("2027-04-02")));
        QCOMPARE(adapter.entry(id).value(QStringLiteral("date")).toString(), QStringLiteral("2027-04-02"));
        QVERIFY(adapter.deleteEntry(id));
        QVERIFY(adapter.entry(id).isEmpty());

        QCOMPARE(adapter.unreadNotifications(), 2);
        adapter.markAllNotificationsRead();
        QCOMPARE(adapter.unreadNotifications(), 0);
        adapter.setShowCompleted(true);
        QVERIFY(adapter.showCompleted());
        adapter.setProfileName(QStringLiteral("Тест"));
        QCOMPARE(adapter.profileName(), QStringLiteral("Тест"));
        const QVariantList devices = adapter.devices();
        QCOMPARE(devices.size(), 2);
        const QString phoneId = devices.at(1).toMap().value(QStringLiteral("id")).toString();
        QVERIFY(adapter.renameDevice(phoneId, QStringLiteral("Мой телефон")));
        QVERIFY(adapter.revokeDevice(phoneId));
        QVERIFY(adapter.devices().at(1).toMap().value(QStringLiteral("revoked")).toBool());
    }

    void invalidInputReportsError()
    {
        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        QVERIFY(adapter.createEntry(adapter.diarySpaceId(), QStringLiteral("not-a-date"), false,
            QStringLiteral("Пункт")).isEmpty());
        QVERIFY(!adapter.lastError().isEmpty());
        QVERIFY(adapter.createSpace(QStringLiteral(" ")).isEmpty());
        QVERIFY(!adapter.lastError().isEmpty());
    }
};

QTEST_GUILESS_MAIN(UiRepositoryTest)

#include "tst_ui_repository.moc"
