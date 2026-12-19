#include "storage/SqliteRepository.h"
#include "sync/SyncProtocol.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <memory>

using namespace ThatDoIt;

namespace {

class TemporaryPaths final : public IStoragePaths
{
public:
    explicit TemporaryPaths(QString path)
        : m_path(std::move(path))
    {
    }

    [[nodiscard]] QString dataDirectory() const override
    {
        return m_path;
    }

private:
    QString m_path;
};

struct Fixture
{
    QTemporaryDir directory;
    std::unique_ptr<SqliteRepository> repository;
    QString error;

    Fixture()
    {
        repository = std::make_unique<SqliteRepository>(
            std::make_unique<TemporaryPaths>(directory.path()));
    }

    bool open()
    {
        return directory.isValid() && repository->open(&error);
    }
};

QDateTime fixedTimestamp()
{
    return QDateTime(QDate(2026, 1, 1), QTime(8, 0), Qt::UTC);
}

Space makeCategory(const QString &name = QStringLiteral("Работа"))
{
    Space space;
    space.id = createId();
    space.name = name;
    space.kind = Space::Kind::Category;
    space.syncScope = Space::SyncScope::UserDevices;
    space.createdAt = fixedTimestamp();
    return space;
}

Entry makeEntry(
    const Id &spaceId,
    const QDate &date,
    const QString &text,
    Entry::Kind kind = Entry::Kind::Point)
{
    Entry entry;
    entry.id = createId();
    entry.spaceId = spaceId;
    entry.kind = kind;
    entry.text = text;
    entry.date = date;
    entry.position = 500;
    entry.createdAt = fixedTimestamp();
    return entry;
}

QVector<Operation> localOperations(const std::unique_ptr<SqliteRepository> &repository)
{
    return repository->operations(repository->deviceId(), 1, repository->lastSequence(repository->deviceId()));
}

int countOperations(const QVector<Operation> &operations, const QString &type)
{
    return static_cast<int>(std::count_if(operations.cbegin(), operations.cend(), [&type](const Operation &operation) {
        return operation.type == type;
    }));
}

} // namespace

class StorageTest : public QObject
{
    Q_OBJECT

private slots:
    void initializesDiaryAndPersistsIdentityAndEntries()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Id deviceId;
        Id authorId;
        Id entryId;

        {
            SqliteRepository repository(std::make_unique<TemporaryPaths>(directory.path()));
            QString error;
            QVERIFY2(repository.open(&error), qPrintable(error));
            QVERIFY(repository.isOpen());
            QCOMPARE(repository.schemaVersion(), 7);
            QVERIFY(isValidId(repository.deviceId()));
            QVERIFY(isValidId(repository.authorId()));
            deviceId = repository.deviceId();
            authorId = repository.authorId();

            const QVector<Space> spaces = repository.spaces();
            QCOMPARE(spaces.size(), 1);
            QCOMPARE(spaces.front().id, SqliteRepository::builtInDiaryId());
            QCOMPARE(spaces.front().kind, Space::Kind::Diary);
            QCOMPARE(repository.lastSequence(deviceId), Operation::Sequence(0));

            Entry point = makeEntry(SqliteRepository::builtInDiaryId(), QDate(2026, 1, 2), QStringLiteral("Сохранить меня"));
            entryId = point.id;
            QVERIFY2(repository.createEntry(point, &error), qPrintable(error));
            QCOMPARE(repository.lastSequence(deviceId), Operation::Sequence(1));
        }

        {
            SqliteRepository repository(std::make_unique<TemporaryPaths>(directory.path()));
            QString error;
            QVERIFY2(repository.open(&error), qPrintable(error));
            QCOMPARE(repository.schemaVersion(), 7);
            QCOMPARE(repository.deviceId(), deviceId);
            QCOMPARE(repository.authorId(), authorId);
            const auto restored = repository.entry(entryId);
            QVERIFY(restored);
            QCOMPARE(restored->text, QStringLiteral("Сохранить меня"));
            QVERIFY2(repository.setEntryText(entryId, QStringLiteral("После перезапуска"), &error), qPrintable(error));

            const QVector<Operation> operations = repository.operations(deviceId, 1, 2);
            QCOMPARE(operations.size(), 2);
            QCOMPARE(operations[0].sequence, Operation::Sequence(1));
            QCOMPARE(operations[1].sequence, Operation::Sequence(2));
            QCOMPARE(operations[1].causalState.value(deviceId), Operation::Sequence(1));
            QCOMPARE(repository.receivedSequences().value(deviceId), Operation::Sequence(2));
        }
    }

    void createsAnyDateAtFirstPositionInIndependentSpaces()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate today(2026, 2, 10);

        Entry first = makeEntry(diaryId, today, QStringLiteral("Первый"));
        Entry second = makeEntry(diaryId, today, QStringLiteral("Новый первый"));
        QVERIFY2(repository.createEntry(first, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(second, &fixture.error), qPrintable(fixture.error));

        const QVector<Entry> day = repository.entries(diaryId, today, false);
        QCOMPARE(day.size(), 2);
        QCOMPARE(day[0].id, second.id);
        QCOMPARE(day[0].position, qint64(0));
        QCOMPARE(day[1].id, first.id);
        QCOMPARE(day[1].position, qint64(1));

        Entry child = makeEntry(diaryId, today, QStringLiteral("Дочерняя запись"));
        child.parentId = first.id;
        Entry newest = makeEntry(diaryId, today, QStringLiteral("Первая группа"));
        QVERIFY2(repository.createEntry(child, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(newest, &fixture.error), qPrintable(fixture.error));
        const QVector<Entry> groupedDay = repository.entries(diaryId, today, false);
        QCOMPARE(groupedDay.size(), 4);
        QCOMPARE(groupedDay.front().id, newest.id);
        QVERIFY(groupedDay.front().isTopLevel());

        Space work = makeCategory();
        QVERIFY2(repository.createSpace(work, &fixture.error), qPrintable(fixture.error));
        Entry workEntry = makeEntry(work.id, today, QStringLiteral("Только в работе"));
        QVERIFY2(repository.createEntry(workEntry, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.entries(work.id, today, false).size(), 1);
        QCOMPARE(repository.entries(diaryId, today, false).size(), 4);
        QCOMPARE(repository.entries(work.id, today, false).front().spaceId, work.id);

        Entry past = makeEntry(diaryId, QDate(2024, 12, 31), QStringLiteral("Из бумажного дневника"));
        past.completedAt = fixedTimestamp();
        Entry future = makeEntry(diaryId, QDate(2027, 1, 1), QStringLiteral("Будущее"));
        QVERIFY2(repository.createEntry(past, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(future, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.entries(diaryId, past.date, true).front().id, past.id);
        QVERIFY(repository.entries(diaryId, past.date, false).isEmpty());
        QCOMPARE(repository.entries(diaryId, future.date, false).front().position, qint64(0));

        QVERIFY2(repository.setEntryPosition(first.id, 20, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.entry(first.id)->position, qint64(20));
    }

    void supportsTaskFieldsAndOrdinarySearch()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();

        Entry task = makeEntry(diaryId, QDate(2026, 3, 5), QStringLiteral("Купить продукты"), Entry::Kind::Task);
        task.description = QStringLiteral("Молоко и хлеб");
        task.time = QTime(9, 30);
        QVERIFY2(repository.createEntry(task, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.entry(task.id)->description, task.description);
        QCOMPARE(repository.entry(task.id)->time, task.time);

        QVERIFY2(repository.setEntryText(task.id, QStringLiteral("Купить продукты домой"), &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.setEntryDescription(task.id, QStringLiteral("Хлеб и сыр"), &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.setEntryTime(task.id, QTime(18, 5), &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.entry(task.id)->time, QTime(18, 5));
        QCOMPARE(localOperations(fixture.repository).back().type, QStringLiteral("entry.set_time"));
        QCOMPARE(CausalMerge::mutationField(localOperations(fixture.repository).back()), QStringLiteral("time"));
        QVERIFY2(repository.setEntryTime(task.id, QTime(), &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(task.id)->time.isNull());
        QVERIFY(!repository.setEntryTime(task.id, QTime(12, 30, 1), &fixture.error));
        QCOMPARE(repository.search(QStringLiteral("ПРОДУКТЫ")).size(), 1);
        QCOMPARE(repository.search(QStringLiteral("сыр")).front().id, task.id);
        QVERIFY(repository.search(QStringLiteral("отсутствующий текст")).isEmpty());
        QVERIFY(repository.search(QStringLiteral("   ")).isEmpty());

        Entry point = makeEntry(diaryId, task.date, QStringLiteral("Пункт"));
        QVERIFY2(repository.createEntry(point, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.setEntryDescription(point.id, QStringLiteral("Недопустимо"), &fixture.error));
        QVERIFY(!repository.setEntryTime(point.id, QTime(9, 0), &fixture.error));
        QVERIFY(repository.entry(point.id)->description.isNull());
        QVERIFY(repository.entry(point.id)->time.isNull());
    }

    void enforcesSingleLevelAndSafeParentChanges()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate date(2026, 4, 1);

        Entry parent = makeEntry(diaryId, date, QStringLiteral("Родитель"), Entry::Kind::Task);
        Entry child = makeEntry(diaryId, date, QStringLiteral("Ребёнок"), Entry::Kind::Task);
        child.parentId = parent.id;
        Entry grandchild = makeEntry(diaryId, date, QStringLiteral("Второй уровень"), Entry::Kind::Task);
        grandchild.parentId = child.id;
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(child, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.createEntry(grandchild, &fixture.error));
        QVERIFY(!repository.entry(grandchild.id));

        Entry moving = makeEntry(diaryId, QDate(2026, 4, 8), QStringLiteral("Переносимый"), Entry::Kind::Task);
        QVERIFY2(repository.createEntry(moving, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.setEntryParent(moving.id, child.id, &fixture.error));
        QVERIFY(!repository.setEntryParent(parent.id, moving.id, &fixture.error));
        QVERIFY2(repository.setEntryParent(moving.id, parent.id, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.entry(moving.id)->parentId, parent.id);
        QCOMPARE(repository.entry(moving.id)->date, date);
        QVERIFY2(repository.setEntryParent(moving.id, QString(), &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(moving.id)->isTopLevel());

        Entry invalidChild = makeEntry(diaryId, date, QStringLiteral("С описанием"), Entry::Kind::Task);
        invalidChild.parentId = parent.id;
        invalidChild.description = QStringLiteral("Детям нельзя");
        QVERIFY(!repository.createEntry(invalidChild, &fixture.error));
    }

    void completesParentGroupAtomicallyWithOperationsPerEntity()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate date(2026, 5, 1);

        Entry parent = makeEntry(diaryId, date, QStringLiteral("Группа"));
        Entry firstChild = makeEntry(diaryId, date, QStringLiteral("Первая часть"));
        Entry secondChild = makeEntry(diaryId, date, QStringLiteral("Вторая часть"));
        firstChild.parentId = parent.id;
        secondChild.parentId = parent.id;
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(firstChild, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(secondChild, &fixture.error), qPrintable(fixture.error));

        const Operation::Sequence before = repository.lastSequence(repository.deviceId());
        QVERIFY2(repository.setEntryCompleted(parent.id, true, &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(parent.id)->isCompleted());
        QVERIFY(repository.entry(firstChild.id)->isCompleted());
        QVERIFY(repository.entry(secondChild.id)->isCompleted());
        QCOMPARE(repository.entry(parent.id)->completedAt, repository.entry(firstChild.id)->completedAt);
        QCOMPARE(repository.entry(parent.id)->completedAt, repository.entry(secondChild.id)->completedAt);
        QVERIFY(repository.entries(diaryId, date, false).isEmpty());

        const QVector<Operation> operations = repository.operations(
            repository.deviceId(), before + 1, repository.lastSequence(repository.deviceId()));
        QCOMPARE(operations.size(), 3);
        QCOMPARE(countOperations(operations, QStringLiteral("entry.set_completed")), 3);
        const QSet<Id> changedIds = {operations[0].entityId, operations[1].entityId, operations[2].entityId};
        QCOMPARE(changedIds, QSet<Id>({parent.id, firstChild.id, secondChild.id}));

        QVERIFY2(repository.setEntryCompleted(parent.id, false, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.entry(parent.id)->isCompleted());
        QVERIFY(!repository.entry(firstChild.id)->isCompleted());
        QVERIFY(!repository.entry(secondChild.id)->isCompleted());
        QCOMPARE(repository.entries(diaryId, date, false).size(), 3);
    }

    void childCompletionReconcilesParentAndHidesOnlyCompletedChild()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate date(2026, 5, 2);

        Entry parent = makeEntry(diaryId, date, QStringLiteral("Родитель"));
        Entry firstChild = makeEntry(diaryId, date, QStringLiteral("Один"));
        Entry secondChild = makeEntry(diaryId, date, QStringLiteral("Два"));
        firstChild.parentId = parent.id;
        secondChild.parentId = parent.id;
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(firstChild, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(secondChild, &fixture.error), qPrintable(fixture.error));

        QVERIFY2(repository.setEntryCompleted(firstChild.id, true, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.entry(parent.id)->isCompleted());
        QVector<Entry> active = repository.entries(diaryId, date, false);
        QCOMPARE(active.size(), 2);
        QVERIFY(!std::any_of(active.cbegin(), active.cend(), [&firstChild](const Entry &entry) { return entry.id == firstChild.id; }));

        QVERIFY2(repository.setEntryCompleted(secondChild.id, true, &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(parent.id)->isCompleted());
        QVERIFY2(repository.setEntryCompleted(firstChild.id, false, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.entry(parent.id)->isCompleted());
        QVERIFY(repository.entry(secondChild.id)->isCompleted());
    }

    void addingChildToCompletedParentReconcilesCompletion()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate date(2026, 5, 3);
        Entry parent = makeEntry(diaryId, date, QStringLiteral("Родитель"));
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.setEntryCompleted(parent.id, true, &fixture.error), qPrintable(fixture.error));

        Entry child = makeEntry(diaryId, date, QStringLiteral("Новая часть"));
        child.parentId = parent.id;
        QVERIFY2(repository.createEntry(child, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.entry(parent.id)->isCompleted());
        QVERIFY2(repository.setEntryCompleted(child.id, true, &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(parent.id)->isCompleted());
    }

    void historyAndMainSummaryCountOnlyTopLevelEntries()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate past(2026, 6, 1);
        const QDate today(2026, 6, 3);
        const QDate future(2026, 6, 4);

        Entry parent = makeEntry(diaryId, past, QStringLiteral("Итог дня"));
        Entry child = makeEntry(diaryId, past, QStringLiteral("Не увеличивает счётчик"));
        child.parentId = parent.id;
        Entry unfinished = makeEntry(diaryId, past, QStringLiteral("Невыполненное"));
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(child, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(unfinished, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.setEntryCompleted(parent.id, true, &fixture.error), qPrintable(fixture.error));

        const DaySummary pastSummary = repository.daySummary(diaryId, past);
        QCOMPARE(pastSummary.total, 2);
        QCOMPARE(pastSummary.completed, 1);
        Entry todayEntry = makeEntry(diaryId, today, QStringLiteral("Сегодня"));
        Entry futureEntry = makeEntry(diaryId, future, QStringLiteral("Завтра"));
        QVERIFY2(repository.createEntry(todayEntry, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(futureEntry, &fixture.error), qPrintable(fixture.error));

        const QVector<DaySummary> history = repository.history(diaryId, 30);
        QCOMPARE(history.size(), 3);
        QCOMPARE(history[0].date, future);
        QCOMPARE(history[1].date, today);
        QCOMPARE(history[2].date, past);
        QCOMPARE(history[2].total, 2);
        QCOMPARE(history[2].completed, 1);

        QCOMPARE(repository.daySummary(diaryId, today).total, 1);
        const QVector<Entry> upcoming = repository.upcomingEntries(today, 10);
        QCOMPARE(upcoming.size(), 2);
        QCOMPARE(upcoming[0].id, todayEntry.id);
        QCOMPARE(upcoming[1].id, futureEntry.id);
        QVERIFY(!std::any_of(upcoming.cbegin(), upcoming.cend(), [&child](const Entry &entry) { return entry.id == child.id; }));
    }

    void completedEntriesStayStoredAndDeletionUsesRestorableTombstones()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate date(2026, 7, 1);

        Entry parent = makeEntry(diaryId, date, QStringLiteral("Удаляемая группа"));
        Entry child = makeEntry(diaryId, date, QStringLiteral("Ребёнок группы"));
        child.parentId = parent.id;
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(child, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.setEntryCompleted(parent.id, true, &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(parent.id));
        QCOMPARE(repository.entries(diaryId, date, true).size(), 2);
        QVERIFY(repository.entries(diaryId, date, false).isEmpty());
        QCOMPARE(repository.daySummary(diaryId, date).completed, 1);

        QVERIFY2(repository.deleteEntry(parent.id, &fixture.error), qPrintable(fixture.error));
        QVERIFY(!repository.entry(parent.id));
        QVERIFY(!repository.entry(child.id));
        QVERIFY(repository.entries(diaryId, date, true).isEmpty());
        QCOMPARE(repository.daySummary(diaryId, date).total, 0);
        QVERIFY(repository.search(QStringLiteral("Удаляемая группа")).isEmpty());
        QVector<Operation> operations = localOperations(fixture.repository);
        QCOMPARE(countOperations(operations, QStringLiteral("entry.delete")), 2);

        QVERIFY2(repository.restoreEntry(parent.id, &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(parent.id));
        QVERIFY(repository.entry(child.id));
        QVERIFY(repository.entry(parent.id)->isCompleted());
        QCOMPARE(repository.daySummary(diaryId, date).total, 1);
        QCOMPARE(repository.daySummary(diaryId, date).completed, 1);
        operations = localOperations(fixture.repository);
        QCOMPARE(countOperations(operations, QStringLiteral("entry.restore")), 2);
    }

    void movesParentAndChildrenWithoutCopies()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate oldDate(2026, 8, 1);
        const QDate newDate(2026, 8, 15);

        Entry parent = makeEntry(diaryId, oldDate, QStringLiteral("Перенос без копии"));
        Entry child = makeEntry(diaryId, oldDate, QStringLiteral("Вместе с родителем"));
        child.parentId = parent.id;
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(child, &fixture.error), qPrintable(fixture.error));
        const Operation::Sequence before = repository.lastSequence(repository.deviceId());
        QVERIFY2(repository.setEntryDate(parent.id, newDate, &fixture.error), qPrintable(fixture.error));

        QVERIFY(repository.entries(diaryId, oldDate, true).isEmpty());
        QCOMPARE(repository.entries(diaryId, newDate, true).size(), 2);
        QCOMPARE(repository.entry(parent.id)->date, newDate);
        QCOMPARE(repository.entry(child.id)->date, newDate);
        QCOMPARE(repository.search(QStringLiteral("Перенос без копии")).size(), 1);
        const QVector<Operation> operations = repository.operations(
            repository.deviceId(), before + 1, repository.lastSequence(repository.deviceId()));
        QCOMPARE(operations.size(), 2);
        QCOMPARE(countOperations(operations, QStringLiteral("entry.set_date")), 2);
    }

    void categoriesAreFlatAndBuiltInDiaryIsReserved()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        Space work = makeCategory(QStringLiteral("Работа"));
        Space home = makeCategory(QStringLiteral("Дом"));
        QVERIFY2(repository.createSpace(work, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createSpace(home, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.spaces().size(), 3);

        Space explicitDiary = makeCategory(QStringLiteral("Ещё дневник"));
        explicitDiary.kind = Space::Kind::Diary;
        QVERIFY(!repository.createSpace(explicitDiary, &fixture.error));
        Space reserved = makeCategory(QStringLiteral("Подмена"));
        reserved.id = SqliteRepository::builtInDiaryId();
        QVERIFY(!repository.createSpace(reserved, &fixture.error));

        QVERIFY2(repository.renameSpace(work.id, QStringLiteral("Проекты"), &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.setSpaceSyncScope(work.id, Space::SyncScope::LocalOnly, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.space(work.id)->name, QStringLiteral("Проекты"));
        QCOMPARE(repository.space(work.id)->syncScope, Space::SyncScope::LocalOnly);
        QCOMPARE(repository.space(SqliteRepository::builtInDiaryId())->kind, Space::Kind::Diary);
    }

    void journalIsSequentialImmutableAndCausal()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        Space work = makeCategory();
        QVERIFY2(repository.createSpace(work, &fixture.error), qPrintable(fixture.error));
        Entry point = makeEntry(work.id, QDate(2026, 9, 1), QStringLiteral("Первая версия"));
        QVERIFY2(repository.createEntry(point, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.setEntryText(point.id, QStringLiteral("Вторая версия"), &fixture.error), qPrintable(fixture.error));

        const QVector<Operation> operations = localOperations(fixture.repository);
        QCOMPARE(operations.size(), 3);
        for (qsizetype index = 0; index < operations.size(); ++index)
            QCOMPARE(operations[index].sequence, Operation::Sequence(index + 1));
        QCOMPARE(operations[1].causalState.value(repository.deviceId()), Operation::Sequence(1));
        QCOMPARE(operations[2].causalState.value(repository.deviceId()), Operation::Sequence(2));
        QCOMPARE(repository.operations(repository.deviceId(), 2, 2).size(), 1);

        const QString connectionName = QStringLiteral("immutability_%1").arg(createId());
        {
            QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            database.setDatabaseName(repository.databasePath());
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(!query.exec(QStringLiteral("UPDATE operations SET type = 'space.rename'")));
            QVERIFY(!query.exec(QStringLiteral("DELETE FROM operations")));
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);
        QCOMPARE(repository.operation(operations.front().opId)->type, operations.front().type);

        Operation invalid = operations.back();
        invalid.opId = createId();
        invalid.sequence += 2;
        QVERIFY(!repository.appendLocal(invalid, &fixture.error));
        QCOMPARE(repository.lastSequence(repository.deviceId()), Operation::Sequence(3));
    }

    void remoteApplyIsIdempotentAndDoesNotCreateLocalOperations()
    {
        Fixture source;
        Fixture target;
        QVERIFY2(source.open(), qPrintable(source.error));
        QVERIFY2(target.open(), qPrintable(target.error));
        auto &sourceRepository = *source.repository;
        auto &targetRepository = *target.repository;

        Space work = makeCategory();
        Entry parent = makeEntry(work.id, QDate(2026, 10, 1), QStringLiteral("Исходный текст"), Entry::Kind::Task);
        Entry child = makeEntry(work.id, parent.date, QStringLiteral("Удалённый ребёнок"), Entry::Kind::Task);
        child.parentId = parent.id;
        QVERIFY2(sourceRepository.createSpace(work, &source.error), qPrintable(source.error));
        QVERIFY2(sourceRepository.createEntry(parent, &source.error), qPrintable(source.error));
        QVERIFY2(sourceRepository.createEntry(child, &source.error), qPrintable(source.error));
        QVERIFY2(sourceRepository.setEntryText(parent.id, QStringLiteral("Переданный текст"), &source.error), qPrintable(source.error));
        QVERIFY2(sourceRepository.setEntryCompleted(parent.id, true, &source.error), qPrintable(source.error));

        const QVector<Operation> sent = localOperations(source.repository);
        QVERIFY(!sent.isEmpty());
        QVERIFY2(targetRepository.applyRemote(sent, &target.error), qPrintable(target.error));
        QCOMPARE(targetRepository.lastSequence(sourceRepository.deviceId()), sent.back().sequence);
        QCOMPARE(targetRepository.receivedSequences().value(sourceRepository.deviceId()), sent.back().sequence);
        QCOMPARE(targetRepository.lastSequence(targetRepository.deviceId()), Operation::Sequence(0));
        QCOMPARE(targetRepository.entry(parent.id)->text, QStringLiteral("Переданный текст"));
        QVERIFY(targetRepository.entry(parent.id)->isCompleted());
        QVERIFY(targetRepository.entry(child.id)->isCompleted());
        QVERIFY(targetRepository.entries(work.id, parent.date, false).isEmpty());

        QVERIFY2(targetRepository.applyRemote(sent, &target.error), qPrintable(target.error));
        QCOMPARE(targetRepository.operations(sourceRepository.deviceId(), 1, sent.back().sequence).size(), sent.size());
        QCOMPARE(targetRepository.entries(work.id, parent.date, true).size(), 2);

        QVERIFY2(sourceRepository.setEntryText(parent.id, QStringLiteral("После первого пакета"), &source.error), qPrintable(source.error));
        const Operation latest = sourceRepository.operation(
            localOperations(source.repository).back().opId).value();
        QVERIFY2(targetRepository.applyRemote({latest}, &target.error), qPrintable(target.error));
        QCOMPARE(targetRepository.entry(parent.id)->text, QStringLiteral("После первого пакета"));
        QCOMPARE(targetRepository.receivedSequences().value(sourceRepository.deviceId()), latest.sequence);
    }

    void receivedSequenceStopsAtGapAndAdvancesAfterMissingOperation()
    {
        Fixture source;
        Fixture target;
        QVERIFY2(source.open(), qPrintable(source.error));
        QVERIFY2(target.open(), qPrintable(target.error));
        auto &sourceRepository = *source.repository;
        auto &targetRepository = *target.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();

        QVERIFY2(sourceRepository.renameSpace(diaryId, QStringLiteral("Личный дневник"), &source.error), qPrintable(source.error));
        QVERIFY2(sourceRepository.setSpaceSyncScope(diaryId, Space::SyncScope::LocalOnly, &source.error), qPrintable(source.error));
        const QVector<Operation> sent = localOperations(source.repository);
        QCOMPARE(sent.size(), 2);

        QVERIFY2(targetRepository.applyRemote({sent[1]}, &target.error), qPrintable(target.error));
        QCOMPARE(targetRepository.lastSequence(sourceRepository.deviceId()), Operation::Sequence(2));
        QVERIFY(!targetRepository.receivedSequences().contains(sourceRepository.deviceId()));
        QCOMPARE(targetRepository.space(diaryId)->syncScope, Space::SyncScope::LocalOnly);
        QVERIFY2(targetRepository.applyRemote({sent[1]}, &target.error), qPrintable(target.error));
        QVERIFY(!targetRepository.receivedSequences().contains(sourceRepository.deviceId()));

        QVERIFY2(targetRepository.applyRemote({sent[0]}, &target.error), qPrintable(target.error));
        QCOMPARE(targetRepository.receivedSequences().value(sourceRepository.deviceId()), Operation::Sequence(2));
        QCOMPARE(targetRepository.space(diaryId)->name, QStringLiteral("Личный дневник"));
        QCOMPARE(targetRepository.operations(sourceRepository.deviceId(), 1, 2).size(), 2);
    }

    void invalidRemoteBatchRollsBackStateAndJournal()
    {
        Fixture source;
        Fixture target;
        QVERIFY2(source.open(), qPrintable(source.error));
        QVERIFY2(target.open(), qPrintable(target.error));
        auto &sourceRepository = *source.repository;
        auto &targetRepository = *target.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();

        QVERIFY2(sourceRepository.renameSpace(diaryId, QStringLiteral("Первая версия"), &source.error), qPrintable(source.error));
        QVERIFY2(sourceRepository.renameSpace(diaryId, QStringLiteral("Вторая версия"), &source.error), qPrintable(source.error));
        const QVector<Operation> sent = localOperations(source.repository);
        Operation invalid = sent[1];
        invalid.payload.insert(QStringLiteral("name"), QStringLiteral("   "));

        QVERIFY(!targetRepository.applyRemote({sent[0], invalid}, &target.error));
        QCOMPARE(targetRepository.space(diaryId)->name, QStringLiteral("Ежедневник"));
        QVERIFY(!targetRepository.operation(sent[0].opId));
        QCOMPARE(targetRepository.lastSequence(sourceRepository.deviceId()), Operation::Sequence(0));
        QVERIFY(!targetRepository.receivedSequences().contains(sourceRepository.deviceId()));
    }

    void removingDeviceKeepsJournalSpacesAndAttachments()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;

        Space work = makeCategory();
        Entry point = makeEntry(work.id, QDate(2026, 12, 17), QStringLiteral("Остаётся после отзыва"));
        QVERIFY2(repository.createSpace(work, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(point, &fixture.error), qPrintable(fixture.error));

        const QByteArray pngBytes = QByteArray::fromBase64(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=");
        const QString imagePath = QDir(fixture.directory.path()).filePath(QStringLiteral("pixel.png"));
        {
            QFile image(imagePath);
            QVERIFY(image.open(QIODevice::WriteOnly));
            QCOMPARE(image.write(pngBytes), pngBytes.size());
        }
        const auto attachment = repository.addImageAttachment(point.id, QUrl::fromLocalFile(imagePath), &fixture.error);
        QVERIFY2(attachment.has_value(), qPrintable(fixture.error));
        const QString blobPath = repository.attachmentBlobPath(attachment->sha256);
        QVERIFY(QFileInfo::exists(blobPath));

        Device peer;
        peer.id = createId();
        peer.ownerId = repository.authorId();
        peer.name = QStringLiteral("Телефон");
        peer.platform = Device::Platform::Android;
        QVERIFY2(repository.trustDevice(peer, QByteArrayLiteral("peer-cert-der"), &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.markDeviceSynchronized(peer.id, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(repository.synchronizationDevices().size(), 1);

        const QVector<Operation> journal = localOperations(fixture.repository);
        const Operation::CausalState received = repository.receivedSequences();
        const Operation::Sequence lastSequence = repository.lastSequence(repository.deviceId());

        QVERIFY2(repository.removeDevice(peer.id, &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.synchronizationDevices().isEmpty());
        QVERIFY(!repository.synchronizationDevice(peer.id).has_value());
        QVERIFY(repository.trustedDeviceCertificate(peer.id).isEmpty());
        QVERIFY(!repository.removeDevice(peer.id, &fixture.error));

        QCOMPARE(repository.operations(repository.deviceId(), 1, lastSequence).size(), journal.size());
        QCOMPARE(repository.receivedSequences(), received);
        QCOMPARE(repository.space(work.id)->name, work.name);
        QCOMPARE(repository.entry(point.id)->text, point.text);
        QCOMPARE(repository.attachments(point.id).size(), 1);
        QVERIFY(QFileInfo::exists(blobPath));

        Device legacyPeer = peer;
        legacyPeer.id = createId();
        legacyPeer.name = QStringLiteral("Старый отозванный");
        QVERIFY2(repository.trustDevice(legacyPeer, QByteArrayLiteral("legacy-cert"), &fixture.error), qPrintable(fixture.error));
        const QString connectionName = QStringLiteral("legacy_revoke_%1").arg(createId());
        {
            QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            database.setDatabaseName(repository.databasePath());
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(query.exec(QStringLiteral("UPDATE sync_devices SET revoked = 1")));
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);

        QVERIFY(repository.synchronizationDevices().isEmpty());
        QVERIFY(repository.trustedDeviceCertificate(legacyPeer.id).isEmpty());
        QVERIFY2(repository.removeDevice(legacyPeer.id, &fixture.error), qPrintable(fixture.error));
    }

    void migrationFromVersionFivePreservesDataAndJournal()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        Space work = makeCategory(QStringLiteral("До миграции"));
        Entry entry = makeEntry(work.id, QDate(2026, 12, 19), QStringLiteral("Запись до миграции"));
        QVERIFY(fixture.repository->createSpace(work));
        QVERIFY(fixture.repository->createEntry(entry));
        const Id deviceId = fixture.repository->deviceId();
        const Id authorId = fixture.repository->authorId();
        const Operation::CausalState received = fixture.repository->receivedSequences();
        fixture.repository.reset();

        const QString connectionName = QStringLiteral("migration_v5_%1").arg(createId());
        const QString databasePath = QDir(fixture.directory.path()).filePath(QStringLiteral("thatdoit.sqlite3"));
        {
            QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            database.setDatabaseName(databasePath);
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(query.exec(QStringLiteral("DELETE FROM schema_migrations WHERE version > 5")));
            QVERIFY(query.exec(QStringLiteral("DROP TABLE sync_pairing_baselines")));
            QVERIFY(query.exec(QStringLiteral("DROP INDEX spaces_active")));
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE spaces DROP COLUMN deleted_at")));
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);

        fixture.repository = std::make_unique<SqliteRepository>(
            std::make_unique<TemporaryPaths>(fixture.directory.path()));
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        QCOMPARE(fixture.repository->schemaVersion(), 7);
        QCOMPARE(fixture.repository->deviceId(), deviceId);
        QCOMPARE(fixture.repository->authorId(), authorId);
        QVERIFY(fixture.repository->space(work.id));
        QCOMPARE(fixture.repository->entry(entry.id)->text, entry.text);
        QCOMPARE(fixture.repository->receivedSequences(), received);
        QVERIFY(fixture.repository->setEntryText(entry.id, QStringLiteral("После миграции")));
        QCOMPARE(fixture.repository->entry(entry.id)->text, QStringLiteral("После миграции"));
    }

    void localCompletionRollsBackWhenJournalInsertFails()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        auto &repository = *fixture.repository;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        const QDate date(2026, 11, 1);
        Entry parent = makeEntry(diaryId, date, QStringLiteral("Атомарность"));
        Entry child = makeEntry(diaryId, date, QStringLiteral("Атомарный ребёнок"));
        child.parentId = parent.id;
        QVERIFY2(repository.createEntry(parent, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(repository.createEntry(child, &fixture.error), qPrintable(fixture.error));
        const Operation::Sequence before = repository.lastSequence(repository.deviceId());

        const QString connectionName = QStringLiteral("failure_%1").arg(createId());
        {
            QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            database.setDatabaseName(repository.databasePath());
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(query.exec(QStringLiteral(
                "CREATE TRIGGER fail_completion_operation BEFORE INSERT ON operations "
                "WHEN NEW.type = 'entry.set_completed' "
                "BEGIN SELECT RAISE(ABORT, 'forced journal failure'); END")));

            QVERIFY(!repository.setEntryCompleted(parent.id, true, &fixture.error));
            QVERIFY(!repository.entry(parent.id)->isCompleted());
            QVERIFY(!repository.entry(child.id)->isCompleted());
            QCOMPARE(repository.lastSequence(repository.deviceId()), before);

            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER fail_completion_operation")));
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);

        QVERIFY2(repository.setEntryCompleted(parent.id, true, &fixture.error), qPrintable(fixture.error));
        QVERIFY(repository.entry(parent.id)->isCompleted());
        QVERIFY(repository.entry(child.id)->isCompleted());
    }
};

QTEST_GUILESS_MAIN(StorageTest)

#include "tst_storage.moc"
