#include "core/AttachmentPolicy.h"
#include "storage/SqliteRepository.h"
#include "sync/lan/LanSyncNode.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QtTest>
#include <memory>

using namespace ThatDoIt;

namespace {

const Id FirstId = QStringLiteral("00000000-0000-4000-8000-000000000101");
const Id SecondId = QStringLiteral("00000000-0000-4000-8000-000000000102");
const Id ThirdId = QStringLiteral("00000000-0000-4000-8000-000000000103");
const Id OwnerId = QStringLiteral("00000000-0000-4000-8000-0000000001f1");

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
    explicit Node(const Id &id)
        : deviceId(id)
    {
        openRepository();
    }

    void openRepository()
    {
        repository = std::make_unique<SqliteRepository>(
            std::make_unique<TemporaryPaths>(directory.path()), StorageIdentity{deviceId, OwnerId});
    }

    bool open()
    {
        return directory.isValid() && repository->open(&error);
    }

    bool start(bool discovery = false, quint16 discoveryPort = 0, int chunkBytes = 48 * 1024)
    {
        network = std::make_unique<LanSyncNode>(*repository);
        LanSyncConfig config;
        config.discoveryEnabled = discovery;
        config.discoveryPort = discoveryPort;
        config.blobChunkBytes = chunkBytes;
        return network->start(config, &error);
    }

    void restart()
    {
        network->stop();
        network.reset();
        repository.reset();
        openRepository();
        if (!open())
            return;
        start(false, 0, 64);
    }

    [[nodiscard]] DiscoveredPeer peer() const
    {
        DiscoveredPeer peer;
        peer.deviceId = deviceId;
        peer.address = QHostAddress::LocalHost;
        peer.port = network->listeningPort();
        peer.keyFingerprint = network->keyFingerprint();
        return peer;
    }

    [[nodiscard]] QString dataPath(const QString &name) const
    {
        return QDir(directory.path()).filePath(name);
    }

    QTemporaryDir directory;
    Id deviceId;
    std::unique_ptr<SqliteRepository> repository;
    std::unique_ptr<LanSyncNode> network;
    QString error;
};

Entry makeEntry(const QString &text, const Id &spaceId = SqliteRepository::builtInDiaryId())
{
    Entry entry;
    entry.id = createId();
    entry.spaceId = spaceId;
    entry.kind = Entry::Kind::Point;
    entry.text = text;
    entry.date = QDate(2026, 12, 16);
    entry.createdAt = QDateTime(QDate(2026, 12, 16), QTime(12, 0), Qt::UTC);
    return entry;
}

void pair(Node &trusted, Node &joining)
{
    const QString code = trusted.network->beginPairing(&trusted.error);
    QVERIFY2(code.size() == 8, qPrintable(trusted.error));
    QVERIFY2(joining.network->requestPairing(trusted.peer(), code, &joining.error), qPrintable(joining.error));
    QTRY_VERIFY_WITH_TIMEOUT(trusted.network->pendingPairingRequests().size() == 1, 15000);
    const PairingRequest request = trusted.network->pendingPairingRequests().front();
    QCOMPARE(request.deviceId, joining.deviceId);
    QCOMPARE(request.authorId, joining.repository->authorId());
    QVERIFY2(trusted.network->confirmPairing(joining.deviceId, true, &trusted.error), qPrintable(trusted.error));
    QTRY_VERIFY_WITH_TIMEOUT(!joining.repository->trustedDeviceCertificate(trusted.deviceId).isEmpty(), 15000);
    QVERIFY(!trusted.repository->trustedDeviceCertificate(joining.deviceId).isEmpty());
}

void synchronize(Node &first, Node &second)
{
    QSignalSpy firstFinished(first.network.get(), &LanSyncNode::synchronizationFinished);
    QSignalSpy secondFinished(second.network.get(), &LanSyncNode::synchronizationFinished);
    QVERIFY2(first.network->synchronizeWith(second.peer(), &first.error), qPrintable(first.error));
    QTRY_VERIFY_WITH_TIMEOUT(!firstFinished.isEmpty(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(!secondFinished.isEmpty(), 20000);
    QCOMPARE(firstFinished.front().at(0).toString(), second.deviceId);
    QCOMPARE(secondFinished.front().at(0).toString(), first.deviceId);
    QVERIFY2(firstFinished.front().at(1).toString().isEmpty(),
        qPrintable(firstFinished.front().at(1).toString()));
    QVERIFY2(secondFinished.front().at(1).toString().isEmpty(),
        qPrintable(secondFinished.front().at(1).toString()));
}

QByteArray imageBytes(int payloadBytes = 128 * 1024)
{
    return QByteArray::fromHex("89504e470d0a1a0a") + QByteArray(payloadBytes, 'x');
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(bytes) == bytes.size() && file.flush();
}

} // namespace

class LanSyncTest : public QObject
{
    Q_OBJECT

private slots:
    void discoveryDoesNotGrantAccessAndWrongPairingCodeFails()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, 0));
        const quint16 discoveryPort = reservation.localPort();
        reservation.close();
        QVERIFY2(first.start(true, discoveryPort), qPrintable(first.error));
        QVERIFY2(second.start(true, discoveryPort), qPrintable(second.error));
        first.network->setLocalDeviceName(QStringLiteral("Домашний ПК"));
        second.network->setLocalDeviceName(QStringLiteral("Телефон у окна"));
        first.network->announceNow();
        second.network->announceNow();
        QTRY_VERIFY_WITH_TIMEOUT(!first.network->discoveredPeers().isEmpty(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!second.network->discoveredPeers().isEmpty(), 10000);
        const DiscoveredPeer discovered = first.network->discoveredPeers().front();
        QCOMPARE(discovered.deviceId, second.deviceId);
        QCOMPARE(discovered.deviceName, QStringLiteral("Телефон у окна"));
        QCOMPARE(discovered.keyFingerprint, second.network->keyFingerprint());

        QString code = second.network->beginPairing();
        if (code == QStringLiteral("00000000"))
            code = QStringLiteral("00000001");
        QSignalSpy failed(second.network.get(), &LanSyncNode::pairingFinished);
        QVERIFY(first.network->requestPairing(discovered, QStringLiteral("00000000"), &first.error));
        QTRY_VERIFY_WITH_TIMEOUT(!failed.isEmpty(), 15000);
        QVERIFY(!failed.front().at(1).toString().isEmpty());
        QVERIFY(second.repository->synchronizationDevices().isEmpty());
        QVERIFY(second.network->pendingPairingRequests().isEmpty());

        const Entry privateEntry = makeEntry(QStringLiteral("Not for an unpaired node"));
        QVERIFY(second.repository->createEntry(privateEntry));
        QVERIFY(!first.network->synchronizeWith(second.peer(), &first.error));
        QVERIFY(!first.repository->entry(privateEntry.id));
    }

    void activeSessionsCanStopAndRestartImmediately()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QVERIFY2(first.start(), qPrintable(first.error));
        QVERIFY2(second.start(), qPrintable(second.error));
        pair(first, second);

        QVERIFY2(first.network->synchronizeWith(second.peer(), &first.error), qPrintable(first.error));
        first.network->stop();
        second.network->stop();
        QVERIFY(!first.network->isRunning());
        QVERIFY(!second.network->isRunning());

        LanSyncConfig config;
        config.discoveryEnabled = false;
        QVERIFY2(first.network->start(config, &first.error), qPrintable(first.error));
        QVERIFY2(second.network->start(config, &second.error), qPrintable(second.error));
        Entry entry = makeEntry(QStringLiteral("After immediate restart"));
        QVERIFY(first.repository->createEntry(entry));
        synchronize(first, second);
        QVERIFY(second.repository->entry(entry.id));
    }

    void pairingAvailabilityTracksRapidChanges()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, 0));
        const quint16 discoveryPort = reservation.localPort();
        reservation.close();
        QVERIFY2(first.start(true, discoveryPort), qPrintable(first.error));
        QVERIFY2(second.start(true, discoveryPort), qPrintable(second.error));
        QTRY_VERIFY_WITH_TIMEOUT(!first.network->discoveredPeers().isEmpty(), 10000);
        QSignalSpy changes(first.network.get(), &LanSyncNode::discoveredPeersChanged);

        for (int iteration = 0; iteration < 6; ++iteration) {
            int previousCount = changes.count();
            QVERIFY(!second.network->beginPairing(&second.error).isEmpty());
            QTRY_VERIFY_WITH_TIMEOUT(changes.count() > previousCount, 5000);
            QTRY_VERIFY_WITH_TIMEOUT(first.network->discoveredPeers().front().pairingAvailable, 5000);

            previousCount = changes.count();
            second.network->cancelPairing();
            QTRY_VERIFY_WITH_TIMEOUT(changes.count() > previousCount, 5000);
            QTRY_VERIFY_WITH_TIMEOUT(!first.network->discoveredPeers().front().pairingAvailable, 5000);
        }
    }

    void discoveryRejectsOutOfOrderPairingState()
    {
        Node node(FirstId);
        QVERIFY(node.open());
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, 0));
        const quint16 discoveryPort = reservation.localPort();
        reservation.close();
        QVERIFY2(node.start(true, discoveryPort), qPrintable(node.error));

        QUdpSocket sender;
        const QString sessionId = createId();
        auto announce = [&](quint64 sequence, bool pairingAvailable, const QString &instance) {
            const QByteArray payload = QJsonDocument(QJsonObject{
                {QStringLiteral("service"), QStringLiteral("thatdoit-lan")},
                {QStringLiteral("protocol_version"), 1},
                {QStringLiteral("device_id"), ThirdId},
                {QStringLiteral("port"), 45000},
                {QStringLiteral("key_fingerprint"), QString(64, QLatin1Char('a'))},
                {QStringLiteral("pairing_available"), pairingAvailable},
                {QStringLiteral("announcement_id"), instance},
                {QStringLiteral("announcement_sequence"), QString::number(sequence)},
            }).toJson(QJsonDocument::Compact);
            QVERIFY(sender.writeDatagram(payload, QHostAddress::LocalHost, discoveryPort) == payload.size());
        };

        announce(2, false, sessionId);
        QTRY_VERIFY_WITH_TIMEOUT(!node.network->discoveredPeers().isEmpty(), 5000);
        QVERIFY(!node.network->discoveredPeers().front().pairingAvailable);
        announce(1, true, sessionId);
        QTest::qWait(100);
        QVERIFY(!node.network->discoveredPeers().front().pairingAvailable);

        announce(3, true, sessionId);
        QTRY_VERIFY_WITH_TIMEOUT(node.network->discoveredPeers().front().pairingAvailable, 5000);
        announce(3, false, sessionId);
        QTest::qWait(100);
        QVERIFY(node.network->discoveredPeers().front().pairingAvailable);

        announce(1, false, createId());
        QTRY_VERIFY_WITH_TIMEOUT(!node.network->discoveredPeers().front().pairingAvailable, 5000);
    }

    void pairedNodesExchangeChangesInBothDirections()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QVERIFY2(first.start(), qPrintable(first.error));
        QVERIFY2(second.start(), qPrintable(second.error));
        QVERIFY(second.repository->adoptAuthorForPairing(createId(), &second.error));
        QVERIFY(second.repository->authorId() != first.repository->authorId());
        pair(first, second);
        QCOMPARE(second.repository->authorId(), first.repository->authorId());

        Entry firstEntry = makeEntry(QStringLiteral("Created on first"));
        Entry secondEntry = makeEntry(QStringLiteral("Created on second"));
        QVERIFY(first.repository->createEntry(firstEntry));
        QVERIFY(second.repository->createEntry(secondEntry));
        synchronize(first, second);
        QVERIFY(first.repository->entry(secondEntry.id));
        QVERIFY(second.repository->entry(firstEntry.id));
        QCOMPARE(first.repository->receivedSequences().value(first.deviceId), Operation::Sequence(1));
        QCOMPARE(first.repository->receivedSequences().value(second.deviceId), Operation::Sequence(1));

        synchronize(first, second);
        QCOMPARE(first.repository->operations(second.deviceId, 1, 10).size(), 1);
    }

    void thirdNodeReceivesHistoryThroughPairedIntermediary()
    {
        Node laptop(FirstId);
        Node phone(SecondId);
        Node pc(ThirdId);
        for (Node *node : {&laptop, &phone, &pc})
            QVERIFY(node->open());
        for (Node *node : {&laptop, &phone, &pc})
            QVERIFY2(node->start(), qPrintable(node->error));
        pair(laptop, phone);
        pair(phone, pc);

        Entry entry = makeEntry(QStringLiteral("Laptop history through phone"));
        QVERIFY(laptop.repository->createEntry(entry));
        synchronize(laptop, phone);
        synchronize(phone, pc);
        QVERIFY(pc.repository->entry(entry.id));
        QCOMPARE(pc.repository->operations(laptop.deviceId, 1, 1).size(), 1);
        QVERIFY(!pc.repository->synchronizationDevice(laptop.deviceId));

        Entry pcEntry = makeEntry(QStringLiteral("PC offline change"));
        QVERIFY(pc.repository->createEntry(pcEntry));
        synchronize(pc, phone);
        synchronize(phone, laptop);
        QVERIFY(laptop.repository->entry(pcEntry.id));
    }

    void revokedDeviceCannotStartAnotherTlsSession()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QVERIFY2(first.start(), qPrintable(first.error));
        QVERIFY2(second.start(), qPrintable(second.error));
        pair(first, second);

        Entry beforeRevoke = makeEntry(QStringLiteral("Before revoke"));
        QVERIFY(first.repository->createEntry(beforeRevoke));
        synchronize(first, second);
        QVERIFY(second.repository->entry(beforeRevoke.id));

        Entry afterRevoke = makeEntry(QStringLiteral("After revoke"));
        QVERIFY(first.repository->createEntry(afterRevoke));
        QVERIFY2(first.network->removeDevice(second.deviceId, &first.error), qPrintable(first.error));
        QVERIFY(!first.repository->synchronizationDevice(second.deviceId).has_value());
        QVERIFY(first.repository->trustedDeviceCertificate(second.deviceId).isEmpty());
        QVERIFY(first.repository->synchronizationDevices().isEmpty());

        QSignalSpy failed(second.network.get(), &LanSyncNode::synchronizationFinished);
        QSignalSpy revoked(second.network.get(), &LanSyncNode::deviceRevoked);
        QVERIFY2(second.network->synchronizeWith(first.peer(), &second.error), qPrintable(second.error));
        QTRY_VERIFY_WITH_TIMEOUT(!failed.isEmpty(), 15000);
        QVERIFY(!failed.front().at(1).toString().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!revoked.isEmpty(), 5000);
        QCOMPARE(revoked.front().at(0).toString(), first.deviceId);
        QVERIFY(!second.repository->synchronizationDevice(first.deviceId).has_value());
        QVERIFY(second.repository->trustedDeviceCertificate(first.deviceId).isEmpty());
        QVERIFY(!second.network->synchronizeWith(first.peer(), &second.error));
        QVERIFY(!second.repository->entry(afterRevoke.id));

        pair(first, second);
        QVERIFY(first.repository->synchronizationDevice(second.deviceId).has_value());
        QVERIFY(second.repository->synchronizationDevice(first.deviceId).has_value());

        Entry onSecondAfterPair = makeEntry(QStringLiteral("From second after re-pairing"));
        QVERIFY(second.repository->createEntry(onSecondAfterPair));
        synchronize(first, second);
        QVERIFY(first.repository->entry(afterRevoke.id));
        QVERIFY(second.repository->entry(afterRevoke.id));
        QVERIFY(first.repository->entry(onSecondAfterPair.id));
        QCOMPARE(first.repository->operations(first.deviceId, 1, 10).size(), 3);
        QCOMPARE(second.repository->operations(second.deviceId, 1, 10).size(), 2);
    }

    void localOnlyHistoryIsExcludedWithoutBreakingSharedSequences()
    {
        Node first(FirstId);
        Node second(SecondId);
        Node third(ThirdId);
        for (Node *node : {&first, &second, &third})
            QVERIFY(node->open());
        for (Node *node : {&first, &second, &third})
            QVERIFY2(node->start(), qPrintable(node->error));

        Space local;
        local.id = createId();
        local.name = QStringLiteral("Private space");
        local.kind = Space::Kind::Category;
        local.syncScope = Space::SyncScope::LocalOnly;
        local.createdAt = QDateTime::currentDateTimeUtc();
        QVERIFY(first.repository->createSpace(local));
        Entry privateEntry = makeEntry(QStringLiteral("Private text"), local.id);
        Entry sharedEntry = makeEntry(QStringLiteral("Shared after private sequence"));
        QVERIFY(first.repository->createEntry(privateEntry));
        QVERIFY(first.repository->createEntry(sharedEntry));
        QCOMPARE(first.repository->lastSequence(first.deviceId), Operation::Sequence(3));

        pair(first, second);
        pair(second, third);
        synchronize(first, second);
        QVERIFY(second.repository->entry(sharedEntry.id));
        QVERIFY(!second.repository->entry(privateEntry.id));
        QVERIFY(!second.repository->space(local.id));
        QVERIFY(second.repository->search(QStringLiteral("Private text")).isEmpty());
        QCOMPARE(second.repository->receivedSequences().value(first.deviceId), Operation::Sequence(3));
        QCOMPARE(second.repository->operations(first.deviceId, 1, 3).size(), 1);

        synchronize(second, third);
        QVERIFY(third.repository->entry(sharedEntry.id));
        QVERIFY(!third.repository->entry(privateEntry.id));
        QCOMPARE(third.repository->receivedSequences().value(first.deviceId), Operation::Sequence(3));
        QCOMPARE(third.repository->operations(first.deviceId, 1, 3).size(), 1);

        QVERIFY(!first.repository->setSpaceSyncScope(
            SqliteRepository::builtInDiaryId(), Space::SyncScope::LocalOnly, &first.error));
        QVERIFY(first.error.contains(QStringLiteral("remote copies")));
    }

    void blobTransferResumesFromPartialFileAfterDisconnect()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QVERIFY2(first.start(false, 0, 64), qPrintable(first.error));
        QVERIFY2(second.start(false, 0, 64), qPrintable(second.error));
        pair(first, second);

        const QByteArray bytes = imageBytes();
        QVERIFY(writeBytes(first.dataPath(QStringLiteral("network.png")), bytes));
        Entry entry = makeEntry(QStringLiteral("Task with image"));
        QVERIFY(first.repository->createEntry(entry));
        const auto metadata = first.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(first.dataPath(QStringLiteral("network.png"))), &first.error);
        QVERIFY2(metadata, qPrintable(first.error));

        QSignalSpy firstInterrupted(first.network.get(), &LanSyncNode::synchronizationFinished);
        bool stopped = false;
        connect(second.network.get(), &LanSyncNode::blobTransferProgress, second.network.get(),
            [&second, &stopped](const QString &, qint64 received, qint64 total) {
                if (!stopped && received < total) {
                    stopped = true;
                    QMetaObject::invokeMethod(second.network.get(), &LanSyncNode::stop, Qt::QueuedConnection);
                }
            });
        QVERIFY(first.network->synchronizeWith(second.peer(), &first.error));
        QTRY_VERIFY_WITH_TIMEOUT(stopped, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!firstInterrupted.isEmpty(), 15000);
        QVERIFY(!firstInterrupted.front().at(1).toString().isEmpty());
        const QString partialPath = second.dataPath(QStringLiteral("blob-tmp/") + metadata->sha256 + QStringLiteral(".part"));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(partialPath), 5000);
        QVERIFY(QFileInfo(partialPath).size() >= 64);
        QVERIFY(QFileInfo(partialPath).size() < bytes.size());
        QVERIFY(!second.repository->hasAttachmentBlob(metadata->sha256));

        second.start(false, 0, 64);
        synchronize(first, second);
        QVERIFY(second.repository->hasAttachmentBlob(metadata->sha256));
        QVERIFY(!QFileInfo::exists(partialPath));
        QFile received(second.repository->attachmentBlobPath(metadata->sha256));
        QVERIFY(received.open(QIODevice::ReadOnly));
        QCOMPARE(received.readAll(), bytes);
        QCOMPARE(second.repository->operations(first.deviceId, 1, 10).size(), 2);
    }

    void transferredImageOpensAfterRepositoryRestart()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QVERIFY2(first.start(false, 0, 64), qPrintable(first.error));
        QVERIFY2(second.start(false, 0, 64), qPrintable(second.error));
        pair(first, second);

        const QByteArray bytes = QByteArray::fromBase64(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=");
        QVERIFY(writeBytes(first.dataPath(QStringLiteral("readable.png")), bytes));
        Entry entry = makeEntry(QStringLiteral("Image survives restart"));
        QVERIFY(first.repository->createEntry(entry));
        const auto metadata = first.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(first.dataPath(QStringLiteral("readable.png"))), &first.error);
        QVERIFY2(metadata, qPrintable(first.error));

        synchronize(first, second);
        QVERIFY(second.repository->hasAttachmentBlob(metadata->sha256));
        QVERIFY(!first.repository->synchronizationDevice(second.deviceId)->hasPendingChanges);
        QVERIFY(!second.repository->synchronizationDevice(first.deviceId)->hasPendingChanges);

        second.restart();
        QVERIFY2(second.repository->isOpen(), qPrintable(second.error));
        const QString receivedPath = second.repository->attachmentBlobPath(metadata->sha256);
        QVERIFY(!receivedPath.isEmpty());
        QImageReader reader(receivedPath);
        const QImage image = reader.read();
        QVERIFY2(!image.isNull(), qPrintable(reader.errorString()));
        QCOMPARE(image.size(), QSize(1, 1));
        QVERIFY(second.repository->missingBlobHashes().isEmpty());

        synchronize(first, second);
        QCOMPARE(second.repository->operations(first.deviceId, 1, 10).size(), 2);
    }

    void manualDiarySnapshotSupportsCancelReplaceAndRepeatedBackups()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QVERIFY2(first.start(), qPrintable(first.error));
        QVERIFY2(second.start(), qPrintable(second.error));
        first.network->setLocalDeviceName(QStringLiteral("Исходный ПК"));
        second.network->setLocalDeviceName(QStringLiteral("Принимающий телефон"));
        pair(first, second);

        Entry firstEntry = makeEntry(QStringLiteral("Состояние исходного устройства"));
        Entry secondEntry = makeEntry(QStringLiteral("Локальная версия до принятия"));
        QVERIFY(first.repository->createEntry(firstEntry));
        QVERIFY(second.repository->createEntry(secondEntry));
        Space local;
        local.id = createId();
        local.name = QStringLiteral("Личное");
        local.kind = Space::Kind::Category;
        local.syncScope = Space::SyncScope::LocalOnly;
        local.createdAt = QDateTime::currentDateTimeUtc();
        QVERIFY(second.repository->createSpace(local));
        Entry privateEntry = makeEntry(QStringLiteral("Не входит в замену"), local.id);
        QVERIFY(second.repository->createEntry(privateEntry));

        auto snapshotSession = [&](bool accepted, bool backup) {
            QSignalSpy offered(second.network.get(), &LanSyncNode::diarySnapshotOffered);
            QSignalSpy firstFinished(first.network.get(), &LanSyncNode::synchronizationFinished);
            QSignalSpy secondFinished(second.network.get(), &LanSyncNode::synchronizationFinished);
            QVERIFY2(second.network->requestDiarySnapshot(first.peer(), &second.error), qPrintable(second.error));
            QTRY_VERIFY_WITH_TIMEOUT(!offered.isEmpty(), 15000);
            QCOMPARE(offered.front().at(0).toString(), first.deviceId);
            QCOMPARE(offered.front().at(1).toString(), QStringLiteral("Исходный ПК"));
            const QJsonObject snapshot = offered.front().at(2).toJsonObject();
            QCOMPARE(snapshot.value(QStringLiteral("entries")).toArray().size(), 1);
            QVERIFY2(second.network->completeDiarySnapshot(first.deviceId, accepted, backup, &second.error),
                qPrintable(second.error));
            QTRY_VERIFY_WITH_TIMEOUT(!firstFinished.isEmpty(), 15000);
            QTRY_VERIFY_WITH_TIMEOUT(!secondFinished.isEmpty(), 15000);
            QVERIFY2(firstFinished.front().at(1).toString().isEmpty(),
                qPrintable(firstFinished.front().at(1).toString()));
            QVERIFY2(secondFinished.front().at(1).toString().isEmpty(),
                qPrintable(secondFinished.front().at(1).toString()));
        };

        const Operation::Sequence firstSequence = first.repository->lastSequence(first.deviceId);
        const Operation::Sequence secondSequence = second.repository->lastSequence(second.deviceId);
        snapshotSession(false, false);
        QVERIFY(first.repository->entry(firstEntry.id));
        QVERIFY(!first.repository->entry(secondEntry.id));
        QVERIFY(second.repository->entry(secondEntry.id));
        QVERIFY(!second.repository->entry(firstEntry.id));
        QCOMPARE(first.repository->lastSequence(first.deviceId), firstSequence);
        QCOMPARE(second.repository->lastSequence(second.deviceId), secondSequence);

        snapshotSession(true, false);
        QVERIFY(second.repository->entry(firstEntry.id));
        QVERIFY(!second.repository->entry(secondEntry.id));
        QVERIFY(second.repository->entry(privateEntry.id));
        QCOMPARE(second.repository->spaces().size(), 2);

        Entry parent = makeEntry(QStringLiteral("Задача для бэкапа"));
        parent.kind = Entry::Kind::Task;
        QVERIFY(second.repository->createEntry(parent));
        Entry child = makeEntry(QStringLiteral("Подзадача для бэкапа"));
        child.kind = Entry::Kind::Task;
        child.parentId = parent.id;
        QVERIFY(second.repository->createEntry(child));
        QVERIFY(second.repository->setEntryCompleted(parent.id, true));
        snapshotSession(true, true);

        QVector<Space> backups;
        for (const Space &space : second.repository->spaces()) {
            if (space.name.startsWith(QStringLiteral("Бэкап")))
                backups.push_back(space);
        }
        QCOMPARE(backups.size(), 1);
        QCOMPARE(backups.front().name, QStringLiteral("Бэкап"));
        QVERIFY(backups.front().syncScope == Space::SyncScope::LocalOnly);
        const QVector<Entry> copied = second.repository->entries(
            backups.front().id, parent.date, true);
        QCOMPARE(copied.size(), 3);
        Id copiedParent;
        Id copiedChild;
        for (const Entry &entry : copied) {
            if (entry.text == parent.text) {
                copiedParent = entry.id;
                QVERIFY(entry.isCompleted());
            }
            if (entry.text == child.text) {
                copiedChild = entry.id;
                QVERIFY(entry.isCompleted());
            }
        }
        QVERIFY(!copiedParent.isEmpty());
        QVERIFY(!copiedChild.isEmpty());
        const Entry copiedChildRecord = *second.repository->entry(copiedChild);
        QCOMPARE(copiedChildRecord.parentId, copiedParent);
        QVERIFY(copiedParent != parent.id);
        QVERIFY(copiedChild != child.id);

        Entry later = makeEntry(QStringLiteral("Запись перед вторым бэкапом"));
        QVERIFY(second.repository->createEntry(later));
        snapshotSession(true, true);
        backups.clear();
        for (const Space &space : second.repository->spaces()) {
            if (space.name.startsWith(QStringLiteral("Бэкап")))
                backups.push_back(space);
        }
        QCOMPARE(backups.size(), 2);
        QVERIFY(backups.at(0).name != backups.at(1).name);
        for (const Space &backup : backups)
            QVERIFY(backup.syncScope == Space::SyncScope::LocalOnly);
        QVERIFY(second.repository->entry(firstEntry.id));
        QVERIFY(!second.repository->entry(later.id));
        QVERIFY(second.repository->entry(privateEntry.id));

        synchronize(second, first);
        QVERIFY(first.repository->entry(firstEntry.id));
        QVERIFY(!first.repository->entry(secondEntry.id));
        QVERIFY(!first.repository->entry(parent.id));
        QVERIFY(!first.repository->entry(later.id));
        QVERIFY(second.repository->entry(firstEntry.id));
        for (const Space &space : first.repository->spaces())
            QVERIFY(!space.name.startsWith(QStringLiteral("Бэкап")));
        QVERIFY(!first.repository->synchronizationDevice(second.deviceId)->hasPendingChanges);
        QVERIFY(!second.repository->synchronizationDevice(first.deviceId)->hasPendingChanges);
    }

    void identityAndTrustSurviveRepositoryAndNetworkRestart()
    {
        Node first(FirstId);
        Node second(SecondId);
        QVERIFY(first.open());
        QVERIFY(second.open());
        QVERIFY2(first.start(), qPrintable(first.error));
        QVERIFY2(second.start(), qPrintable(second.error));
        pair(first, second);
        const QString fingerprint = first.network->keyFingerprint();
        const QByteArray secondKey = first.repository->trustedDeviceCertificate(second.deviceId);

        first.restart();
        QVERIFY2(first.repository->isOpen(), qPrintable(first.error));
        QVERIFY(first.network->isRunning());
        QCOMPARE(first.repository->deviceId(), FirstId);
        QCOMPARE(first.network->keyFingerprint(), fingerprint);
        QCOMPARE(first.repository->trustedDeviceCertificate(second.deviceId), secondKey);

        Entry entry = makeEntry(QStringLiteral("After restart"));
        QVERIFY(first.repository->createEntry(entry));
        synchronize(first, second);
        QVERIFY(second.repository->entry(entry.id));
    }
};

QTEST_GUILESS_MAIN(LanSyncTest)

#include "tst_lan_sync.moc"
