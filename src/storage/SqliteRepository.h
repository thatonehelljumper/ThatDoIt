#pragma once

#include "core/AttachmentMetadata.h"
#include "core/Conflict.h"
#include "core/Device.h"
#include "core/IAppRepository.h"
#include "storage/StoragePaths.h"
#include "sync/IOperationLog.h"

#include <QByteArray>
#include <QJsonObject>
#include <QSet>
#include <QSqlDatabase>
#include <QUrl>
#include <memory>

namespace ThatDoIt {

class AttachmentStore;

struct StorageIdentity
{
    Id deviceId;
    Id authorId;
};

// Local domain repository and operation journal sharing one SQLite connection.
// Regular mutations write materialized state and their operations in one transaction.
class SqliteRepository final : public IAppRepository, public IOperationLog
{
    Q_OBJECT
    Q_DISABLE_COPY(SqliteRepository)

public:
    explicit SqliteRepository(QObject *parent = nullptr);
    explicit SqliteRepository(
        std::unique_ptr<IStoragePaths> paths,
        StorageIdentity identity = {},
        QObject *parent = nullptr);
    ~SqliteRepository() override;

    [[nodiscard]] static const Id &builtInDiaryId();

    bool open(QString *errorMessage = nullptr);
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] QString databasePath() const;
    [[nodiscard]] int schemaVersion() const;
    [[nodiscard]] Id deviceId() const;
    [[nodiscard]] Id authorId() const;

    [[nodiscard]] QVector<Space> spaces() const override;
    [[nodiscard]] std::optional<Space> space(const Id &spaceId) const override;
    [[nodiscard]] QVector<Entry> entries(
        const Id &spaceId, const QDate &date, bool includeCompleted) const override;
    [[nodiscard]] std::optional<Entry> entry(const Id &entryId) const override;
    [[nodiscard]] DaySummary daySummary(const Id &spaceId, const QDate &date) const override;
    [[nodiscard]] QVector<DaySummary> history(const Id &spaceId, int limit) const override;
    [[nodiscard]] QVector<Entry> upcomingEntries(const QDate &fromDate, int limit) const override;
    [[nodiscard]] QVector<Entry> search(const QString &query) const override;

    bool createSpace(const Space &space, QString *errorMessage = nullptr) override;
    bool renameSpace(const Id &spaceId, const QString &name, QString *errorMessage = nullptr) override;
    bool setSpaceSyncScope(
        const Id &spaceId, Space::SyncScope syncScope, QString *errorMessage = nullptr) override;
    bool deleteSpace(const Id &spaceId, QString *errorMessage = nullptr) override;
    bool clearAllData(QString *errorMessage = nullptr) override;

    bool createEntry(const Entry &entry, QString *errorMessage = nullptr) override;
    bool setEntryText(const Id &entryId, const QString &text, QString *errorMessage = nullptr) override;
    bool setEntryDescription(
        const Id &entryId, const QString &description, QString *errorMessage = nullptr) override;
    bool setEntryDate(const Id &entryId, const QDate &date, QString *errorMessage = nullptr) override;
    bool setEntryTime(const Id &entryId, const QTime &time, QString *errorMessage = nullptr) override;
    bool setEntryPosition(const Id &entryId, qint64 position, QString *errorMessage = nullptr) override;
    bool setEntryParent(const Id &entryId, const Id &parentId, QString *errorMessage = nullptr) override;
    bool setEntryCompleted(const Id &entryId, bool completed, QString *errorMessage = nullptr) override;
    bool deleteEntry(const Id &entryId, QString *errorMessage = nullptr) override;
    bool restoreEntry(const Id &entryId, QString *errorMessage = nullptr) override;

    // Conflict resolution appends conflict.resolve without rewriting the journal.
    [[nodiscard]] QVector<Conflict> conflicts(bool includeResolved = true) const;
    [[nodiscard]] std::optional<Conflict> conflict(const Id &conflictId) const;
    bool resolveConflict(
        const Id &conflictId, const Id &selectedOperationId, QString *errorMessage = nullptr);

    // The UI adapter exposes these concrete local attachment capabilities to QML;
    // the shared IAppRepository contract remains independent of file storage.
    [[nodiscard]] std::optional<AttachmentMetadata> addImageAttachment(
        const Id &entryId, const QUrl &source, QString *errorMessage = nullptr);
    bool removeAttachment(const Id &entryId, const QString &sha256, QString *errorMessage = nullptr);
    [[nodiscard]] QVector<AttachmentMetadata> attachments(const Id &entryId) const;
    [[nodiscard]] bool hasAttachmentBlob(const QString &sha256) const;
    [[nodiscard]] QString attachmentBlobPath(const QString &sha256) const;
    [[nodiscard]] QVector<QString> missingBlobHashes() const;
    [[nodiscard]] qint64 sharedAttachmentSize(const QString &sha256) const;
    [[nodiscard]] qint64 incomingAttachmentBlobSize(const QString &sha256) const;
    bool receiveAttachmentBlobChunk(
        const QString &sha256, qint64 totalSize, qint64 offset, const QByteArray &data,
        QString *errorMessage = nullptr);

    [[nodiscard]] QList<Id> sharedSpaceIds() const;
    [[nodiscard]] std::optional<QJsonObject> diarySnapshot() const;
    [[nodiscard]] std::optional<QJsonObject> sharedSnapshot() const;
    [[nodiscard]] bool hasSharedDataForPairing() const;
    bool applyDiarySnapshot(const QJsonObject &snapshot, bool createBackup, QString *errorMessage = nullptr);
    bool applyPairingSnapshot(
        const QJsonObject &snapshot, const Device &host, const QByteArray &hostKey,
        bool createBackup, QString *errorMessage = nullptr);
    [[nodiscard]] bool hasPendingSharedChanges(const Operation::CausalState &synchronizedSequences) const;
    [[nodiscard]] QVector<Device> synchronizationDevices() const;
    [[nodiscard]] std::optional<Device> synchronizationDevice(const Id &deviceId) const;
    [[nodiscard]] QByteArray trustedDeviceCertificate(const Id &deviceId) const;
    bool trustDevice(const Device &device, const QByteArray &key, QString *errorMessage = nullptr);
    bool renameSynchronizationDevice(const Id &deviceId, const QString &name, QString *errorMessage = nullptr);
    bool updateSynchronizationDevicePresence(const Device &device, QString *errorMessage = nullptr);
    bool removeDevice(const Id &deviceId, QString *errorMessage = nullptr);
    bool markDeviceSynchronized(const Id &deviceId, QString *errorMessage = nullptr);
    bool markDeviceSynchronized(
        const Id &deviceId, const Operation::CausalState &synchronizedSequences, QString *errorMessage = nullptr);
    bool adoptAuthorForPairing(const Id &authorId, QString *errorMessage = nullptr);

    bool appendLocal(const Operation &operation, QString *errorMessage = nullptr) override;
    bool applyRemote(const QVector<Operation> &operations, QString *errorMessage = nullptr) override;
    bool applyRemoteBatch(
        const QVector<Operation> &operations, const OperationRanges &excludedRanges,
        QString *errorMessage = nullptr) override;
    [[nodiscard]] bool isSequenceExcluded(
        const Id &deviceId, Operation::Sequence sequence) const override;

    [[nodiscard]] std::optional<Operation> operation(const Id &opId) const override;
    [[nodiscard]] QVector<Operation> operations(
        const Id &deviceId,
        Operation::Sequence firstSequence,
        Operation::Sequence lastSequence) const override;
    [[nodiscard]] Operation::Sequence lastSequence(const Id &deviceId) const override;
    [[nodiscard]] Operation::CausalState receivedSequences() const override;

signals:
    void attachmentsChanged(const QString &entryId);
    void conflictsChanged();

private:
    bool migrate(QString *errorMessage);
    bool ensureIdentity(QString *errorMessage);
    bool ensureBuiltInDiary(QString *errorMessage);

    [[nodiscard]] std::optional<Space> spaceRecord(const Id &spaceId, bool includeDeleted) const;
    [[nodiscard]] std::optional<Entry> entryRecord(
        const Id &entryId, bool includeDeleted, bool *deleted = nullptr) const;
    [[nodiscard]] QVector<Entry> childEntries(const Id &parentId, bool includeDeleted) const;
    [[nodiscard]] bool hasChildren(const Id &entryId) const;
    [[nodiscard]] std::optional<AttachmentMetadata> attachmentRecord(
        const Id &entryId, const QString &sha256) const;

    bool insertEntryRecord(const Entry &entry, QString *errorMessage);
    bool insertSpaceRecord(const Space &space, QString *errorMessage);
    bool shiftSiblingsForInsert(const Entry &entry, QString *errorMessage);
    bool insertAttachmentRecord(
        const Id &entryId, const AttachmentMetadata &metadata, const QDateTime &createdAt, QString *errorMessage);

    Operation makeLocalOperation(
        const Id &spaceId,
        const Id &entityId,
        const QString &type,
        const QJsonObject &payload,
        const QDateTime &createdAt) const;
    bool appendLocalInTransaction(Operation operation, QString *errorMessage);
    bool applyRemoteInternal(
        const QVector<Operation> &operations, const OperationRanges &excludedRanges,
        QString *errorMessage);
    bool appendJournal(const Operation &operation, QString *errorMessage);
    bool advanceReceivedSequence(const Id &deviceId, QString *errorMessage);
    enum class MergeAction { Apply, Skip, Failed };
    MergeAction prepareMutation(const Operation &operation, QString *errorMessage);
    bool materializeRemote(const Operation &operation, QString *errorMessage);
    bool materializeOperation(const Operation &operation, QString *errorMessage);
    bool materializeDiaryReplacement(const Operation &operation, QString *errorMessage);
    bool createDiaryBackupInTransaction(QString *errorMessage);
    bool createSharedBackupInTransaction(QString *errorMessage);
    bool applySharedSnapshotInTransaction(const QJsonObject &snapshot, QString *errorMessage);
    [[nodiscard]] Operation::CausalState pairingBaseline() const;
    bool materializeResolution(const Operation &operation, QString *errorMessage);
    bool materializeSelection(const Operation &resolution, QSet<Id> &visiting, QString *errorMessage);
    [[nodiscard]] QVector<Operation> entityOperations(const Id &entityId) const;
    [[nodiscard]] std::optional<Conflict> conflictRecord(const Id &conflictId) const;
    bool storeConflict(const Conflict &conflict, QString *errorMessage);

    bool updateEntryText(const Entry &entry, const QString &text, const QDateTime &now, QString *errorMessage);
    bool updateEntryDate(const Entry &entry, const QDate &date, const QDateTime &now, QString *errorMessage);
    bool updateEntryPosition(
        const Entry &entry, qint64 position, const QDateTime &now, QString *errorMessage);
    bool updateEntryCompletion(
        const Entry &entry, bool completed, const QDateTime &now, QString *errorMessage);
    bool updateEntryDeletion(
        const Entry &entry, bool deleted, const QDateTime &now, QString *errorMessage);

    std::unique_ptr<IStoragePaths> m_paths;
    std::unique_ptr<AttachmentStore> m_attachmentStore;
    StorageIdentity m_requestedIdentity;
    QSqlDatabase m_db;
    QString m_connectionName;
    QString m_databasePath;
    Id m_deviceId;
    Id m_authorId;
    int m_schemaVersion = 0;
    bool m_open = false;
    bool m_conflictsChanged = false;
};

} // namespace ThatDoIt
