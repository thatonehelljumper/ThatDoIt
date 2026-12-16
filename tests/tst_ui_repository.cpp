#include "storage/SqliteRepository.h"
#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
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

    [[nodiscard]] QString dataDirectory() const override { return m_path; }

private:
    QString m_path;
};

} // namespace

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

    QTemporaryDir m_settingsDirectory;

private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("ThatDoItTests"));
        QCoreApplication::setApplicationName(QStringLiteral("UiRepository"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
    }

    void init()
    {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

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

        QCOMPARE(adapter.unreadNotifications(), 0);
        adapter.markAllNotificationsRead();
        QCOMPARE(adapter.unreadNotifications(), 0);
        adapter.setShowCompleted(true);
        QVERIFY(adapter.showCompleted());
        adapter.setProfileName(QStringLiteral("Тест"));
        QCOMPARE(adapter.profileName(), QStringLiteral("Тест"));
        const QVariantList devices = adapter.devices();
        QCOMPARE(devices.size(), 1);
        const QString currentId = devices.first().toMap().value(QStringLiteral("id")).toString();
        QVERIFY(devices.first().toMap().value(QStringLiteral("current")).toBool());
        QVERIFY(adapter.renameDevice(currentId, QStringLiteral("Мой компьютер")));
        QCOMPARE(adapter.deviceName(), QStringLiteral("Мой компьютер"));
        QVERIFY(!adapter.revokeDevice(currentId));
        QVERIFY(adapter.lastError().contains(QStringLiteral("синхронизации")));
    }

    void sqliteAdapterSupportsLocalMvpAndPersists()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString dataPath = QDir(directory.path()).filePath(QStringLiteral("data"));
        const QString sourcePath = QDir(directory.path()).filePath(QStringLiteral("photo.png"));
        {
            QFile source(sourcePath);
            QVERIFY(source.open(QIODevice::WriteOnly));
            const QByteArray bytes = QByteArray::fromBase64(
                "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=");
            QCOMPARE(source.write(bytes), bytes.size());
        }

        const QString today = QDate::currentDate().toString(Qt::ISODate);
        const QString future = QDate::currentDate().addDays(7).toString(Qt::ISODate);
        const QString past = QDate::currentDate().addDays(-20).toString(Qt::ISODate);
        const QUrl source = QUrl::fromLocalFile(sourcePath);
        QString error;
        auto repository = std::make_unique<SqliteRepository>(std::make_unique<TemporaryPaths>(dataPath));
        QVERIFY2(repository->open(&error), qPrintable(error));

        QString diaryId;
        QString workId;
        QString taskId;
        QString firstChildId;
        QString secondChildId;
        QString blobPath;
        {
            RepositoryAdapter adapter(repository.get(), QStringLiteral("test"));
            diaryId = adapter.diarySpaceId();
            QVERIFY(!diaryId.isEmpty());
            QCOMPARE(adapter.spaces().size(), 1);
            QVERIFY(adapter.storageDescription().contains(QStringLiteral("SQLite")));

            const QString pointId = adapter.createEntry(diaryId, today, false, QStringLiteral("Пункт дня"));
            QVERIFY(!pointId.isEmpty());
            QVERIFY(adapter.setEntryCompleted(pointId, true));
            QVERIFY(adapter.entriesForDay(diaryId, today, false).isEmpty());
            QCOMPARE(adapter.daySummary(diaryId, today).value(QStringLiteral("completed")).toInt(), 1);
            adapter.setShowCompleted(true);
            QCOMPARE(adapter.entriesForDay(diaryId, today, true).size(), 1);
            QVERIFY(adapter.setEntryCompleted(pointId, false));
            QCOMPARE(adapter.daySummary(diaryId, today).value(QStringLiteral("completed")).toInt(), 0);

            workId = adapter.createSpace(QStringLiteral("Работа"));
            QVERIFY(!workId.isEmpty());
            taskId = adapter.createEntry(workId, future, true, QStringLiteral("Сохраняемая задача"),
                QStringLiteral("Уникальное описание для поиска"), QStringLiteral("09:30"));
            QVERIFY(!taskId.isEmpty());
            firstChildId = adapter.createEntry(workId, future, true, QStringLiteral("Первая подзадача"),
                QString(), QString(), false, taskId);
            secondChildId = adapter.createEntry(workId, future, true, QStringLiteral("Вторая подзадача"),
                QString(), QString(), false, taskId);
            QVERIFY(!firstChildId.isEmpty());
            QVERIFY(!secondChildId.isEmpty());
            const QString secondTopId = adapter.createEntry(workId, future, false, QStringLiteral("Первая строка"));
            QVERIFY(!secondTopId.isEmpty());
            QCOMPARE(repository->entries(workId, QDate::fromString(future, Qt::ISODate), true).first().id, secondTopId);

            QVERIFY(adapter.setEntryCompleted(taskId, true));
            QVERIFY(repository->entry(firstChildId)->isCompleted());
            QVERIFY(repository->entry(secondChildId)->isCompleted());
            QCOMPARE(adapter.daySummary(workId, future).value(QStringLiteral("total")).toInt(), 2);
            QCOMPARE(adapter.daySummary(workId, future).value(QStringLiteral("completed")).toInt(), 1);
            QVERIFY(adapter.setEntryCompleted(firstChildId, false));
            QVERIFY(!repository->entry(taskId)->isCompleted());
            QVERIFY(adapter.setEntryCompleted(firstChildId, true));
            QVERIFY(repository->entry(taskId)->isCompleted());
            QVERIFY(adapter.setEntryCompleted(taskId, false));
            QVERIFY(!repository->entry(firstChildId)->isCompleted());
            QVERIFY(!repository->entry(secondChildId)->isCompleted());

            QVERIFY2(adapter.addImageAttachment(taskId, source), qPrintable(adapter.lastError()));
            QCOMPARE(adapter.attachments(taskId).size(), 1);
            const QVariantMap attachment = adapter.attachments(taskId).first().toMap();
            QVERIFY(attachment.value(QStringLiteral("available")).toBool());
            blobPath = attachment.value(QStringLiteral("url")).toUrl().toLocalFile();
            QVERIFY(QFileInfo::exists(blobPath));

            QCOMPARE(adapter.search(QStringLiteral("Уникальное описание")).size(), 1);
            QVERIFY(adapter.setEntryDate(taskId, past));
            QCOMPARE(repository->entry(taskId)->date.toString(Qt::ISODate), past);
            QCOMPARE(repository->entry(firstChildId)->date.toString(Qt::ISODate), past);
            QVERIFY(repository->entries(workId, QDate::fromString(future, Qt::ISODate), true).size() == 1);
            QCOMPARE(repository->entries(workId, QDate::fromString(past, Qt::ISODate), true).size(), 3);

            adapter.setProfileName(QStringLiteral("Локальный профиль"));
            adapter.setDeviceName(QStringLiteral("Домашний компьютер"));
            adapter.setShowCompleted(true);
        }

        repository.reset();
        repository = std::make_unique<SqliteRepository>(std::make_unique<TemporaryPaths>(dataPath));
        QVERIFY2(repository->open(&error), qPrintable(error));
        {
            RepositoryAdapter adapter(repository.get(), QStringLiteral("test"));
            QCOMPARE(adapter.diarySpaceId(), diaryId);
            QCOMPARE(adapter.spaceName(workId), QStringLiteral("Работа"));
            QCOMPARE(adapter.profileName(), QStringLiteral("Локальный профиль"));
            QCOMPARE(adapter.deviceName(), QStringLiteral("Домашний компьютер"));
            QVERIFY(adapter.showCompleted());
            QCOMPARE(adapter.devices().size(), 1);
            QCOMPARE(adapter.search(QStringLiteral("Уникальное описание")).size(), 1);
            QCOMPARE(adapter.entry(taskId).value(QStringLiteral("date")).toString(), past);
            QCOMPARE(adapter.attachments(taskId).size(), 1);
            QVERIFY(adapter.attachments(taskId).first().toMap().value(QStringLiteral("available")).toBool());

            QVERIFY(adapter.setEntryCompleted(taskId, true));
            const QVariantMap summary = adapter.daySummary(workId, past);
            QCOMPARE(summary.value(QStringLiteral("total")).toInt(), 1);
            QCOMPARE(summary.value(QStringLiteral("completed")).toInt(), 1);
            QVERIFY(!adapter.entry(taskId).isEmpty());
            QCOMPARE(adapter.entriesForDay(workId, past, true).size(), 3);
            const QVariantList history = adapter.history(workId, today, 30);
            bool foundPast = false;
            for (const QVariant &value : history) {
                const QVariantMap day = value.toMap();
                if (day.value(QStringLiteral("date")).toString() == past) {
                    foundPast = true;
                    QCOMPARE(day.value(QStringLiteral("total")).toInt(), 1);
                    QCOMPARE(day.value(QStringLiteral("completed")).toInt(), 1);
                }
            }
            QVERIFY(foundPast);

            QVERIFY(QFile::remove(blobPath));
            QCOMPARE(adapter.attachments(taskId).size(), 1);
            QVERIFY(!adapter.attachments(taskId).first().toMap().value(QStringLiteral("available")).toBool());
            QVERIFY(!adapter.entry(taskId).isEmpty());
            QVERIFY(adapter.removeAttachment(taskId,
                adapter.attachments(taskId).first().toMap().value(QStringLiteral("sha256")).toString()));
            QVERIFY(adapter.attachments(taskId).isEmpty());
        }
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
