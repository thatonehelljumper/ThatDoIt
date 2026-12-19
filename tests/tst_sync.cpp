#include "storage/SqliteRepository.h"
#include "sync/SyncEngine.h"
#include "sync/SyncProtocol.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace ThatDoIt;

namespace {

const Id LaptopId = QStringLiteral("00000000-0000-4000-8000-0000000000a1");
const Id PhoneId = QStringLiteral("00000000-0000-4000-8000-0000000000b2");
const Id PcId = QStringLiteral("00000000-0000-4000-8000-0000000000c3");
const Id AuthorId = QStringLiteral("00000000-0000-4000-8000-0000000000f1");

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

struct Node
{
    explicit Node(const Id &deviceId)
    {
        repository = std::make_unique<SqliteRepository>(
            std::make_unique<TemporaryPaths>(directory.path()), StorageIdentity{deviceId, AuthorId});
    }

    bool open()
    {
        if (!directory.isValid() || !repository->open(&error))
            return false;
        engine = std::make_unique<SyncEngine>(*repository, deviceId());
        return true;
    }

    [[nodiscard]] Id deviceId() const { return repository->deviceId(); }

    QTemporaryDir directory;
    std::unique_ptr<SqliteRepository> repository;
    std::unique_ptr<SyncEngine> engine;
    QString error;
};

QDateTime timestamp(int hour = 8)
{
    return QDateTime(QDate(2026, 1, 1), QTime(hour, 0), Qt::UTC);
}

Entry makeEntry(const QString &text, Entry::Kind kind = Entry::Kind::Point)
{
    Entry entry;
    entry.id = createId();
    entry.spaceId = SqliteRepository::builtInDiaryId();
    entry.kind = kind;
    entry.text = text;
    entry.date = QDate(2026, 2, 3);
    entry.position = 0;
    entry.createdAt = timestamp();
    if (kind == Entry::Kind::Task)
        entry.description = QStringLiteral("Initial description");
    return entry;
}

QVector<Operation> localOperations(Node &node)
{
    return node.repository->operations(
        node.deviceId(), 1, node.repository->lastSequence(node.deviceId()));
}

Operation latestLocalOperation(Node &node)
{
    const QVector<Operation> operations = localOperations(node);
    return operations.last();
}

bool deliver(Node &source, Node &target, int maximumOperations, QString *error)
{
    const QVector<Operation> batch = source.engine->operationsFor(target.engine->state(), maximumOperations);
    const ApplyBatchResult result = target.engine->applyBatch(batch);
    if (!result.acknowledged) {
        *error = result.errorMessage;
        return false;
    }
    return true;
}

bool synchronize(Node &first, Node &second, QString *error)
{
    for (int round = 0; round < 20; ++round) {
        const QVector<Operation> firstBatch = first.engine->operationsFor(second.engine->state());
        const QVector<Operation> secondBatch = second.engine->operationsFor(first.engine->state());
        if (firstBatch.isEmpty() && secondBatch.isEmpty())
            return true;
        const ApplyBatchResult firstResult = second.engine->applyBatch(firstBatch);
        if (!firstResult.acknowledged) {
            *error = firstResult.errorMessage;
            return false;
        }
        const ApplyBatchResult secondResult = first.engine->applyBatch(secondBatch);
        if (!secondResult.acknowledged) {
            *error = secondResult.errorMessage;
            return false;
        }
    }
    *error = QStringLiteral("Synchronization did not reach a fixed point.");
    return false;
}

bool createBaseTask(Node &source, Node &target, Entry *entry, QString *error)
{
    *entry = makeEntry(QStringLiteral("Base text"), Entry::Kind::Task);
    if (!source.repository->createEntry(*entry, error))
        return false;
    return synchronize(source, target, error);
}

} // namespace

class SyncTest : public QObject
{
    Q_OBJECT

private slots:
    void codecRoundTripsVersionedOperationsStatesAndRanges()
    {
        Operation operation;
        operation.opId = createId();
        operation.deviceId = LaptopId;
        operation.sequence = 9007199254740993ULL; // Deliberately above JSON's safe integer range.
        operation.authorId = AuthorId;
        operation.spaceId = SqliteRepository::builtInDiaryId();
        operation.entityId = createId();
        operation.type = QStringLiteral("entry.set_text");
        operation.payload = QJsonObject{{QStringLiteral("text"), QStringLiteral("Текст")}};
        operation.causalState = {{PhoneId, 9007199254740994ULL}};
        operation.createdAt = timestamp();

        const auto decoded = SyncCodec::operationFromBytes(SyncCodec::toBytes(operation));
        QVERIFY(decoded);
        QCOMPARE(decoded->opId, operation.opId);
        QCOMPARE(decoded->sequence, operation.sequence);
        QCOMPARE(decoded->causalState, operation.causalState);
        QCOMPARE(decoded->payload, operation.payload);
        QCOMPARE(decoded->createdAt, operation.createdAt);

        QJsonObject invalidVersion = SyncCodec::toJson(operation);
        invalidVersion.insert(QStringLiteral("schema_version"), 99);
        QVERIFY(!SyncCodec::operationFromJson(invalidVersion));

        SyncStateMessage state;
        state.deviceId = PhoneId;
        state.receivedSequences = {{LaptopId, 7}, {PhoneId, 3}};
        state.availableSpaces = {SqliteRepository::builtInDiaryId()};
        const auto decodedState = SyncCodec::syncStateFromBytes(SyncCodec::toBytes(state));
        QVERIFY(decodedState);
        QCOMPARE(decodedState->deviceId, state.deviceId);
        QCOMPARE(decodedState->receivedSequences, state.receivedSequences);
        QCOMPARE(decodedState->availableSpaces, state.availableSpaces);

        const Operation::CausalState local{{LaptopId, 2}, {PhoneId, 3}};
        const Operation::CausalState peer{{LaptopId, 4}, {PhoneId, 1}, {PcId, 2}};
        const BidirectionalMissing missing = missingInBothDirections(local, peer);
        QCOMPARE(missing.requestFromPeer.value(LaptopId), QVector<SequenceRange>({{3, 4}}));
        QCOMPARE(missing.requestFromPeer.value(PcId), QVector<SequenceRange>({{1, 2}}));
        QCOMPARE(missing.offerToPeer.value(PhoneId), QVector<SequenceRange>({{2, 3}}));

        operation.causalState.clear();
        Operation concurrent = operation;
        concurrent.opId = createId();
        concurrent.deviceId = PhoneId;
        concurrent.sequence = 1;
        concurrent.createdAt = timestamp(23);
        concurrent.causalState.clear();
        QVERIFY(CausalMerge::areConcurrent(operation, concurrent));
    }

    void laptopPhoneAndPreviouslyOfflinePcRelayHistory()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        Node pc(PcId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QVERIFY(pc.open());
        QString error;
        const Entry entry = makeEntry(QStringLiteral("Created on laptop"));
        QVERIFY2(laptop.repository->createEntry(entry, &error), qPrintable(error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));
        QVERIFY(phone.repository->entry(entry.id));

        const QVector<Operation> relayed = phone.engine->operationsFor(pc.engine->state());
        QCOMPARE(relayed.size(), 1);
        QCOMPARE(relayed.front().deviceId, laptop.deviceId());
        const ApplyBatchResult pcResult = pc.engine->applyBatch(relayed);
        QVERIFY2(pcResult.acknowledged, qPrintable(pcResult.errorMessage));
        QVERIFY(pc.repository->entry(entry.id));
        QCOMPARE(pc.repository->receivedSequences().value(laptop.deviceId()), Operation::Sequence(1));

        Entry pcEntry = makeEntry(QStringLiteral("Created later on PC"));
        QVERIFY2(pc.repository->createEntry(pcEntry, &error), qPrintable(error));
        QVERIFY2(synchronize(pc, phone, &error), qPrintable(error));
        QVERIFY2(synchronize(phone, laptop, &error), qPrintable(error));
        QVERIFY(laptop.repository->entry(pcEntry.id));
        QVERIFY(phone.repository->entry(pcEntry.id));
    }

    void independentOfflineChangesMergeEntitiesAndFields()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QString error;
        Entry task;
        QVERIFY2(createBaseTask(laptop, phone, &task, &error), qPrintable(error));

        QVERIFY(laptop.repository->setEntryText(task.id, QStringLiteral("Laptop text"), &error));
        QVERIFY(laptop.repository->setEntryTime(task.id, QTime(9, 15), &error));
        QVERIFY(phone.repository->setEntryDescription(task.id, QStringLiteral("Phone description"), &error));
        Entry laptopEntry = makeEntry(QStringLiteral("Independent laptop entry"));
        Entry phoneEntry = makeEntry(QStringLiteral("Independent phone entry"));
        QVERIFY(laptop.repository->createEntry(laptopEntry, &error));
        QVERIFY(phone.repository->createEntry(phoneEntry, &error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        for (Node *node : {&laptop, &phone}) {
            QCOMPARE(node->repository->entry(task.id)->text, QStringLiteral("Laptop text"));
            QCOMPARE(node->repository->entry(task.id)->description, QStringLiteral("Phone description"));
            QCOMPARE(node->repository->entry(task.id)->time, QTime(9, 15));
            QVERIFY(node->repository->entry(laptopEntry.id));
            QVERIFY(node->repository->entry(phoneEntry.id));
            QVERIFY(node->repository->conflicts(false).isEmpty());
        }
    }

    void sameFieldConflictResolvesThroughNewOperationWithoutErasingLog()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QString error;
        Entry task;
        QVERIFY2(createBaseTask(laptop, phone, &task, &error), qPrintable(error));
        QVERIFY(laptop.repository->setEntryText(task.id, QStringLiteral("Laptop version"), &error));
        QVERIFY(phone.repository->setEntryText(task.id, QStringLiteral("Phone version"), &error));
        const Operation laptopEdit = latestLocalOperation(laptop);
        const Operation phoneEdit = latestLocalOperation(phone);
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        const auto laptopConflicts = laptop.repository->conflicts(false);
        const auto phoneConflicts = phone.repository->conflicts(false);
        QCOMPARE(laptopConflicts.size(), 1);
        QCOMPARE(phoneConflicts.size(), 1);
        QCOMPARE(laptopConflicts.front().id, phoneConflicts.front().id);
        QVERIFY(laptop.repository->operation(laptopEdit.opId));
        QVERIFY(laptop.repository->operation(phoneEdit.opId));

        QVERIFY2(phone.repository->resolveConflict(
            phoneConflicts.front().id, laptopEdit.opId, &error), qPrintable(error));
        const Operation resolution = latestLocalOperation(phone);
        QCOMPARE(resolution.type, QStringLiteral("conflict.resolve"));
        QVERIFY(resolution.causalState.value(laptop.deviceId()) >= laptopEdit.sequence);
        QVERIFY(resolution.causalState.value(phone.deviceId()) >= phoneEdit.sequence);
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        for (Node *node : {&laptop, &phone}) {
            QCOMPARE(node->repository->entry(task.id)->text, QStringLiteral("Laptop version"));
            const auto resolved = node->repository->conflict(laptopConflicts.front().id);
            QVERIFY(resolved);
            QVERIFY(resolved->isResolved());
            QCOMPARE(resolved->resolutionOperationId, resolution.opId);
            QVERIFY(node->repository->operation(laptopEdit.opId));
            QVERIFY(node->repository->operation(phoneEdit.opId));
        }
    }

    void parallelResolutionsCreateFollowUpConflict()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QString error;
        Entry task;
        QVERIFY2(createBaseTask(laptop, phone, &task, &error), qPrintable(error));
        QVERIFY(laptop.repository->setEntryText(task.id, QStringLiteral("Laptop version"), &error));
        QVERIFY(phone.repository->setEntryText(task.id, QStringLiteral("Phone version"), &error));
        const Operation laptopEdit = latestLocalOperation(laptop);
        const Operation phoneEdit = latestLocalOperation(phone);
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        QVERIFY(laptop.repository->resolveConflict(
            laptop.repository->conflicts(false).front().id, laptopEdit.opId, &error));
        QVERIFY(phone.repository->resolveConflict(
            phone.repository->conflicts(false).front().id, phoneEdit.opId, &error));
        const Operation laptopResolution = latestLocalOperation(laptop);
        const Operation phoneResolution = latestLocalOperation(phone);
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        const auto followUp = laptop.repository->conflicts(false);
        QCOMPARE(followUp.size(), 1);
        QVERIFY(followUp.front().operationIds.contains(laptopResolution.opId));
        QVERIFY(followUp.front().operationIds.contains(phoneResolution.opId));
        QVERIFY2(laptop.repository->resolveConflict(
            followUp.front().id, phoneResolution.opId, &error), qPrintable(error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));
        QCOMPARE(laptop.repository->entry(task.id)->text, QStringLiteral("Phone version"));
        QCOMPARE(phone.repository->entry(task.id)->text, QStringLiteral("Phone version"));
        QVERIFY(laptop.repository->conflicts(false).isEmpty());
        QVERIFY(phone.repository->conflicts(false).isEmpty());
    }

    void deleteEditConflictCanRestoreSelectedEdit()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QString error;
        Entry task;
        QVERIFY2(createBaseTask(laptop, phone, &task, &error), qPrintable(error));
        QVERIFY(laptop.repository->deleteEntry(task.id, &error));
        QVERIFY(phone.repository->setEntryText(task.id, QStringLiteral("Edited offline"), &error));
        const Operation deletion = latestLocalOperation(laptop);
        const Operation edit = latestLocalOperation(phone);
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        QVERIFY(!laptop.repository->entry(task.id));
        QCOMPARE(phone.repository->entry(task.id)->text, QStringLiteral("Edited offline"));
        QCOMPARE(laptop.repository->conflicts(false).size(), 1);
        QCOMPARE(phone.repository->conflicts(false).size(), 1);
        QCOMPARE(laptop.repository->conflicts(false).front().id,
            phone.repository->conflicts(false).front().id);
        QVERIFY(laptop.repository->operation(deletion.opId));
        QVERIFY(laptop.repository->operation(edit.opId));

        QVERIFY2(laptop.repository->resolveConflict(
            laptop.repository->conflicts(false).front().id, edit.opId, &error), qPrintable(error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));
        for (Node *node : {&laptop, &phone}) {
            const auto restored = node->repository->entry(task.id);
            QVERIFY(restored);
            QCOMPARE(restored->text, QStringLiteral("Edited offline"));
            QVERIFY(node->repository->conflicts(false).isEmpty());
        }
    }

    void duplicateDeliveryGapAndPacketLossResumeFromAcknowledgedState()
    {
        Node source(LaptopId);
        Node target(PhoneId);
        QVERIFY(source.open());
        QVERIFY(target.open());
        QString error;
        const Id diaryId = SqliteRepository::builtInDiaryId();
        QVERIFY(source.repository->renameSpace(diaryId, QStringLiteral("First name"), &error));
        QVERIFY(source.repository->renameSpace(diaryId, QStringLiteral("Second name"), &error));
        const QVector<Operation> operations = localOperations(source);
        QCOMPARE(operations.size(), 2);

        const ApplyBatchResult gap = target.engine->applyBatch({operations[1]});
        QVERIFY(!gap.acknowledged);
        QCOMPARE(gap.missingOperations.value(source.deviceId()), QVector<SequenceRange>({{1, 1}}));
        QVERIFY(!target.repository->operation(operations[1].opId));
        QVERIFY(!target.repository->receivedSequences().contains(source.deviceId()));

        const QVector<Operation> firstPacket = source.engine->operationsFor(target.engine->state(), 1);
        QCOMPARE(firstPacket.size(), 1);
        QCOMPARE(firstPacket.front().sequence, Operation::Sequence(1));
        const ApplyBatchResult firstAck = target.engine->applyBatch(firstPacket);
        QVERIFY(firstAck.acknowledged);
        QCOMPARE(firstAck.acknowledgement.receivedSequences.value(source.deviceId()), Operation::Sequence(1));

        const ApplyBatchResult duplicate = target.engine->applyBatch(firstPacket);
        QVERIFY(duplicate.acknowledged);
        QCOMPARE(duplicate.duplicates, 1);
        QCOMPARE(target.repository->operations(source.deviceId(), 1, 2).size(), 1);

        QVERIFY2(deliver(source, target, 100, &error), qPrintable(error));
        QCOMPARE(target.repository->receivedSequences().value(source.deviceId()), Operation::Sequence(2));
        QCOMPARE(target.repository->space(diaryId)->name, QStringLiteral("Second name"));
    }

    void missingThirdDeviceDependencyDefersThenAppliesInCausalOrder()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        Node pc(PcId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QVERIFY(pc.open());
        QString error;
        const Entry entry = makeEntry(QStringLiteral("Initial"));
        QVERIFY(laptop.repository->createEntry(entry, &error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));
        QVERIFY(phone.repository->setEntryText(entry.id, QStringLiteral("Phone edit"), &error));
        const Operation edit = latestLocalOperation(phone);

        const ApplyBatchResult deferred = pc.engine->applyBatch({edit});
        QVERIFY(!deferred.acknowledged);
        QCOMPARE(deferred.missingOperations.value(laptop.deviceId()), QVector<SequenceRange>({{1, 1}}));
        QVERIFY(!pc.repository->operation(edit.opId));
        QVERIFY(!pc.repository->entry(entry.id));

        const QVector<Operation> ordered = phone.engine->operationsFor(pc.engine->state());
        QCOMPARE(ordered.size(), 2);
        QCOMPARE(ordered[0].type, QStringLiteral("entry.create"));
        QCOMPARE(ordered[1].type, QStringLiteral("entry.set_text"));
        const ApplyBatchResult applied = pc.engine->applyBatch(ordered);
        QVERIFY2(applied.acknowledged, qPrintable(applied.errorMessage));
        QCOMPARE(pc.repository->entry(entry.id)->text, QStringLiteral("Phone edit"));
    }

    void readyOperationsCommitWhenAnotherOperationWaitsForDependency()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        Node pc(PcId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QVERIFY(pc.open());
        QString error;
        const Entry entry = makeEntry(QStringLiteral("Ready dependency"));
        QVERIFY(laptop.repository->createEntry(entry, &error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));
        QVERIFY(phone.repository->setEntryText(entry.id, QStringLiteral("Needs laptop history"), &error));
        const Operation edit = latestLocalOperation(phone);
        const Operation create = localOperations(laptop).front();

        const ApplyBatchResult partial = pc.engine->applyBatch({edit, create});
        QVERIFY2(partial.acknowledged, qPrintable(partial.errorMessage));
        QCOMPARE(partial.accepted, 1);
        QCOMPARE(partial.missingOperations.value(laptop.deviceId()), QVector<SequenceRange>({{1, 1}}));
        QVERIFY(pc.repository->entry(entry.id));
        QCOMPARE(pc.repository->receivedSequences().value(laptop.deviceId()), Operation::Sequence(1));
        QVERIFY(!pc.repository->operation(edit.opId));

        const ApplyBatchResult completed = pc.engine->applyBatch({edit});
        QVERIFY2(completed.acknowledged, qPrintable(completed.errorMessage));
        QCOMPARE(pc.repository->entry(entry.id)->text, QStringLiteral("Needs laptop history"));
        QCOMPARE(pc.repository->receivedSequences().value(phone.deviceId()), Operation::Sequence(1));
    }

    void completedEntryStaysInHistoryAfterSynchronization()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QString error;
        Entry completed = makeEntry(QStringLiteral("Completed offline"));
        completed.date = QDate(2025, 12, 31);
        QVERIFY(laptop.repository->createEntry(completed, &error));
        QVERIFY(laptop.repository->setEntryCompleted(completed.id, true, &error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        QVERIFY(phone.repository->entry(completed.id)->isCompleted());
        QVERIFY(phone.repository->entries(completed.spaceId, completed.date, false).isEmpty());
        QCOMPARE(phone.repository->entries(completed.spaceId, completed.date, true).size(), 1);
        const DaySummary summary = phone.repository->daySummary(completed.spaceId, completed.date);
        QCOMPARE(summary.total, 1);
        QCOMPARE(summary.completed, 1);
        const QVector<DaySummary> history = phone.repository->history(completed.spaceId, 10);
        QCOMPARE(history.size(), 1);
        QCOMPARE(history.front().completed, 1);
    }

    void acknowledgementFollowsCommittedTransaction()
    {
        Node source(LaptopId);
        Node target(PhoneId);
        QVERIFY(source.open());
        QVERIFY(target.open());
        QString error;
        const Entry entry = makeEntry(QStringLiteral("Atomic packet"));
        QVERIFY(source.repository->createEntry(entry, &error));
        const QVector<Operation> batch = source.engine->operationsFor(target.engine->state());
        QCOMPARE(batch.size(), 1);

        const QString connectionName = QStringLiteral("sync_failure_%1").arg(createId());
        {
            QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            database.setDatabaseName(target.repository->databasePath());
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(query.exec(QStringLiteral(
                "CREATE TRIGGER fail_sync_operation BEFORE INSERT ON operations "
                "WHEN NEW.type = 'entry.create' "
                "BEGIN SELECT RAISE(ABORT, 'forced sync failure'); END")));
            const ApplyBatchResult failed = target.engine->applyBatch(batch);
            QVERIFY(!failed.acknowledged);
            QVERIFY(!target.repository->entry(entry.id));
            QVERIFY(!target.repository->operation(batch.front().opId));
            QVERIFY(!target.repository->receivedSequences().contains(source.deviceId()));
            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER fail_sync_operation")));
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);

        const ApplyBatchResult committed = target.engine->applyBatch(batch);
        QVERIFY2(committed.acknowledged, qPrintable(committed.errorMessage));
        QVERIFY(target.repository->entry(entry.id));
        QCOMPARE(committed.acknowledgement.receivedSequences.value(source.deviceId()), Operation::Sequence(1));
    }
    void pairingBaselineSkipsOldConflictResolution()
    {
        Node laptop(LaptopId);
        Node phone(PhoneId);
        Node joining(PcId);
        QVERIFY(laptop.open());
        QVERIFY(phone.open());
        QVERIFY(joining.open());
        QString error;
        Entry task;
        QVERIFY2(createBaseTask(laptop, phone, &task, &error), qPrintable(error));
        QVERIFY(laptop.repository->setEntryText(task.id, QStringLiteral("Laptop version"), &error));
        QVERIFY(phone.repository->setEntryText(task.id, QStringLiteral("Phone version"), &error));
        const Operation selected = latestLocalOperation(laptop);
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));
        QVERIFY2(laptop.repository->resolveConflict(
            laptop.repository->conflicts(false).front().id, selected.opId, &error), qPrintable(error));
        QVERIFY2(synchronize(laptop, phone, &error), qPrintable(error));

        Device host;
        host.id = laptop.deviceId();
        host.ownerId = AuthorId;
        host.name = QStringLiteral("Laptop");
        host.platform = Device::Platform::Windows;
        const auto snapshot = laptop.repository->sharedSnapshot();
        QVERIFY(snapshot);
        QVERIFY2(joining.repository->applyPairingSnapshot(
            *snapshot, host, QByteArrayLiteral("host-public-key"), false, &error), qPrintable(error));
        QVERIFY(joining.repository->conflicts(false).isEmpty());

        const QVector<Operation> history = laptop.engine->operationsFor(joining.engine->state());
        bool containsResolution = false;
        for (const Operation &operation : history)
            containsResolution = containsResolution || operation.type == QStringLiteral("conflict.resolve");
        QVERIFY(containsResolution);
        QVERIFY2(joining.repository->applyRemote(history, &error), qPrintable(error));
        QCOMPARE(joining.repository->entry(task.id)->text, QStringLiteral("Laptop version"));
        QVERIFY(joining.repository->conflicts(false).isEmpty());
    }
};

QTEST_GUILESS_MAIN(SyncTest)

#include "tst_sync.moc"
