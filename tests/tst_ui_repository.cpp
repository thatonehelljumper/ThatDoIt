#include "storage/SqliteRepository.h"
#include "sync/lan/LanSyncNode.h"
#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QtTest>
#include <cmath>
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

struct NetworkNode
{
    NetworkNode()
    {
        repository = std::make_unique<SqliteRepository>(
            std::make_unique<TemporaryPaths>(directory.path()), StorageIdentity{createId(), createId()});
    }

    bool open()
    {
        return directory.isValid() && repository->open(&error);
    }

    bool start(quint16 discoveryPort)
    {
        network = std::make_unique<LanSyncNode>(*repository);
        LanSyncConfig config;
        config.discoveryPort = discoveryPort;
        return network->start(config, &error);
    }

    void createAdapter(bool automaticSync = false)
    {
        adapter = std::make_unique<RepositoryAdapter>(
            repository.get(), QStringLiteral("test"), network.get(), nullptr, automaticSync);
    }

    [[nodiscard]] Id id() const { return repository->deviceId(); }

    QTemporaryDir directory;
    std::unique_ptr<SqliteRepository> repository;
    std::unique_ptr<LanSyncNode> network;
    std::unique_ptr<RepositoryAdapter> adapter;
    QString error;
};

void pairThroughAdapters(NetworkNode &trusted, NetworkNode &joining)
{
    QVERIFY2(trusted.adapter->beginPairing(), qPrintable(trusted.adapter->lastError()));
    QVERIFY(QRegularExpression(QStringLiteral("^\\d{4}-\\d{4}$"))
            .match(trusted.adapter->pairingCode()).hasMatch());
    QTRY_VERIFY_WITH_TIMEOUT(!joining.network->discoveredPeers().isEmpty(), 15000);
    QVERIFY(!joining.adapter->requestPairing(trusted.id(), QStringLiteral("123-45")));
    QVERIFY(!joining.adapter->lastError().isEmpty());
    QVERIFY2(joining.adapter->requestPairing(trusted.id(), trusted.adapter->pairingCode()),
        qPrintable(joining.adapter->lastError()));
    QTRY_VERIFY_WITH_TIMEOUT(trusted.network->pendingPairingRequests().size() == 1, 15000);
    QVERIFY2(trusted.adapter->confirmPairing(joining.id(), true), qPrintable(trusted.adapter->lastError()));
    QTRY_VERIFY_WITH_TIMEOUT(!joining.repository->trustedDeviceCertificate(trusted.id()).isEmpty()
        || !joining.adapter->diarySnapshotOffer().isEmpty(), 15000);
    if (!joining.adapter->diarySnapshotOffer().isEmpty()) {
        QVERIFY2(joining.adapter->acceptDiarySnapshot(false), qPrintable(joining.adapter->lastError()));
    }
    QTRY_VERIFY_WITH_TIMEOUT(!joining.repository->trustedDeviceCertificate(trusted.id()).isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!trusted.repository->trustedDeviceCertificate(joining.id()).isEmpty(), 15000);
    QCOMPARE(joining.repository->authorId(), trusted.repository->authorId());
}

void synchronizeThroughAdapter(NetworkNode &first, NetworkNode &second)
{
    QSignalSpy firstFinished(first.network.get(), &LanSyncNode::synchronizationFinished);
    QSignalSpy secondFinished(second.network.get(), &LanSyncNode::synchronizationFinished);
    QVERIFY2(first.adapter->synchronizeDevice(second.id()), qPrintable(first.adapter->lastError()));
    QTRY_VERIFY_WITH_TIMEOUT(!firstFinished.isEmpty(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(!secondFinished.isEmpty(), 20000);
    QVERIFY2(firstFinished.front().at(1).toString().isEmpty(),
        qPrintable(firstFinished.front().at(1).toString()));
    QVERIFY2(secondFinished.front().at(1).toString().isEmpty(),
        qPrintable(secondFinished.front().at(1).toString()));
}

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

    static QString testRunKeyPath()
    {
        return QStringLiteral("HKEY_CURRENT_USER\\Software\\ThatDoItTests\\AutostartRun");
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("ThatDoItTests"));
        QCoreApplication::setApplicationName(QStringLiteral("UiRepository"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
#if defined(Q_OS_WIN)
        qputenv("THATDOIT_AUTOSTART_RUN_KEY", testRunKeyPath().toUtf8());
#endif
    }

    void init()
    {
        QSettings settings;
        settings.clear();
        settings.sync();
#if defined(Q_OS_WIN)
        QSettings runKey(testRunKeyPath(), QSettings::NativeFormat);
        runKey.clear();
        runKey.sync();
#endif
    }

    void pairingCodeFormattingAndNormalization()
    {
        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));

        QCOMPARE(adapter.normalizePairingCode(QStringLiteral("12345678")), QStringLiteral("12345678"));
        QCOMPARE(adapter.normalizePairingCode(QStringLiteral("1234-5678")), QStringLiteral("12345678"));
        QCOMPARE(adapter.normalizePairingCode(QStringLiteral(" 12 34-56 78 ")), QStringLiteral("12345678"));
        QCOMPARE(adapter.normalizePairingCode(QStringLiteral("ab12cd34ef56")), QStringLiteral("123456"));
        QCOMPARE(adapter.normalizePairingCode(QStringLiteral("")), QString());

        QCOMPARE(adapter.formatPairingCode(QStringLiteral("12345678")), QStringLiteral("1234-5678"));
        QCOMPARE(adapter.formatPairingCode(QStringLiteral("1234-5678")), QStringLiteral("1234-5678"));
        QCOMPARE(adapter.formatPairingCode(QStringLiteral("1234")), QStringLiteral("1234"));
        QCOMPARE(adapter.formatPairingCode(QStringLiteral("12345")), QStringLiteral("1234-5"));
        QCOMPARE(adapter.formatPairingCode(QStringLiteral("1234-56")), QStringLiteral("1234-56"));
        QCOMPARE(adapter.formatPairingCode(QStringLiteral("123456789")), QStringLiteral("1234-5678"));
        QCOMPARE(adapter.formatPairingCode(QString()), QString());

        QVERIFY(adapter.isPairingCodeValid(QStringLiteral("1234-5678")));
        QVERIFY(adapter.isPairingCodeValid(QStringLiteral("12345678")));
        QVERIFY(!adapter.isPairingCodeValid(QStringLiteral("1234-567")));
        QVERIFY(!adapter.isPairingCodeValid(QStringLiteral("123456789")));
        QVERIFY(!adapter.isPairingCodeValid(QStringLiteral("")));

        QCOMPARE(adapter.syncStatus(), QStringLiteral("Локальный режим"));
        QVERIFY(!adapter.syncStatus().contains(QStringLiteral("offline"), Qt::CaseInsensitive));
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

        const auto history = repository.history(spaceId, 30);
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
        QVERIFY(adapter.setEntryTime(id, QStringLiteral("06:05")));
        QCOMPARE(adapter.entry(id).value(QStringLiteral("time")).toString(), QStringLiteral("06:05"));
        QVERIFY(!adapter.setEntryTime(id, QStringLiteral("25:00")));
        QVERIFY(!adapter.setEntryTime(id, QStringLiteral("12:75")));
        QVERIFY(!adapter.setEntryTime(id, QStringLiteral("06:")));
        QCOMPARE(adapter.entry(id).value(QStringLiteral("time")).toString(), QStringLiteral("06:05"));
        QVERIFY(adapter.setEntryTime(id, QString()));
        QVERIFY(adapter.entry(id).value(QStringLiteral("time")).isNull());
        QVERIFY(adapter.setEntryTime(id, QStringLiteral("06:05")));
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
        QVERIFY(!adapter.removeDevice(currentId));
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
            const QVariantList history = adapter.history(workId, 30);
            QCOMPARE(history.size(), 2);
            QCOMPARE(history.first().toMap().value(QStringLiteral("date")).toString(), future);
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

    void adapterIntegratesPairingConflictResolutionAndRevoke()
    {
        NetworkNode first;
        NetworkNode second;
        QVERIFY(first.open());
        QVERIFY(second.open());
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, 0));
        const quint16 discoveryPort = reservation.localPort();
        reservation.close();
        QVERIFY2(first.start(discoveryPort), qPrintable(first.error));
        QVERIFY2(second.start(discoveryPort), qPrintable(second.error));
        first.createAdapter();
        second.createAdapter();
        pairThroughAdapters(first, second);

        QCOMPARE(first.adapter->devices().size(), 2);
        QCOMPARE(second.adapter->devices().size(), 2);
        QVERIFY(first.adapter->devices().first().toMap().value(QStringLiteral("current")).toBool());
        QVERIFY(!first.adapter->renameDevice(second.id(), QStringLiteral("Чужое имя")));
        QVERIFY(first.adapter->lastError().contains(QStringLiteral("само")));
        QVERIFY(first.adapter->renameDevice(first.id(), QStringLiteral("Основной ПК")));
        QCOMPARE(first.network->localDeviceName(), QStringLiteral("Основной ПК"));

        const QString localSpaceId = first.adapter->createSpace(QStringLiteral("Личное"), true);
        QVERIFY(!localSpaceId.isEmpty());
        const QString date = QDate::currentDate().toString(Qt::ISODate);
        const QString privateEntryId = first.adapter->createEntry(
            localSpaceId, date, false, QStringLiteral("Только на этом устройстве"));
        const QString sharedEntryId = first.adapter->createEntry(
            first.adapter->diarySpaceId(), date, true, QStringLiteral("Общая задача"));
        QVERIFY(!privateEntryId.isEmpty());
        QVERIFY(!sharedEntryId.isEmpty());
        QVERIFY(first.repository->synchronizationDevice(second.id())->hasPendingChanges);
        synchronizeThroughAdapter(first, second);
        QVERIFY(!first.repository->synchronizationDevice(second.id())->hasPendingChanges);
        QTRY_VERIFY_WITH_TIMEOUT(second.repository->synchronizationDevice(first.id())->name
            == QStringLiteral("Основной ПК"), 5000);

        // Даты в списках интерфейса форматируются на русском независимо
        // от системной локали ОС.
        const QLocale previousDefault = QLocale();
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        const QRegularExpression cyrillic(QStringLiteral("[а-яёА-ЯЁ]"));
        bool foundLastSyncDate = false;
        for (const QVariant &value : first.adapter->devices()) {
            const QString lastSync = value.toMap().value(QStringLiteral("lastSync")).toString();
            if (lastSync.isEmpty() || lastSync == QStringLiteral("Ещё не было")
                || lastSync == QStringLiteral("—"))
                continue;
            QVERIFY2(lastSync.contains(cyrillic), qPrintable(lastSync));
            foundLastSyncDate = true;
        }
        QVERIFY(foundLastSyncDate);

        QVERIFY(second.repository->entry(sharedEntryId));
        QVERIFY(!second.repository->entry(privateEntryId));
        QVERIFY(!second.repository->space(localSpaceId));

        QVERIFY(first.adapter->setEntryText(sharedEntryId, QStringLiteral("Версия Windows")));
        QVERIFY(second.adapter->setEntryText(sharedEntryId, QStringLiteral("Версия Android")));
        synchronizeThroughAdapter(first, second);
        QCOMPARE(first.adapter->conflicts().size(), 1);
        QCOMPARE(second.adapter->conflicts().size(), 1);
        bool conflictNotification = false;
        const QVariantList notifications = first.adapter->notifications();
        for (const QVariant &value : notifications) {
            const QVariantMap notification = value.toMap();
            if (notification.value(QStringLiteral("kind")).toString() == QStringLiteral("conflict"))
                conflictNotification = true;
        }
        QVERIFY(conflictNotification);

        const QVariantMap conflict = second.adapter->conflicts().first().toMap();
        QVERIFY2(conflict.value(QStringLiteral("createdAt")).toString().contains(cyrillic),
                 qPrintable(conflict.value(QStringLiteral("createdAt")).toString()));
        const QVariantList versions = conflict.value(QStringLiteral("versions")).toList();
        QCOMPARE(versions.size(), 2);
        QString selectedOperationId;
        for (const QVariant &value : versions) {
            const QVariantMap version = value.toMap();
            QVERIFY(!version.value(QStringLiteral("deviceName")).toString().isEmpty());
            QVERIFY2(version.value(QStringLiteral("createdAt")).toString().contains(cyrillic),
                     qPrintable(version.value(QStringLiteral("createdAt")).toString()));
            if (version.value(QStringLiteral("valueText")).toString() == QStringLiteral("Версия Windows"))
                selectedOperationId = version.value(QStringLiteral("operationId")).toString();
        }
        QVERIFY(!selectedOperationId.isEmpty());
        first.adapter->markAllNotificationsRead();
        QCOMPARE(first.adapter->unreadNotifications(), 0);
        QVERIFY2(second.adapter->resolveConflict(conflict.value(QStringLiteral("id")).toString(), selectedOperationId),
            qPrintable(second.adapter->lastError()));
        QCOMPARE(second.repository->entry(sharedEntryId)->text, QStringLiteral("Версия Windows"));
        QVERIFY(second.adapter->conflicts().isEmpty());
        synchronizeThroughAdapter(second, first);
        QCOMPARE(first.repository->entry(sharedEntryId)->text, QStringLiteral("Версия Windows"));
        QVERIFY(first.adapter->conflicts().isEmpty());

        const QString afterRevokeId = first.adapter->createEntry(
            first.adapter->diarySpaceId(), date, false, QStringLiteral("После отзыва"));
        QVERIFY(!afterRevokeId.isEmpty());
        const Operation::Sequence journalSizeBeforeRemoval = first.repository->lastSequence(first.id());
        QVERIFY(first.adapter->removeDevice(second.id()));
        QVERIFY(!first.repository->synchronizationDevice(second.id()).has_value());
        QCOMPARE(first.adapter->devices().size(), 1);
        QCOMPARE(first.repository->lastSequence(first.id()), journalSizeBeforeRemoval);
        QVERIFY(first.repository->entry(sharedEntryId));
        QVERIFY(first.repository->space(localSpaceId));

        bool discoveredAsNew = false;
        for (const QVariant &value : first.adapter->discoveredDevices()) {
            const QVariantMap peer = value.toMap();
            if (peer.value(QStringLiteral("id")).toString() == second.id()) {
                discoveredAsNew = true;
                QVERIFY(!peer.value(QStringLiteral("paired")).toBool());
            }
        }
        QVERIFY(discoveredAsNew);

        QSignalSpy secondFinished(second.network.get(), &LanSyncNode::synchronizationFinished);
        QVERIFY2(second.adapter->synchronizeDevice(first.id()), qPrintable(second.adapter->lastError()));
        QTRY_VERIFY_WITH_TIMEOUT(!secondFinished.isEmpty(), 15000);
        QVERIFY(!secondFinished.front().at(1).toString().isEmpty());
        QVERIFY(!second.repository->entry(afterRevokeId));
        QVERIFY(!second.repository->synchronizationDevice(first.id()).has_value());
        QVERIFY(!second.adapter->synchronizeDevice(first.id()));
        bool revokedNotification = false;
        const QVariantList errors = second.adapter->notifications();
        for (const QVariant &value : errors) {
            const QVariantMap notification = value.toMap();
            if (notification.value(QStringLiteral("kind")).toString() == QStringLiteral("revoked")) {
                revokedNotification = true;
                QVERIFY(notification.value(QStringLiteral("text")).toString().contains(QStringLiteral("записи сохранены")));
            }
        }
        QVERIFY(revokedNotification);

        pairThroughAdapters(first, second);
        QCOMPARE(first.adapter->devices().size(), 2);
        QCOMPARE(second.adapter->devices().size(), 2);
        const QString fromSecondId = second.adapter->createEntry(
            second.adapter->diarySpaceId(), date, false, QStringLiteral("Со второго после перепривязки"));
        QVERIFY(!fromSecondId.isEmpty());
        synchronizeThroughAdapter(first, second);
        QVERIFY(first.repository->entry(fromSecondId));
        QVERIFY(second.repository->entry(afterRevokeId));
        QCOMPARE(first.repository->lastSequence(first.id()), journalSizeBeforeRemoval);
        QCOMPARE(first.repository->operations(second.id(), 1, 1).size(), 1);
        QLocale::setDefault(previousDefault);
    }

    void diarySnapshotDialogActionsUseRealStorage()
    {
        NetworkNode first;
        NetworkNode second;
        QVERIFY(first.open());
        QVERIFY(second.open());
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, 0));
        const quint16 discoveryPort = reservation.localPort();
        reservation.close();
        QVERIFY2(first.start(discoveryPort), qPrintable(first.error));
        QVERIFY2(second.start(discoveryPort), qPrintable(second.error));
        first.createAdapter();
        second.createAdapter();
        pairThroughAdapters(first, second);

        const QString date = QDate::currentDate().toString(Qt::ISODate);
        const QString remoteId = first.adapter->createEntry(
            first.adapter->diarySpaceId(), date, false, QStringLiteral("Принимаемая запись"));
        const QString localId = second.adapter->createEntry(
            second.adapter->diarySpaceId(), date, false, QStringLiteral("Запись для отмены"));
        QVERIFY(!remoteId.isEmpty());
        QVERIFY(!localId.isEmpty());

        QVERIFY2(second.adapter->requestDiarySnapshot(first.id()), qPrintable(second.adapter->lastError()));
        QTRY_VERIFY_WITH_TIMEOUT(!second.adapter->diarySnapshotOffer().isEmpty(), 15000);
        QCOMPARE(second.adapter->diarySnapshotOffer().value(QStringLiteral("deviceId")).toString(), first.id());
        QCOMPARE(second.adapter->diarySnapshotOffer().value(QStringLiteral("deviceName")).toString(),
            first.adapter->deviceName());
        second.adapter->cancelDiarySnapshot();
        QTRY_VERIFY_WITH_TIMEOUT(second.adapter->diarySnapshotOffer().isEmpty(), 15000);
        QVERIFY(second.repository->entry(localId));
        QVERIFY(!second.repository->entry(remoteId));

        QVERIFY2(second.adapter->requestDiarySnapshot(first.id()), qPrintable(second.adapter->lastError()));
        QTRY_VERIFY_WITH_TIMEOUT(!second.adapter->diarySnapshotOffer().isEmpty(), 15000);
        QVERIFY2(second.adapter->acceptDiarySnapshot(true), qPrintable(second.adapter->lastError()));
        QTRY_VERIFY_WITH_TIMEOUT(second.adapter->diarySnapshotOffer().isEmpty(), 15000);
        QVERIFY(second.repository->entry(remoteId));
        QVERIFY(!second.repository->entry(localId));
        bool backupFound = false;
        for (const Space &space : second.repository->spaces()) {
            if (space.name == QStringLiteral("Бэкап")) {
                backupFound = true;
                QVERIFY(space.syncScope == Space::SyncScope::LocalOnly);
                QCOMPARE(second.repository->entries(space.id, QDate::currentDate(), true).size(), 1);
            }
        }
        QVERIFY(backupFound);
    }

    void defaultDeviceNameUsesSystemHostAndPreservesUserName()
    {
        MockAppRepository repository;
        const QString hostName = QHostInfo::localHostName().trimmed();
        {
            RepositoryAdapter adapter(&repository, QStringLiteral("test"));
            QVERIFY(!adapter.deviceName().isEmpty());
            QVERIFY(adapter.deviceName() != QStringLiteral("Этот компьютер"));
            if (!hostName.isEmpty())
                QCOMPARE(adapter.deviceName(), hostName);
            QSettings settings;
            QCOMPARE(settings.value(QStringLiteral("device/name")).toString(), adapter.deviceName());

            adapter.setDeviceName(QStringLiteral("   "));
            QVERIFY(!adapter.lastError().isEmpty());
            QVERIFY(adapter.deviceName() != QStringLiteral("   "));

            adapter.setDeviceName(QStringLiteral("Рабочий ноутбук"));
            QCOMPARE(adapter.deviceName(), QStringLiteral("Рабочий ноутбук"));
        }
        {
            RepositoryAdapter restored(&repository, QStringLiteral("test"));
            QCOMPARE(restored.deviceName(), QStringLiteral("Рабочий ноутбук"));
        }

        QSettings settings;
        settings.setValue(QStringLiteral("device/name"), QStringLiteral("Планшет у окна"));
        settings.sync();
        RepositoryAdapter preconfigured(&repository, QStringLiteral("test"));
        QCOMPARE(preconfigured.deviceName(), QStringLiteral("Планшет у окна"));
    }

    void appearanceDefaultsToSystemAndDefaultAccent()
    {
        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        QCOMPARE(adapter.themeMode(), QStringLiteral("system"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#4b3f8f"));
        const QVariantList presets = adapter.accentPresets();
        QVERIFY(presets.size() >= 5 && presets.size() <= 8);
        QCOMPARE(presets.size(), 8);
        QCOMPARE(presets.constLast().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("monochrome"));
        QCOMPARE(presets.constLast().toMap().value(QStringLiteral("color")).toString(), QStringLiteral("#ffffff"));
        const auto luminance = [](const QColor &color) {
            const auto channel = [](qreal value) {
                return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF())
                + 0.0722 * channel(color.blueF());
        };
        for (const QVariant &value : presets) {
            const QVariantMap preset = value.toMap();
            QVERIFY(!preset.value(QStringLiteral("name")).toString().isEmpty());
            const QString color = preset.value(QStringLiteral("color")).toString();
            QVERIFY(QRegularExpression(QStringLiteral("^#[0-9a-f]{6}$")).match(color).hasMatch());
            const qreal luminanceValue = luminance(QColor(color));
            const qreal contrastWithForeground = color == QStringLiteral("#ffffff")
                ? (luminanceValue + 0.05) / 0.05
                : 1.05 / (luminanceValue + 0.05);
            QVERIFY2(contrastWithForeground >= 4.5,
                qPrintable(QStringLiteral("Preset %1 foreground contrast is %2").arg(color).arg(contrastWithForeground)));
        }
    }

    void dateFormattingIsAlwaysRussian()
    {
        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        const QLocale previousDefault = QLocale();
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

        const QString longDate = adapter.formatDateLong(QStringLiteral("2026-12-17"));
        QVERIFY(longDate.contains(QStringLiteral("декабря")));
        QVERIFY(!longDate.contains(QLatin1Char('D')));

        const QString shortDate = adapter.formatDateShort(QStringLiteral("2026-12-17"));
        QVERIFY(shortDate.contains(QStringLiteral("дек")));
        QVERIFY(!shortDate.contains(QLatin1Char('D')));

        QCOMPARE(adapter.formatDateLong(QStringLiteral("not-a-date")), QStringLiteral("not-a-date"));

        QLocale::setDefault(previousDefault);
    }

    void traySettingPersistsAcrossRestarts()
    {
        MockAppRepository repository;
        {
            RepositoryAdapter adapter(&repository, QStringLiteral("test"));
            QVERIFY(!adapter.closeToTray());
            QSignalSpy settingsSpy(&adapter, &RepositoryAdapter::settingsChanged);
            adapter.setCloseToTray(true);
            QVERIFY(adapter.closeToTray());
            QCOMPARE(settingsSpy.size(), 1);
            QSettings settings;
            QVERIFY(settings.value(QStringLiteral("window/close_to_tray")).toBool());
        }
        {
            RepositoryAdapter restored(&repository, QStringLiteral("test"));
            QVERIFY(restored.closeToTray());
            restored.setCloseToTray(false);
            QVERIFY(!restored.closeToTray());
        }
    }

    void launchAtStartupSettingWritesWindowsRunKey()
    {
#if defined(Q_OS_WIN)
        MockAppRepository repository;
        {
            RepositoryAdapter adapter(&repository, QStringLiteral("test"));
            QVERIFY(!adapter.launchAtStartup());
            QSignalSpy settingsSpy(&adapter, &RepositoryAdapter::settingsChanged);
            adapter.setLaunchAtStartup(true);
            QVERIFY(adapter.launchAtStartup());
            QCOMPARE(settingsSpy.size(), 1);

            QSettings runKey(testRunKeyPath(), QSettings::NativeFormat);
            const QString command = runKey.value(QStringLiteral("ThatDoIt")).toString();
            QVERIFY(command.startsWith(QLatin1Char('"')) && command.endsWith(QLatin1Char('"')));
            QVERIFY(command.contains(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
        }
        {
            RepositoryAdapter restored(&repository, QStringLiteral("test"));
            QVERIFY(restored.launchAtStartup());
            restored.setLaunchAtStartup(false);
            QVERIFY(!restored.launchAtStartup());
        }
        QSettings runKey(testRunKeyPath(), QSettings::NativeFormat);
        QVERIFY(!runKey.contains(QStringLiteral("ThatDoIt")));
#endif
    }

    void clearAllDataDeletesStorageAndPreservesPreferences()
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

        QString error;
        SqliteRepository repository(std::make_unique<TemporaryPaths>(dataPath));
        QVERIFY2(repository.open(&error), qPrintable(error));
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        const Id oldDeviceId = repository.deviceId();
        const Id oldAuthorId = repository.authorId();
        adapter.setProfileName(QStringLiteral("Сохранённый профиль"));
        adapter.setCloseToTray(true);
        const QString categoryId = adapter.createSpace(QStringLiteral("Удаляемая категория"));
        const QString taskId = adapter.createEntry(categoryId, QDate::currentDate().toString(Qt::ISODate), true,
            QStringLiteral("Удаляемая задача"));
        QVERIFY(!categoryId.isEmpty() && !taskId.isEmpty());
        QVERIFY2(adapter.addImageAttachment(taskId, QUrl::fromLocalFile(sourcePath)), qPrintable(adapter.lastError()));
        const QString blobPath = adapter.attachments(taskId).first().toMap()
            .value(QStringLiteral("url")).toUrl().toLocalFile();
        QVERIFY(QFileInfo::exists(blobPath));
        const QString keyPath = QDir(dataPath).filePath(QStringLiteral("device-sync.key"));
        {
            QFile keyFile(keyPath);
            QVERIFY(keyFile.open(QIODevice::WriteOnly));
            QVERIFY(keyFile.write("test") > 0);
        }

        QVERIFY2(adapter.clearAllData(), qPrintable(adapter.lastError()));
        QCOMPARE(adapter.spaces().size(), 1);
        QCOMPARE(adapter.diarySpaceId(), SqliteRepository::builtInDiaryId());
        QVERIFY(adapter.entry(taskId).isEmpty());
        QVERIFY(adapter.spaceName(categoryId).isEmpty());
        QVERIFY(adapter.search(QStringLiteral("Удаляемая")).isEmpty());
        QVERIFY(adapter.attachments(taskId).isEmpty());
        QVERIFY(!QFileInfo::exists(blobPath));
        QVERIFY(!QFileInfo::exists(keyPath));
        QVERIFY(repository.isOpen());
        QVERIFY(repository.deviceId() != oldDeviceId);
        QVERIFY(repository.authorId() != oldAuthorId);
        QCOMPARE(adapter.profileName(), QStringLiteral("Сохранённый профиль"));
        QVERIFY(adapter.closeToTray());

        const QString newEntryId = adapter.createEntry(adapter.diarySpaceId(),
            QDate::currentDate().toString(Qt::ISODate), false, QStringLiteral("После очистки"));
        QVERIFY(!newEntryId.isEmpty());
        QVERIFY(adapter.deleteEntry(newEntryId));
        QVERIFY(adapter.clearAllData());
        QVERIFY(adapter.entry(newEntryId).isEmpty());
    }

    void appearanceSettingsPersistAcrossRestarts()
    {
        MockAppRepository repository;
        {
            RepositoryAdapter adapter(&repository, QStringLiteral("test"));
            QSignalSpy appearanceSpy(&adapter, &RepositoryAdapter::appearanceChanged);
            adapter.setThemeMode(QStringLiteral("dark"));
            adapter.setAccentColor(QStringLiteral("#2B6DE8"));
            QCOMPARE(adapter.themeMode(), QStringLiteral("dark"));
            QVERIFY(adapter.effectiveDark());
            QCOMPARE(adapter.accentColor(), QStringLiteral("#1d4f8a"));
            QVERIFY(appearanceSpy.count() >= 2);

            QSettings settings;
            QCOMPARE(settings.value(QStringLiteral("appearance/theme_mode")).toString(), QStringLiteral("dark"));
            QCOMPARE(settings.value(QStringLiteral("appearance/accent_color")).toString(), QStringLiteral("#1d4f8a"));
        }
        {
            RepositoryAdapter adapter(&repository, QStringLiteral("test"));
            QCOMPARE(adapter.themeMode(), QStringLiteral("dark"));
            QVERIFY(adapter.effectiveDark());
            QCOMPARE(adapter.accentColor(), QStringLiteral("#1d4f8a"));

            adapter.setThemeMode(QStringLiteral("light"));
            QVERIFY(!adapter.effectiveDark());
        }
        {
            RepositoryAdapter adapter(&repository, QStringLiteral("test"));
            QCOMPARE(adapter.themeMode(), QStringLiteral("light"));
            QVERIFY(!adapter.effectiveDark());
        }
    }

    void appearanceValidatesStoredAndAssignedValues()
    {
        QSettings settings;
        settings.setValue(QStringLiteral("appearance/theme_mode"), QStringLiteral("neon"));
        settings.setValue(QStringLiteral("appearance/accent_color"), QStringLiteral("purple"));
        settings.sync();

        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        QCOMPARE(adapter.themeMode(), QStringLiteral("system"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#4b3f8f"));

        settings.setValue(QStringLiteral("appearance/theme_mode"), QStringLiteral("dark"));
        settings.setValue(QStringLiteral("appearance/accent_color"), QStringLiteral("#ffffff"));
        settings.sync();
        RepositoryAdapter restoredMonochrome(&repository, QStringLiteral("test"));
        QCOMPARE(restoredMonochrome.accentColor(), QStringLiteral("#ffffff"));
        restoredMonochrome.setThemeMode(QStringLiteral("light"));
        QCOMPARE(restoredMonochrome.accentColor(), QStringLiteral("#000000"));
        QCOMPARE(settings.value(QStringLiteral("appearance/accent_color")).toString(), QStringLiteral("#000000"));
        restoredMonochrome.setThemeMode(QStringLiteral("dark"));
        QCOMPARE(restoredMonochrome.accentColor(), QStringLiteral("#ffffff"));

        adapter.setThemeMode(QStringLiteral("dark"));
        adapter.setAccentColor(QStringLiteral("#ffffff"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#ffffff"));

        adapter.setThemeMode(QStringLiteral("dark"));
        adapter.setThemeMode(QStringLiteral("invalid"));
        QCOMPARE(adapter.themeMode(), QStringLiteral("dark"));
        adapter.setAccentColor(QStringLiteral("#0D7F74"));
        adapter.setAccentColor(QStringLiteral("#12345"));
        adapter.setAccentColor(QStringLiteral("#12345678"));
        adapter.setAccentColor(QStringLiteral("teal"));
        QCOMPARE(adapter.accentColor(), QStringLiteral("#14655d"));
        QCOMPARE(settings.value(QStringLiteral("appearance/accent_color")).toString(), QStringLiteral("#14655d"));
    }

    void automaticSynchronizationFollowsLocalChanges()
    {
        NetworkNode first;
        NetworkNode second;
        QVERIFY(first.open());
        QVERIFY(second.open());
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, 0));
        const quint16 discoveryPort = reservation.localPort();
        reservation.close();
        QVERIFY2(first.start(discoveryPort), qPrintable(first.error));
        QVERIFY2(second.start(discoveryPort), qPrintable(second.error));
        first.createAdapter(true);
        second.createAdapter(true);
        pairThroughAdapters(first, second);
        QTest::qWait(2000);

        const QString date = QDate::currentDate().toString(Qt::ISODate);
        const QString firstEntryId = first.adapter->createEntry(
            first.adapter->diarySpaceId(), date, false, QStringLiteral("Автоматически с первого"));
        QVERIFY(!firstEntryId.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(second.repository->entry(firstEntryId).has_value(), 25000);

        const QString secondEntryId = second.adapter->createEntry(
            second.adapter->diarySpaceId(), date, false, QStringLiteral("Автоматически со второго"));
        QVERIFY(!secondEntryId.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(first.repository->entry(secondEntryId).has_value(), 25000);
        QTRY_VERIFY_WITH_TIMEOUT(!first.adapter->synchronizing() && !second.adapter->synchronizing(), 25000);

        QSignalSpy firstConflict(first.adapter.get(), &RepositoryAdapter::conflictDetected);
        QSignalSpy secondConflict(second.adapter.get(), &RepositoryAdapter::conflictDetected);
        QSignalSpy firstResolution(first.adapter.get(), &RepositoryAdapter::conflictResolved);
        QSignalSpy secondResolution(second.adapter.get(), &RepositoryAdapter::conflictResolved);
        QVERIFY(first.adapter->setEntryText(firstEntryId, QStringLiteral("Одновременно с первого")));
        QVERIFY(second.adapter->setEntryText(firstEntryId, QStringLiteral("Одновременно со второго")));
        QTRY_VERIFY_WITH_TIMEOUT(first.adapter->conflicts().size() == 1
            && second.adapter->conflicts().size() == 1, 25000);
        QTRY_VERIFY_WITH_TIMEOUT(!firstConflict.isEmpty() && !secondConflict.isEmpty(), 5000);
        QCOMPARE(firstConflict.front().at(0).toString(), first.adapter->conflicts().front().toMap()
            .value(QStringLiteral("id")).toString());
        QCOMPARE(secondConflict.front().at(0).toString(), second.adapter->conflicts().front().toMap()
            .value(QStringLiteral("id")).toString());

        QString selectedOperationId;
        const QVariantList versions = second.adapter->conflicts().front().toMap()
            .value(QStringLiteral("versions")).toList();
        for (const QVariant &value : versions) {
            const QVariantMap version = value.toMap();
            if (version.value(QStringLiteral("valueText")).toString() == QStringLiteral("Одновременно с первого"))
                selectedOperationId = version.value(QStringLiteral("operationId")).toString();
        }
        QVERIFY(!selectedOperationId.isEmpty());
        const QString conflictId = second.adapter->conflicts().front().toMap()
            .value(QStringLiteral("id")).toString();
        QVERIFY(!second.adapter->conflict(conflictId).value(QStringLiteral("resolved")).toBool());
        QVERIFY(second.adapter->resolveConflict(conflictId, selectedOperationId));
        QVERIFY(second.adapter->conflict(conflictId).value(QStringLiteral("resolved")).toBool());
        QCOMPARE(secondResolution.size(), 1);
        QCOMPARE(secondResolution.front().at(0).toString(), conflictId);
        QTRY_VERIFY_WITH_TIMEOUT(first.repository->entry(firstEntryId)->text
            == QStringLiteral("Одновременно с первого"), 25000);
        QTRY_VERIFY_WITH_TIMEOUT(first.adapter->conflicts().isEmpty()
            && second.adapter->conflicts().isEmpty(), 25000);
        QTRY_VERIFY_WITH_TIMEOUT(firstResolution.size() == 1, 5000);
        QCOMPARE(firstResolution.front().at(0).toString(), conflictId);
        QVERIFY(first.adapter->conflict(conflictId).value(QStringLiteral("resolved")).toBool());
    }

    void categoryDeletionUsesSharedRepositoryContract()
    {
        MockAppRepository repository;
        RepositoryAdapter adapter(&repository, QStringLiteral("test"));
        const int spaceCount = adapter.spaces().size();
        const QString categoryId = adapter.createSpace(QStringLiteral("Удаляемая категория"));
        QVERIFY(!categoryId.isEmpty());
        const QString entryId = adapter.createEntry(categoryId, QStringLiteral("2027-01-01"), false,
            QStringLiteral("Запись категории"));
        QVERIFY(!entryId.isEmpty());
        QVERIFY(adapter.deleteSpace(categoryId));
        QCOMPARE(adapter.spaces().size(), spaceCount);
        QVERIFY(!repository.space(categoryId));
        QVERIFY(adapter.entry(entryId).isEmpty());
        QVERIFY(adapter.deleteSpace(categoryId));
        QVERIFY(!adapter.deleteSpace(adapter.diarySpaceId()));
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
