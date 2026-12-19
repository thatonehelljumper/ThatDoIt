#include "sync/lan/LanSyncNode.h"

#include "core/AttachmentPolicy.h"
#include "core/Validation.h"
#include "platform/DeviceName.h"
#include "storage/SqliteRepository.h"
#include "sync/SyncEngine.h"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QSet>
#include <QSslCipher>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslSocket>
#include <QTcpServer>
#include <QUdpSocket>
#include <QTimer>
#include <QtEndian>
#include <algorithm>

namespace ThatDoIt {
namespace {

constexpr quint32 MaximumFrameBytes = 32 * 1024 * 1024;
constexpr quint32 LanProtocolVersion = SyncStateMessage::CurrentProtocolVersion;
constexpr int MaximumBatchOperations = 100;
constexpr qint64 DiscoveryLifetimeMs = 9000;
constexpr qint64 PairingCodeLifetimeMs = 5 * 60 * 1000;

bool reject(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

bool accept(QString *errorMessage)
{
    if (errorMessage)
        errorMessage->clear();
    return true;
}

QString pairingProof(
    const QString &code, const QByteArray &clientCertificate, const QByteArray &serverCertificate)
{
    QMessageAuthenticationCode mac(QCryptographicHash::Sha256);
    mac.setKey(code.toUtf8());
    mac.addData(QByteArrayLiteral("ThatDoIt certificate pairing v1\n"));
    mac.addData(clientCertificate);
    mac.addData(serverCertificate);
    return QString::fromLatin1(mac.result().toBase64());
}

QSslConfiguration tlsConfiguration()
{
    QSslConfiguration configuration;
    configuration.setProtocol(QSsl::SecureProtocols);
    configuration.setPeerVerifyMode(QSslSocket::VerifyPeer);
    return configuration;
}

Device::Platform devicePlatform()
{
#if defined(Q_OS_WIN)
    return Device::Platform::Windows;
#elif defined(Q_OS_ANDROID)
    return Device::Platform::Android;
#else
    return Device::Platform::Other;
#endif
}

QJsonObject rangesToJson(const OperationRanges &ranges)
{
    QJsonObject result;
    for (auto device = ranges.cbegin(); device != ranges.cend(); ++device) {
        QJsonArray values;
        for (const SequenceRange &range : device.value()) {
            values.append(QJsonObject{
                {QStringLiteral("first"), QString::number(range.first)},
                {QStringLiteral("last"), QString::number(range.last)},
            });
        }
        result.insert(device.key(), values);
    }
    return result;
}

std::optional<OperationRanges> rangesFromJson(const QJsonValue &value)
{
    if (!value.isObject())
        return std::nullopt;
    OperationRanges result;
    const QJsonObject devices = value.toObject();
    for (auto device = devices.constBegin(); device != devices.constEnd(); ++device) {
        if (!isValidId(device.key()) || !device.value().isArray())
            return std::nullopt;
        for (const QJsonValue &item : device.value().toArray()) {
            if (!item.isObject())
                return std::nullopt;
            const QJsonObject object = item.toObject();
            bool firstOk = false;
            bool lastOk = false;
            const quint64 first = object.value(QStringLiteral("first")).toString().toULongLong(&firstOk);
            const quint64 last = object.value(QStringLiteral("last")).toString().toULongLong(&lastOk);
            if (!firstOk || !lastOk || first == 0 || last < first)
                return std::nullopt;
            addMissingRange(result, device.key(), {first, last});
        }
    }
    return result;
}

qint64 frameInteger(const QJsonObject &object, const QString &name)
{
    bool ok = false;
    const qint64 result = object.value(name).toString().toLongLong(&ok);
    return ok ? result : -1;
}

} // namespace

class LanSyncServer final : public QTcpServer
{
public:
    using QTcpServer::QTcpServer;

protected:
    void incomingConnection(qintptr descriptor) override
    {
        auto *socket = new QSslSocket(this);
        if (!socket->setSocketDescriptor(descriptor)) {
            delete socket;
            return;
        }
        addPendingConnection(socket);
    }
};

struct LanSyncNode::Session : public QObject
{
    enum class Mode {
        Unknown,
        PairingServer,
        PairingClient,
        SyncServer,
        SyncClient,
        SnapshotServer,
        SnapshotClient,
    };

    LanSyncNode *node = nullptr;
    QSslSocket *socket = nullptr;
    Mode mode = Mode::Unknown;
    bool closingSuccessfully = false;
    bool completed = false;
    QByteArray input;
    QString pairingCode;
    DiscoveredPeer endpoint;
    Id peerId;
    PairingRequest pairingRequest;
    QByteArray peerKey;
    Device peerDevice;
    bool pairingRequestReceived = false;
    bool pairingResponseSent = false;
    bool helloReceived = false;
    bool sentState = false;
    SyncStateMessage peerState;
    bool hasPeerState = false;
    bool waitingOperationsAck = false;
    bool requestSent = false;
    bool operationsCompleteSent = false;
    bool peerOperationsComplete = false;
    bool blobsStarted = false;
    QSet<QString> incomingBlobs;
    QSet<QString> outgoingBlobs;
    QSet<QString> outgoingBlobWaiting;
    QHash<QString, qint64> outgoingBlobOffsets;
    QHash<QString, QString> outgoingBlobPaths;
    bool blobsCompleteSent = false;
    bool peerBlobsComplete = false;
    QJsonObject diarySnapshot;
    bool diarySnapshotOfferReceived = false;
    QTimer *idleTimer = nullptr;

    [[nodiscard]] bool isPairing() const
    {
        return mode == Mode::PairingServer || mode == Mode::PairingClient;
    }

    [[nodiscard]] bool isSynchronizing() const
    {
        return mode == Mode::SyncServer || mode == Mode::SyncClient || isSnapshot();
    }

    [[nodiscard]] bool isSnapshot() const
    {
        return mode == Mode::SnapshotServer || mode == Mode::SnapshotClient;
    }

    [[nodiscard]] SyncEngine engine() const
    {
        return SyncEngine(node->m_repository, node->m_repository.deviceId(), node->m_repository.sharedSpaceIds());
    }

    void configure()
    {
        socket->setSslConfiguration(tlsConfiguration());
        socket->setLocalCertificate(node->m_identity.certificate());
        socket->setPrivateKey(node->m_identity.privateKey());
        QObject::connect(socket, &QSslSocket::sslErrors, socket, [this](const QList<QSslError> &errors) {
            QList<QSslError> allowedBeforePinning;
            for (const QSslError &error : errors) {
                switch (error.error()) {
                case QSslError::SelfSignedCertificate:
                case QSslError::CertificateUntrusted:
                case QSslError::UnableToGetLocalIssuerCertificate:
                case QSslError::UnableToVerifyFirstCertificate:
                case QSslError::HostNameMismatch:
                    allowedBeforePinning.push_back(error);
                    break;
                default:
                    break;
                }
            }
            if (!allowedBeforePinning.isEmpty())
                socket->ignoreSslErrors(allowedBeforePinning);
        });
        QObject::connect(socket, &QSslSocket::encrypted, socket, [this] { onEncrypted(); });
        QObject::connect(socket, &QIODevice::readyRead, socket, [this] { readFrames(); });
        QObject::connect(socket, &QSslSocket::errorOccurred, socket,
            [this](QAbstractSocket::SocketError) { fail(socket->errorString()); });
        QObject::connect(socket, &QSslSocket::disconnected, socket, [this] {
            if (completed || closingSuccessfully) {
                node->removeSession(this);
            } else {
                fail(QStringLiteral("The synchronization connection was interrupted."));
            }
        });
        idleTimer = new QTimer(this);
        idleTimer->setSingleShot(true);
        QObject::connect(idleTimer, &QTimer::timeout, this, [this] {
            fail(QStringLiteral("The synchronization session timed out. Changes can be synchronized again."));
        });
        idleTimer->start(node->m_config.sessionTimeoutMs);
    }

    void onEncrypted()
    {
        peerKey = socket->peerCertificate().toDer();
        if (peerKey.isEmpty()) {
            fail(QStringLiteral("The TLS peer did not provide a device certificate."));
            return;
        }
        if (mode == Mode::SyncClient && peerKey != node->m_repository.trustedDeviceCertificate(peerId)) {
            fail(QStringLiteral("The TLS certificate does not match the paired device key."));
            return;
        }
        if (mode == Mode::PairingClient && !endpoint.keyFingerprint.isEmpty()
            && DeviceIdentity::fingerprintForCertificate(peerKey) != endpoint.keyFingerprint) {
            fail(QStringLiteral("The discovered certificate does not match the pairing peer."));
            return;
        }
        if (mode != Mode::Unknown)
            sendHello();
    }

    void sendHello()
    {
        QJsonObject hello{
            {QStringLiteral("type"), QStringLiteral("HELLO")},
            {QStringLiteral("protocol_version"), static_cast<qint64>(LanProtocolVersion)},
            {QStringLiteral("device_id"), node->m_repository.deviceId()},
            {QStringLiteral("author_id"), node->m_repository.authorId()},
            {QStringLiteral("device_name"), node->m_localDeviceName},
            {QStringLiteral("platform"), devicePlatform() == Device::Platform::Windows
                    ? QStringLiteral("windows") : devicePlatform() == Device::Platform::Android
                    ? QStringLiteral("android") : QStringLiteral("other")},
            {QStringLiteral("key_fingerprint"), node->m_identity.fingerprint()},
            {QStringLiteral("capabilities"), QJsonArray{
                QStringLiteral("operations"), QStringLiteral("blob_chunks"), QStringLiteral("blob_resume"),
                QStringLiteral("diary_snapshot"), QStringLiteral("shared_pairing_snapshot")}},
        };
        if (mode == Mode::PairingClient) {
            hello.insert(QStringLiteral("mode"), QStringLiteral("pair_request"));
            hello.insert(QStringLiteral("pairing_proof"), pairingProof(
                pairingCode, node->m_identity.certificateDer(), peerKey));
            hello.insert(QStringLiteral("empty_history"), node->m_repository.receivedSequences().isEmpty());
        } else if (isSynchronizing()) {
            hello.insert(QStringLiteral("mode"), isSnapshot()
                ? QStringLiteral("diary_snapshot") : QStringLiteral("sync"));
        }
        sendFrame(hello);
    }

    void sendFrame(QJsonObject message)
    {
        if (!socket || !socket->isEncrypted())
            return;
        message.insert(QStringLiteral("protocol_version"), static_cast<qint64>(LanProtocolVersion));
        const QByteArray payload = QJsonDocument(message).toJson(QJsonDocument::Compact);
        if (payload.size() > MaximumFrameBytes) {
            fail(QStringLiteral("A synchronization message exceeds the frame limit."));
            return;
        }
        const quint32 size = qToBigEndian<quint32>(static_cast<quint32>(payload.size()));
        socket->write(reinterpret_cast<const char *>(&size), sizeof(size));
        socket->write(payload);
    }

    void readFrames()
    {
        if (!socket->isEncrypted())
            return;
        if (mode == Mode::SyncServer || mode == Mode::SyncClient)
            idleTimer->start(node->m_config.sessionTimeoutMs);
        input.append(socket->readAll());
        while (input.size() >= 4) {
            const quint32 size = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(input.constData()));
            if (size == 0 || size > MaximumFrameBytes) {
                fail(QStringLiteral("Invalid synchronization frame length."));
                return;
            }
            if (input.size() < static_cast<qsizetype>(size + sizeof(quint32)))
                return;
            const QByteArray payload = input.mid(4, static_cast<qsizetype>(size));
            input.remove(0, static_cast<qsizetype>(size + sizeof(quint32)));
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
            if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
                fail(QStringLiteral("Invalid synchronization JSON frame."));
                return;
            }
            LanSyncNode *const owner = node;
            handleMessage(document.object());
            if (!owner->m_sessions.contains(this))
                return;
        }
    }

    void handleMessage(const QJsonObject &message)
    {
        const QString type = message.value(QStringLiteral("type")).toString();
        if (message.value(QStringLiteral("protocol_version")).toInt() != static_cast<int>(LanProtocolVersion)) {
            sendError(QStringLiteral("protocol_version"), QStringLiteral("Unsupported protocol version."), false, true);
            return;
        }
        if (type == QStringLiteral("HELLO")) {
            handleHello(message);
        } else if (type == QStringLiteral("PAIRING_RESULT")) {
            handlePairingResult(message);
        } else if (type == QStringLiteral("PAIRING_COMPLETE")) {
            if (mode != Mode::PairingClient || !message.value(QStringLiteral("accepted")).isBool()) {
                sendError(QStringLiteral("pairing_complete"), QStringLiteral("Invalid pairing completion."), false, true);
                return;
            }
            finishPairing(message.value(QStringLiteral("accepted")).toBool(),
                message.value(QStringLiteral("message")).toString(), false);
        } else if (type == QStringLiteral("ERROR")) {
            const QString code = message.value(QStringLiteral("code")).toString();
            if (mode == Mode::PairingServer && pairingResponseSent) {
                QString removalError;
                if (node->m_repository.synchronizationDevice(peerId)
                    && node->m_repository.removeDevice(peerId, &removalError)) {
                    emit node->pairedDevicesChanged();
                }
            }
            if (code == QStringLiteral("blob_unavailable")) {
                incomingBlobs.remove(message.value(QStringLiteral("sha256")).toString());
                maybeCompleteBlobs();
            } else if (code == QStringLiteral("missing_dependencies")) {
                waitingOperationsAck = false;
                requestSent = false;
                driveOperations();
            } else if (code == QStringLiteral("untrusted_device")
                || code == QStringLiteral("device_revoked")) {
                const auto previous = node->m_repository.synchronizationDevice(peerId);
                const QString revokedName = previous ? previous->name : peerDevice.name;
                QString removalError;
                if (previous && node->m_repository.removeDevice(peerId, &removalError)) {
                    emit node->pairedDevicesChanged();
                    emit node->deviceRevoked(peerId, revokedName);
                }
                fail(message.value(QStringLiteral("message")).toString());
            } else {
                fail(message.value(QStringLiteral("message")).toString());
            }
        } else if (!isSynchronizing() || !helloReceived) {
            sendError(QStringLiteral("handshake"), QStringLiteral("Synchronization data arrived before authentication."), false, true);
        } else if (type == QStringLiteral("DIARY_SNAPSHOT")) {
            handleDiarySnapshot(message);
        } else if (type == QStringLiteral("DIARY_SNAPSHOT_RESULT")) {
            handleDiarySnapshotResult(message);
        } else if (isSnapshot()) {
            sendError(QStringLiteral("message_type"), QStringLiteral("Unexpected diary snapshot message."), false, true);
        } else if (type == QStringLiteral("SYNC_STATE")) {
            auto state = SyncCodec::syncStateFromJson(message);
            if (!state || state->deviceId != peerId) {
                sendError(QStringLiteral("sync_state"), QStringLiteral("Invalid synchronization state."), false, true);
                return;
            }
            if (!hasPeerState) {
                peerState = *state;
                hasPeerState = true;
            } else {
                for (auto it = state->receivedSequences.cbegin(); it != state->receivedSequences.cend(); ++it) {
                    peerState.receivedSequences.insert(it.key(),
                        std::max(peerState.receivedSequences.value(it.key(), 0), it.value()));
                }
                peerState.availableSpaces = state->availableSpaces;
            }
            requestSent = false;
            sendRequestOperations();
            driveOperations();
        } else if (type == QStringLiteral("REQUEST_OPERATIONS")) {
            if (!rangesFromJson(message.value(QStringLiteral("ranges")))) {
                sendError(QStringLiteral("request_operations"), QStringLiteral("Invalid requested operation ranges."), false, true);
                return;
            }
            driveOperations();
        } else if (type == QStringLiteral("OPERATIONS_BATCH")) {
            handleOperations(message);
        } else if (type == QStringLiteral("SYNC_ACK")) {
            if (message.value(QStringLiteral("context")).toString() == QStringLiteral("blob"))
                handleBlobAck(message);
            else
                handleOperationsAck(message);
        } else if (type == QStringLiteral("REQUEST_BLOBS")) {
            handleBlobRequests(message);
        } else if (type == QStringLiteral("BLOB_CHUNK")) {
            handleBlobChunk(message);
        } else if (type == QStringLiteral("SYNC_COMPLETE")) {
            const QString phase = message.value(QStringLiteral("phase")).toString();
            if (phase == QStringLiteral("operations")) {
                peerOperationsComplete = true;
                beginBlobs();
            } else if (phase == QStringLiteral("blobs")) {
                peerBlobsComplete = true;
                maybeCompleteBlobs();
            }
        } else {
            sendError(QStringLiteral("message_type"), QStringLiteral("Unknown synchronization message type."), false, true);
        }
    }

    void sendDiarySnapshot()
    {
        if (mode != Mode::SnapshotServer || !helloReceived)
            return;
        const auto snapshot = node->m_repository.diarySnapshot();
        if (!snapshot) {
            sendError(QStringLiteral("diary_snapshot"), QStringLiteral("Cannot read the diary snapshot."), true, true);
            return;
        }
        sendFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("DIARY_SNAPSHOT")},
            {QStringLiteral("snapshot"), *snapshot},
        });
        idleTimer->stop();
    }

    void handleDiarySnapshot(const QJsonObject &message)
    {
        if (mode != Mode::SnapshotClient || diarySnapshotOfferReceived
            || !message.value(QStringLiteral("snapshot")).isObject()) {
            sendError(QStringLiteral("diary_snapshot"), QStringLiteral("Invalid diary snapshot response."), false, true);
            return;
        }
        diarySnapshot = message.value(QStringLiteral("snapshot")).toObject();
        if (diarySnapshot.value(QStringLiteral("space_id")).toString() != SqliteRepository::builtInDiaryId()
            || !diarySnapshot.value(QStringLiteral("entries")).isArray()) {
            sendError(QStringLiteral("diary_snapshot"), QStringLiteral("Invalid diary snapshot contents."), false, true);
            return;
        }
        diarySnapshotOfferReceived = true;
        idleTimer->stop();
        emit node->diarySnapshotOffered(peerId, peerDevice.name, diarySnapshot);
    }

    void finishDiarySnapshot(bool accepted, const QString &errorMessage)
    {
        if (!isSnapshot() || completed)
            return;
        if (mode == Mode::SnapshotClient) {
            idleTimer->start(node->m_config.sessionTimeoutMs);
            sendFrame(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("DIARY_SNAPSHOT_RESULT")},
                {QStringLiteral("accepted"), accepted},
                {QStringLiteral("message"), errorMessage},
            });
        }
        completed = true;
        closingSuccessfully = true;
        emit node->synchronizationFinished(peerId, errorMessage);
        socket->flush();
        socket->disconnectFromHost();
    }

    void handleDiarySnapshotResult(const QJsonObject &message)
    {
        if (mode != Mode::SnapshotServer || !message.value(QStringLiteral("accepted")).isBool()) {
            sendError(QStringLiteral("diary_snapshot_result"), QStringLiteral("Invalid diary snapshot result."), false, true);
            return;
        }
        finishDiarySnapshot(message.value(QStringLiteral("accepted")).toBool(),
            message.value(QStringLiteral("message")).toString());
    }

    void finishPairing(bool accepted, const QString &errorMessage, bool notifyHost = true)
    {
        if (!isPairing() || completed)
            return;
        if (mode == Mode::PairingClient && notifyHost) {
            idleTimer->start(node->m_config.sessionTimeoutMs);
            sendFrame(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("PAIRING_RESULT")},
                {QStringLiteral("accepted"), accepted},
                {QStringLiteral("message"), errorMessage},
            });
            socket->flush();
            return;
        }
        completed = true;
        closingSuccessfully = true;
        if (accepted)
            emit node->pairedDevicesChanged();
        emit node->pairingFinished(peerId, errorMessage);
        socket->flush();
        socket->disconnectFromHost();
    }

    void handlePairingResult(const QJsonObject &message)
    {
        if (mode != Mode::PairingServer || !pairingResponseSent
            || !message.value(QStringLiteral("accepted")).isBool()) {
            sendError(QStringLiteral("pairing_result"), QStringLiteral("Invalid pairing result."), false, true);
            return;
        }
        const bool accepted = message.value(QStringLiteral("accepted")).toBool();
        QString error = message.value(QStringLiteral("message")).toString();
        if (accepted) {
            if (!node->m_repository.trustDevice(peerDevice, peerKey, &error)) {
                sendError(QStringLiteral("pairing_trust"), error, false, true);
                return;
            }
        } else {
            QString removalError;
            if (node->m_repository.synchronizationDevice(peerId)
                && !node->m_repository.removeDevice(peerId, &removalError)) {
                error = removalError;
            }
            emit node->pairedDevicesChanged();
        }
        sendFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("PAIRING_COMPLETE")},
            {QStringLiteral("accepted"), accepted},
            {QStringLiteral("message"), error},
        });
        finishPairing(accepted, error);
    }

    void handleHello(const QJsonObject &hello)
    {
        const QString modeValue = hello.value(QStringLiteral("mode")).toString();
        if (mode == Mode::Unknown) {
            if (modeValue == QStringLiteral("pair_request"))
                mode = Mode::PairingServer;
            else if (modeValue == QStringLiteral("sync"))
                mode = Mode::SyncServer;
            else if (modeValue == QStringLiteral("diary_snapshot"))
                mode = Mode::SnapshotServer;
            else {
                sendError(QStringLiteral("handshake"), QStringLiteral("Unknown session type."), false, true);
                return;
            }
        }
        if (mode == Mode::PairingServer && modeValue == QStringLiteral("pair_request")) {
            if (pairingRequestReceived) {
                sendError(QStringLiteral("pairing"), QStringLiteral("Duplicate pairing request."), false, true);
                return;
            }
            pairingRequest.deviceId = hello.value(QStringLiteral("device_id")).toString();
            pairingRequest.authorId = hello.value(QStringLiteral("author_id")).toString();
            pairingRequest.deviceName = hello.value(QStringLiteral("device_name")).toString().trimmed().left(120);
            pairingRequest.address = socket->peerAddress();
            pairingRequest.requestedAt = QDateTime::currentDateTimeUtc();
            pairingRequest.hasEmptyHistory = hello.value(QStringLiteral("empty_history")).toBool();
            if (!isValidId(pairingRequest.deviceId) || !isValidId(pairingRequest.authorId)
                || pairingRequest.deviceId == node->m_repository.deviceId()
                || pairingRequest.deviceName.isEmpty()
                || DeviceIdentity::fingerprintForCertificate(peerKey) != hello.value(QStringLiteral("key_fingerprint")).toString()) {
                sendError(QStringLiteral("pairing_identity"), QStringLiteral("Invalid pairing identity."), false, true);
                return;
            }
            const QString expectedProof = pairingProof(
                node->m_pairingCode, peerKey, node->m_identity.certificateDer());
            if (node->m_pairingCode.isEmpty() || node->m_pairingCodeExpiresAt < QDateTime::currentDateTimeUtc()
                || hello.value(QStringLiteral("pairing_proof")).toString() != expectedProof) {
                ++node->m_pairingFailures;
                if (node->m_pairingFailures >= 5) {
                    node->m_pairingCode.clear();
                    node->m_pairingCodeExpiresAt = {};
                }
                sendError(QStringLiteral("pairing_code"), QStringLiteral("The pairing code is invalid or expired."), true, true);
                return;
            }
            peerId = pairingRequest.deviceId;
            pairingRequest.keyFingerprint = DeviceIdentity::fingerprintForCertificate(peerKey);
            peerDevice.id = pairingRequest.deviceId;
            peerDevice.ownerId = pairingRequest.authorId;
            peerDevice.name = pairingRequest.deviceName;
            const QString platform = hello.value(QStringLiteral("platform")).toString();
            peerDevice.platform = platform == QStringLiteral("windows") ? Device::Platform::Windows
                : platform == QStringLiteral("android") ? Device::Platform::Android : Device::Platform::Other;
            pairingRequestReceived = true;
            idleTimer->start(PairingCodeLifetimeMs);
            emit node->pairingRequestsChanged();
            return;
        }

        if (mode == Mode::PairingClient && modeValue == QStringLiteral("pair_accept")) {
            const Id serverId = hello.value(QStringLiteral("device_id")).toString();
            const Id serverAuthor = hello.value(QStringLiteral("author_id")).toString();
            const QString expectedProof = pairingProof(
                pairingCode, node->m_identity.certificateDer(), peerKey);
            if (serverId != peerId || !isValidId(serverAuthor)
                || hello.value(QStringLiteral("pairing_proof")).toString() != expectedProof
                || DeviceIdentity::fingerprintForCertificate(peerKey) != hello.value(QStringLiteral("key_fingerprint")).toString()
                || !hello.value(QStringLiteral("snapshot")).isObject()) {
                fail(QStringLiteral("The pairing response has an invalid identity, proof or shared snapshot."));
                return;
            }
            peerDevice = {};
            peerDevice.id = serverId;
            peerDevice.ownerId = serverAuthor;
            peerDevice.name = hello.value(QStringLiteral("device_name")).toString().trimmed().left(120);
            const QString platform = hello.value(QStringLiteral("platform")).toString();
            peerDevice.platform = platform == QStringLiteral("windows") ? Device::Platform::Windows
                : platform == QStringLiteral("android") ? Device::Platform::Android : Device::Platform::Other;
            diarySnapshot = hello.value(QStringLiteral("snapshot")).toObject();
            if (!diarySnapshot.value(QStringLiteral("spaces")).isArray()
                || !diarySnapshot.value(QStringLiteral("source_state")).isObject()) {
                fail(QStringLiteral("The pairing response contains an invalid shared snapshot."));
                return;
            }
            diarySnapshotOfferReceived = true;
            helloReceived = true;
            idleTimer->start(PairingCodeLifetimeMs);
            if (node->m_repository.hasSharedDataForPairing()) {
                emit node->diarySnapshotOffered(peerId, peerDevice.name, diarySnapshot);
                return;
            }
            QString error;
            if (!node->m_repository.applyPairingSnapshot(diarySnapshot, peerDevice, peerKey, false, &error)) {
                sendError(QStringLiteral("pairing_snapshot"), error, false, true);
                return;
            }
            finishPairing(true, QString());
            return;
        }

        if (!isSynchronizing() || helloReceived
            || (isSnapshot() ? modeValue != QStringLiteral("diary_snapshot")
                             : modeValue != QStringLiteral("sync"))) {
            return;
        }
        const Id helloId = hello.value(QStringLiteral("device_id")).toString();
        const QByteArray expectedKey = node->m_repository.trustedDeviceCertificate(helloId);
        if ((!peerId.isEmpty() && helloId != peerId)
            || hello.value(QStringLiteral("author_id")).toString() != node->m_repository.authorId()
            || expectedKey.isEmpty() || expectedKey != peerKey
            || DeviceIdentity::fingerprintForCertificate(expectedKey) != hello.value(QStringLiteral("key_fingerprint")).toString()) {
            sendError(QStringLiteral("untrusted_device"),
                QStringLiteral("The device is not a trusted member of this user profile."), false, true);
            return;
        }
        Device presence;
        presence.id = helloId;
        presence.ownerId = node->m_repository.authorId();
        presence.name = hello.value(QStringLiteral("device_name")).toString().trimmed().left(120);
        const QString peerPlatform = hello.value(QStringLiteral("platform")).toString();
        presence.platform = peerPlatform == QStringLiteral("windows") ? Device::Platform::Windows
            : peerPlatform == QStringLiteral("android") ? Device::Platform::Android : Device::Platform::Other;
        QString presenceError;
        if (!node->m_repository.updateSynchronizationDevicePresence(presence, &presenceError)) {
            sendError(QStringLiteral("device_state"), presenceError, true, true);
            return;
        }
        peerId = helloId;
        peerKey = expectedKey;
        peerDevice = presence;
        helloReceived = true;
        emit node->pairedDevicesChanged();
        emit node->synchronizationStarted(peerId);
        if (mode == Mode::SyncServer || mode == Mode::SnapshotServer)
            sendHello();
        if (mode == Mode::SnapshotServer)
            sendDiarySnapshot();
        else if (!isSnapshot())
            sendState();
    }

    void sendState()
    {
        if (!isSynchronizing())
            return;
        QJsonObject state = SyncCodec::toJson(engine().state());
        state.insert(QStringLiteral("type"), QStringLiteral("SYNC_STATE"));
        sentState = true;
        sendFrame(state);
    }

    void sendRequestOperations()
    {
        if (!hasPeerState || requestSent || operationsCompleteSent)
            return;
        const OperationRanges missing = engine().requestFor(peerState);
        if (missing.isEmpty())
            return;
        sendFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("REQUEST_OPERATIONS")},
            {QStringLiteral("ranges"), rangesToJson(missing)},
        });
        requestSent = true;
    }

    void driveOperations()
    {
        if (!isSynchronizing() || !helloReceived || !hasPeerState || operationsCompleteSent)
            return;
        if (waitingOperationsAck)
            return;
        const Operation::CausalState local = node->m_repository.receivedSequences();
        const OperationRanges offer = missingRanges(peerState.receivedSequences, local);
        if (!offer.isEmpty()) {
            const OperationBatch batch = engine().operationsBatchFor(peerState, MaximumBatchOperations);
            if (!batch.operations.isEmpty() || !batch.excludedRanges.isEmpty()) {
                QJsonArray operations;
                for (const Operation &operation : batch.operations)
                    operations.append(SyncCodec::toJson(operation));
                sendFrame(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("OPERATIONS_BATCH")},
                    {QStringLiteral("operations"), operations},
                    {QStringLiteral("excluded_ranges"), rangesToJson(batch.excludedRanges)},
                });
                waitingOperationsAck = true;
                requestSent = false;
                return;
            }
            sendError(QStringLiteral("missing_history"),
                QStringLiteral("The peer advertised history that cannot be offered."), true, true);
            return;
        }
        if (!missingRanges(local, peerState.receivedSequences).isEmpty()) {
            sendRequestOperations();
            return;
        }
        operationsCompleteSent = true;
        sendFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("SYNC_COMPLETE")},
            {QStringLiteral("phase"), QStringLiteral("operations")},
        });
        if (peerOperationsComplete)
            beginBlobs();
    }

    bool operationAllowed(const Operation &operation)
    {
        return operation.authorId == node->m_repository.authorId()
            && peerState.availableSpaces.contains(operation.spaceId);
    }

    void handleOperations(const QJsonObject &message)
    {
        const auto excluded = rangesFromJson(message.value(QStringLiteral("excluded_ranges")));
        const QJsonValue values = message.value(QStringLiteral("operations"));
        if (!excluded || !values.isArray() || values.toArray().size() > MaximumBatchOperations) {
            sendError(QStringLiteral("operations_batch"), QStringLiteral("Invalid operation batch."), false, true);
            return;
        }
        QVector<Operation> operations;
        QString error;
        for (const QJsonValue &value : values.toArray()) {
            if (!value.isObject()) {
                sendError(QStringLiteral("operations_batch"), QStringLiteral("Invalid operation value."), false, true);
                return;
            }
            const auto operation = SyncCodec::operationFromJson(value.toObject(), &error);
            if (!operation || !operationAllowed(*operation)) {
                sendError(QStringLiteral("operation_access"),
                    error.isEmpty() ? QStringLiteral("An operation is outside the shared user spaces.") : error,
                    false, true);
                return;
            }
            operations.push_back(*operation);
        }
        const ApplyBatchResult result = engine().applyBatch(operations, *excluded);
        if (!result.acknowledged) {
            if (!result.missingOperations.isEmpty()) {
                sendFrame(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("ERROR")},
                    {QStringLiteral("code"), QStringLiteral("missing_dependencies")},
                    {QStringLiteral("message"), result.errorMessage},
                    {QStringLiteral("retryable"), true},
                    {QStringLiteral("fatal"), false},
                    {QStringLiteral("ranges"), rangesToJson(result.missingOperations)},
                });
                requestSent = false;
            } else {
                sendError(QStringLiteral("operations_apply"), result.errorMessage, true, true);
            }
            return;
        }
        QJsonObject acknowledgement = SyncCodec::toJson(result.acknowledgement);
        acknowledgement.insert(QStringLiteral("type"), QStringLiteral("SYNC_ACK"));
        acknowledgement.insert(QStringLiteral("context"), QStringLiteral("operations"));
        sendFrame(acknowledgement);
        if (!result.missingOperations.isEmpty()) {
            sendFrame(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("ERROR")},
                {QStringLiteral("code"), QStringLiteral("missing_dependencies")},
                {QStringLiteral("message"), result.errorMessage},
                {QStringLiteral("retryable"), true},
                {QStringLiteral("fatal"), false},
                {QStringLiteral("ranges"), rangesToJson(result.missingOperations)},
            });
        }
        requestSent = false;
        driveOperations();
    }

    void handleOperationsAck(const QJsonObject &message)
    {
        const auto acknowledgement = SyncCodec::syncAckFromJson(message);
        if (!acknowledgement || acknowledgement->deviceId != peerId) {
            sendError(QStringLiteral("sync_ack"), QStringLiteral("Invalid synchronization acknowledgement."), false, true);
            return;
        }
        for (auto it = acknowledgement->receivedSequences.cbegin(); it != acknowledgement->receivedSequences.cend(); ++it) {
            peerState.receivedSequences.insert(it.key(),
                std::max(peerState.receivedSequences.value(it.key(), 0), it.value()));
        }
        waitingOperationsAck = false;
        requestSent = false;
        driveOperations();
    }

    void beginBlobs()
    {
        if (blobsStarted || !operationsCompleteSent || !peerOperationsComplete)
            return;
        blobsStarted = true;
        requestMissingBlobs();
    }

    void requestMissingBlobs()
    {
        QJsonArray requests;
        const QVector<QString> missing = node->m_repository.missingBlobHashes();
        for (const QString &sha256 : missing) {
            if (incomingBlobs.contains(sha256))
                continue;
            const qint64 size = node->m_repository.sharedAttachmentSize(sha256);
            if (size <= 0)
                continue;
            incomingBlobs.insert(sha256);
            requests.append(QJsonObject{
                {QStringLiteral("sha256"), sha256},
                {QStringLiteral("size"), QString::number(size)},
                {QStringLiteral("offset"), QString::number(node->m_repository.incomingAttachmentBlobSize(sha256))},
            });
        }
        if (!requests.isEmpty()) {
            blobsCompleteSent = false;
            sendFrame(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("REQUEST_BLOBS")},
                {QStringLiteral("blobs"), requests},
            });
        }
        maybeCompleteBlobs();
    }

    void handleBlobRequests(const QJsonObject &message)
    {
        if (!blobsStarted || !message.value(QStringLiteral("blobs")).isArray()) {
            sendError(QStringLiteral("request_blobs"), QStringLiteral("Invalid blob request."), false, true);
            return;
        }
        for (const QJsonValue &value : message.value(QStringLiteral("blobs")).toArray()) {
            if (!value.isObject()) {
                sendError(QStringLiteral("request_blobs"), QStringLiteral("Invalid blob descriptor."), false, true);
                return;
            }
            const QJsonObject request = value.toObject();
            const QString sha256 = request.value(QStringLiteral("sha256")).toString();
            const qint64 size = frameInteger(request, QStringLiteral("size"));
            qint64 offset = frameInteger(request, QStringLiteral("offset"));
            if (!AttachmentPolicy::isValidSha256(sha256) || size <= 0 || offset < 0
                || size != node->m_repository.sharedAttachmentSize(sha256)) {
                sendError(QStringLiteral("blob_access"), QStringLiteral("The blob is not shared."), false, false, sha256);
                continue;
            }
            const QString path = node->m_repository.attachmentBlobPath(sha256);
            if (path.isEmpty()) {
                sendError(QStringLiteral("blob_unavailable"), QStringLiteral("The blob is not available on this node."),
                    true, false, sha256);
                continue;
            }
            if (offset > size)
                offset = 0;
            outgoingBlobs.insert(sha256);
            outgoingBlobOffsets.insert(sha256, offset);
            outgoingBlobPaths.insert(sha256, path);
            outgoingBlobWaiting.remove(sha256);
            blobsCompleteSent = false;
            LanSyncNode *const owner = node;
            sendNextBlobChunk(sha256);
            if (!owner->m_sessions.contains(this))
                return;
        }
    }

    void sendNextBlobChunk(const QString &sha256)
    {
        if (!outgoingBlobs.contains(sha256) || outgoingBlobWaiting.contains(sha256))
            return;
        const qint64 offset = outgoingBlobOffsets.value(sha256);
        QFile file(outgoingBlobPaths.value(sha256));
        if (!file.open(QIODevice::ReadOnly) || !file.seek(offset)) {
            sendError(QStringLiteral("blob_read"), QStringLiteral("Cannot read a shared attachment."), true, true);
            return;
        }
        const QByteArray data = file.read(node->m_config.blobChunkBytes);
        const qint64 size = file.size();
        if (file.error() != QFileDevice::NoError || size != node->m_repository.sharedAttachmentSize(sha256)
            || offset + data.size() > size) {
            sendError(QStringLiteral("blob_read"), QStringLiteral("A shared attachment changed during transfer."), true, true);
            return;
        }
        sendFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("BLOB_CHUNK")},
            {QStringLiteral("sha256"), sha256},
            {QStringLiteral("size"), QString::number(size)},
            {QStringLiteral("offset"), QString::number(offset)},
            {QStringLiteral("data"), QString::fromLatin1(data.toBase64())},
            {QStringLiteral("complete"), offset + data.size() == size},
        });
        outgoingBlobWaiting.insert(sha256);
    }

    void handleBlobChunk(const QJsonObject &message)
    {
        const QString sha256 = message.value(QStringLiteral("sha256")).toString();
        const qint64 size = frameInteger(message, QStringLiteral("size"));
        const qint64 offset = frameInteger(message, QStringLiteral("offset"));
        const QByteArray data = QByteArray::fromBase64(message.value(QStringLiteral("data")).toString().toLatin1());
        if (!incomingBlobs.contains(sha256) || size != node->m_repository.sharedAttachmentSize(sha256)
            || data.size() > node->m_config.blobChunkBytes || offset < 0) {
            sendError(QStringLiteral("blob_chunk"), QStringLiteral("Unexpected or invalid blob chunk."), false, true);
            return;
        }
        const qint64 savedOffset = node->m_repository.incomingAttachmentBlobSize(sha256);
        if (savedOffset != offset) {
            sendFrame(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("SYNC_ACK")},
                {QStringLiteral("context"), QStringLiteral("blob")},
                {QStringLiteral("device_id"), node->m_repository.deviceId()},
                {QStringLiteral("sha256"), sha256},
                {QStringLiteral("offset"), QString::number(savedOffset)},
                {QStringLiteral("complete"), false},
            });
            return;
        }
        QString error;
        if (!node->m_repository.receiveAttachmentBlobChunk(sha256, size, offset, data, &error)) {
            sendError(QStringLiteral("blob_verification"), error, true, true, sha256);
            return;
        }
        const qint64 nextOffset = offset + data.size();
        const bool complete = nextOffset == size;
        if (complete)
            incomingBlobs.remove(sha256);
        emit node->blobTransferProgress(sha256, nextOffset, size);
        sendFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("SYNC_ACK")},
            {QStringLiteral("context"), QStringLiteral("blob")},
            {QStringLiteral("device_id"), node->m_repository.deviceId()},
            {QStringLiteral("sha256"), sha256},
            {QStringLiteral("offset"), QString::number(nextOffset)},
            {QStringLiteral("complete"), complete},
        });
        maybeCompleteBlobs();
    }

    void handleBlobAck(const QJsonObject &message)
    {
        const QString sha256 = message.value(QStringLiteral("sha256")).toString();
        const qint64 offset = frameInteger(message, QStringLiteral("offset"));
        if (!outgoingBlobs.contains(sha256) || offset < 0
            || message.value(QStringLiteral("device_id")).toString() != peerId) {
            sendError(QStringLiteral("blob_ack"), QStringLiteral("Unexpected blob acknowledgement."), false, true);
            return;
        }
        outgoingBlobOffsets.insert(sha256, offset);
        outgoingBlobWaiting.remove(sha256);
        if (message.value(QStringLiteral("complete")).toBool()) {
            outgoingBlobs.remove(sha256);
            outgoingBlobPaths.remove(sha256);
            outgoingBlobOffsets.remove(sha256);
            maybeCompleteBlobs();
        } else {
            sendNextBlobChunk(sha256);
        }
    }

    void maybeCompleteBlobs()
    {
        if (!blobsStarted || !incomingBlobs.isEmpty() || !outgoingBlobs.isEmpty()
            || !outgoingBlobWaiting.isEmpty()) {
            return;
        }
        if (!blobsCompleteSent) {
            blobsCompleteSent = true;
            sendFrame(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("SYNC_COMPLETE")},
                {QStringLiteral("phase"), QStringLiteral("blobs")},
            });
        }
        if (peerBlobsComplete && blobsCompleteSent && !completed) {
            QString error;
            node->m_repository.markDeviceSynchronized(peerId, peerState.receivedSequences, &error);
            completed = true;
            closingSuccessfully = true;
            emit node->synchronizationFinished(peerId, error);
            socket->flush();
            socket->disconnectFromHost();
        }
    }

    void sendError(const QString &code, const QString &message, bool retryable, bool fatal,
        const QString &sha256 = {})
    {
        QJsonObject error{
            {QStringLiteral("type"), QStringLiteral("ERROR")},
            {QStringLiteral("code"), code},
            {QStringLiteral("message"), message},
            {QStringLiteral("retryable"), retryable},
            {QStringLiteral("fatal"), fatal},
        };
        if (!sha256.isEmpty())
            error.insert(QStringLiteral("sha256"), sha256);
        sendFrame(error);
        if (fatal) {
            socket->flush();
            fail(message);
        }
    }

    void fail(const QString &message)
    {
        if (completed)
            return;
        completed = true;
        if (isPairing())
            emit node->pairingFinished(peerId, message);
        else if (isSynchronizing())
            emit node->synchronizationFinished(peerId, message);
        node->removeSession(this);
    }
};

LanSyncNode::LanSyncNode(SqliteRepository &repository, QObject *parent)
    : QObject(parent)
    , m_repository(repository)
    , m_localDeviceName(defaultDeviceName())
    , m_announcementId(createId())
{
}

LanSyncNode::~LanSyncNode()
{
    stop();
}

bool LanSyncNode::start(const LanSyncConfig &config, QString *errorMessage)
{
    if (m_running)
        return accept(errorMessage);
    if (!m_repository.isOpen())
        return reject(errorMessage, QStringLiteral("Open the repository before starting LAN synchronization."));
    if (!QSslSocket::supportsSsl())
        return reject(errorMessage, QStringLiteral("Qt SSL backend is unavailable."));
    if (config.blobChunkBytes <= 0 || config.blobChunkBytes > 48 * 1024)
        return reject(errorMessage, QStringLiteral("Blob chunk size must be between 1 byte and 48 KiB."));
    if (config.sessionTimeoutMs <= 0)
        return reject(errorMessage, QStringLiteral("The synchronization session timeout must be positive."));
    if (!m_identity.open(QFileInfo(m_repository.databasePath()).absolutePath(), m_repository.deviceId(), errorMessage))
        return false;

    m_config = config;
    auto *server = new LanSyncServer(this);
    if (!server->listen(QHostAddress::AnyIPv4, config.listenPort)) {
        const QString error = server->errorString();
        delete server;
        return reject(errorMessage, QStringLiteral("Cannot listen for LAN synchronization: %1").arg(error));
    }
    m_server = server;
    connect(m_server, &QTcpServer::newConnection, this, [this] {
        while (QSslSocket *socket = qobject_cast<QSslSocket *>(m_server->nextPendingConnection()))
            acceptSocket(socket);
    });

    if (config.discoveryEnabled) {
        m_discoverySocket = new QUdpSocket(this);
        if (!m_discoverySocket->bind(QHostAddress::AnyIPv4, config.discoveryPort,
                QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
            const QString error = m_discoverySocket->errorString();
            stop();
            return reject(errorMessage, QStringLiteral("Cannot bind LAN discovery: %1").arg(error));
        }
        connect(m_discoverySocket, &QUdpSocket::readyRead, this, &LanSyncNode::readDiscovery);
        m_announceTimer = new QTimer(this);
        m_announceTimer->setInterval(2500);
        connect(m_announceTimer, &QTimer::timeout, this, &LanSyncNode::announceNow);
        m_announceTimer->start();
        m_expirationTimer = new QTimer(this);
        m_expirationTimer->setInterval(1000);
        connect(m_expirationTimer, &QTimer::timeout, this, &LanSyncNode::expireDiscovery);
        m_expirationTimer->start();
    }
    m_running = true;
    announceNow();
    return accept(errorMessage);
}

void LanSyncNode::stop()
{
    m_running = false;
    const QList<Session *> sessions = m_sessions;
    for (Session *session : sessions) {
        session->completed = true;
        session->socket->disconnect();
        session->socket->abort();
        removeSession(session);
    }
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    if (m_discoverySocket) {
        m_discoverySocket->close();
        m_discoverySocket->deleteLater();
        m_discoverySocket = nullptr;
    }
    if (m_announceTimer) {
        m_announceTimer->stop();
        m_announceTimer->deleteLater();
        m_announceTimer = nullptr;
    }
    if (m_expirationTimer) {
        m_expirationTimer->stop();
        m_expirationTimer->deleteLater();
        m_expirationTimer = nullptr;
    }
    m_pairingCode.clear();
    if (!m_discoveredPeers.isEmpty()) {
        m_discoveredPeers.clear();
        emit discoveredPeersChanged();
    }
}

bool LanSyncNode::isRunning() const
{
    return m_running && m_server && m_server->isListening();
}

bool LanSyncNode::hasActiveSession(const Id &deviceId) const
{
    for (const Session *session : m_sessions) {
        if (session->isSynchronizing() && !session->completed && session->peerId == deviceId)
            return true;
    }
    return false;
}

quint16 LanSyncNode::listeningPort() const
{
    return m_server ? m_server->serverPort() : 0;
}

QString LanSyncNode::keyFingerprint() const
{
    return m_identity.fingerprint();
}

void LanSyncNode::setLocalDeviceName(const QString &name)
{
    const QString cleaned = name.trimmed().left(120);
    m_localDeviceName = cleaned.isEmpty() ? defaultDeviceName() : cleaned;
    announceNow();
}

QVector<DiscoveredPeer> LanSyncNode::discoveredPeers() const
{
    QVector<DiscoveredPeer> result;
    result.reserve(m_discoveredPeers.size());
    for (const DiscoveredPeer &peer : m_discoveredPeers)
        result.push_back(peer);
    std::sort(result.begin(), result.end(), [](const DiscoveredPeer &left, const DiscoveredPeer &right) {
        return left.deviceId < right.deviceId;
    });
    return result;
}

void LanSyncNode::announceNow()
{
    if (!m_discoverySocket || !m_server)
        return;
    ++m_announcementSequence;
    const QByteArray announcement = QJsonDocument(QJsonObject{
        {QStringLiteral("service"), QStringLiteral("thatdoit-lan")},
        {QStringLiteral("protocol_version"), static_cast<qint64>(LanProtocolVersion)},
        {QStringLiteral("device_id"), m_repository.deviceId()},
        {QStringLiteral("device_name"), m_localDeviceName},
        {QStringLiteral("port"), m_server->serverPort()},
        {QStringLiteral("key_fingerprint"), m_identity.fingerprint()},
        {QStringLiteral("pairing_available"), !m_pairingCode.isEmpty()},
        {QStringLiteral("announcement_id"), m_announcementId},
        {QStringLiteral("announcement_sequence"), QString::number(m_announcementSequence)},
    }).toJson(QJsonDocument::Compact);
    m_discoverySocket->writeDatagram(announcement, QHostAddress::Broadcast, m_config.discoveryPort);
    m_discoverySocket->writeDatagram(announcement, QHostAddress::LocalHost, m_config.discoveryPort);
}

void LanSyncNode::readDiscovery()
{
    while (m_discoverySocket->hasPendingDatagrams()) {
        QByteArray data;
        data.resize(static_cast<int>(m_discoverySocket->pendingDatagramSize()));
        QHostAddress address;
        quint16 sourcePort = 0;
        m_discoverySocket->readDatagram(data.data(), data.size(), &address, &sourcePort);
        Q_UNUSED(sourcePort);
        if (data.size() > 4096)
            continue;
        const QJsonDocument document = QJsonDocument::fromJson(data);
        const QJsonObject object = document.object();
        const Id deviceId = object.value(QStringLiteral("device_id")).toString();
        const int port = object.value(QStringLiteral("port")).toInt();
        const QString fingerprint = object.value(QStringLiteral("key_fingerprint")).toString();
        if (object.value(QStringLiteral("service")).toString() != QStringLiteral("thatdoit-lan")
            || object.value(QStringLiteral("protocol_version")).toInt() != static_cast<int>(LanProtocolVersion)
            || !isValidId(deviceId) || deviceId == m_repository.deviceId()
            || port <= 0 || port > 65535 || fingerprint.size() != 64) {
            continue;
        }
        const QString announcementId = object.value(QStringLiteral("announcement_id")).toString();
        const QString sequenceText = object.value(QStringLiteral("announcement_sequence")).toString();
        bool sequenceOk = false;
        const quint64 announcementSequence = sequenceText.toULongLong(&sequenceOk);
        if ((!announcementId.isEmpty() && (!isValidId(announcementId) || !sequenceOk || announcementSequence == 0))
            || (announcementId.isEmpty() && !sequenceText.isEmpty())) {
            continue;
        }
        DiscoveredPeer peer;
        peer.deviceId = deviceId;
        peer.deviceName = object.value(QStringLiteral("device_name")).toString().trimmed().left(120);
        peer.address = address;
        peer.port = static_cast<quint16>(port);
        peer.keyFingerprint = fingerprint;
        peer.lastSeenAt = QDateTime::currentDateTimeUtc();
        peer.pairingAvailable = object.value(QStringLiteral("pairing_available")).toBool();
        peer.announcementId = announcementId;
        peer.announcementSequence = announcementSequence;
        const auto previous = m_discoveredPeers.constFind(deviceId);
        const bool isNew = previous == m_discoveredPeers.cend();
        if (!isNew && !announcementId.isEmpty() && previous->announcementId == announcementId
            && announcementSequence <= previous->announcementSequence) {
            continue;
        }
        const bool changed = isNew || previous->pairingAvailable != peer.pairingAvailable
            || previous->deviceName != peer.deviceName
            || previous->address != peer.address || previous->port != peer.port
            || previous->keyFingerprint != peer.keyFingerprint;
        m_discoveredPeers.insert(deviceId, peer);
        if (changed)
            emit discoveredPeersChanged();
    }
}

void LanSyncNode::expireDiscovery()
{
    bool changed = false;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (auto it = m_discoveredPeers.begin(); it != m_discoveredPeers.end();) {
        if (it->lastSeenAt.msecsTo(now) > DiscoveryLifetimeMs) {
            it = m_discoveredPeers.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed)
        emit discoveredPeersChanged();
    if (!m_pairingCode.isEmpty() && m_pairingCodeExpiresAt < now) {
        m_pairingCode.clear();
        m_pairingCodeExpiresAt = {};
        emit pairingRequestsChanged();
    }
}

QString LanSyncNode::beginPairing(QString *errorMessage)
{
    if (!isRunning())
        return reject(errorMessage, QStringLiteral("Start LAN synchronization before pairing.")), QString();
    m_pairingCode = QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(100000000), 8, 10, QLatin1Char('0'));
    m_pairingCodeExpiresAt = QDateTime::currentDateTimeUtc().addMSecs(PairingCodeLifetimeMs);
    m_pairingFailures = 0;
    announceNow();
    accept(errorMessage);
    return m_pairingCode;
}

void LanSyncNode::cancelPairing()
{
    m_pairingCode.clear();
    m_pairingCodeExpiresAt = {};
    const QList<Session *> sessions = m_sessions;
    for (Session *session : sessions) {
        if (session->mode == Session::Mode::PairingServer)
            session->sendError(QStringLiteral("pairing_cancelled"), QStringLiteral("Pairing was cancelled."), true, true);
    }
    announceNow();
    emit pairingRequestsChanged();
}

QVector<PairingRequest> LanSyncNode::pendingPairingRequests() const
{
    QVector<PairingRequest> result;
    for (const Session *session : m_sessions) {
        if (session->mode == Session::Mode::PairingServer && session->pairingRequestReceived
            && !session->pairingResponseSent)
            result.push_back(session->pairingRequest);
    }
    return result;
}

bool LanSyncNode::requestPairing(const DiscoveredPeer &peer, const QString &code, QString *errorMessage)
{
    if (!isRunning() || !isValidId(peer.deviceId) || peer.deviceId == m_repository.deviceId()
        || peer.port == 0 || code.size() != 8
        || !std::all_of(code.cbegin(), code.cend(), [](QChar character) { return character.isDigit(); })) {
        return reject(errorMessage, QStringLiteral("Pairing requires a discovered peer and an eight-digit code."));
    }
    auto *session = new Session;
    session->setParent(this);
    session->node = this;
    session->mode = Session::Mode::PairingClient;
    session->endpoint = peer;
    session->peerId = peer.deviceId;
    session->pairingCode = code;
    session->socket = new QSslSocket(session);
    session->configure();
    session->idleTimer->start(PairingCodeLifetimeMs);
    m_sessions.push_back(session);
    session->socket->connectToHostEncrypted(peer.address.toString(), peer.port);
    return accept(errorMessage);
}

bool LanSyncNode::confirmPairing(const Id &deviceId, bool accepted, QString *errorMessage)
{
    for (Session *session : std::as_const(m_sessions)) {
        if (session->mode != Session::Mode::PairingServer || !session->pairingRequestReceived
            || session->pairingResponseSent || session->peerId != deviceId) {
            continue;
        }
        if (!accepted) {
            session->sendError(QStringLiteral("pairing_rejected"), QStringLiteral("Pairing was rejected."), true, true);
            emit pairingRequestsChanged();
            return accept(errorMessage);
        }
        const auto snapshot = m_repository.sharedSnapshot();
        if (!snapshot)
            return reject(errorMessage, QStringLiteral("Cannot read the shared state for pairing."));
        session->peerDevice.ownerId = m_repository.authorId();
        QJsonObject response{
            {QStringLiteral("type"), QStringLiteral("HELLO")},
            {QStringLiteral("mode"), QStringLiteral("pair_accept")},
            {QStringLiteral("device_id"), m_repository.deviceId()},
            {QStringLiteral("author_id"), m_repository.authorId()},
            {QStringLiteral("device_name"), m_localDeviceName},
            {QStringLiteral("platform"), devicePlatform() == Device::Platform::Windows
                    ? QStringLiteral("windows") : devicePlatform() == Device::Platform::Android
                    ? QStringLiteral("android") : QStringLiteral("other")},
            {QStringLiteral("key_fingerprint"), m_identity.fingerprint()},
            {QStringLiteral("pairing_proof"), pairingProof(
                m_pairingCode, session->peerKey, m_identity.certificateDer())},
            {QStringLiteral("snapshot"), *snapshot},
        };
        session->pairingResponseSent = true;
        session->idleTimer->start(m_config.sessionTimeoutMs);
        session->sendFrame(response);
        session->socket->flush();
        emit pairingRequestsChanged();
        m_pairingCode.clear();
        m_pairingCodeExpiresAt = {};
        m_pairingFailures = 0;
        announceNow();
        return accept(errorMessage);
    }
    return reject(errorMessage, QStringLiteral("The pairing request is no longer available."));
}

bool LanSyncNode::synchronizeWith(const DiscoveredPeer &peer, QString *errorMessage)
{
    return startSyncSession(peer, false, errorMessage);
}

bool LanSyncNode::requestDiarySnapshot(const DiscoveredPeer &peer, QString *errorMessage)
{
    return startSyncSession(peer, true, errorMessage);
}

bool LanSyncNode::startSyncSession(
    const DiscoveredPeer &peer, bool diarySnapshot, QString *errorMessage)
{
    if (!isRunning())
        return reject(errorMessage, QStringLiteral("Start LAN synchronization first."));
    const auto trusted = m_repository.synchronizationDevice(peer.deviceId);
    const QByteArray peerKey = m_repository.trustedDeviceCertificate(peer.deviceId);
    if (!trusted || trusted->revoked || trusted->ownerId != m_repository.authorId() || peerKey.isEmpty())
        return reject(errorMessage, QStringLiteral("The device is not paired or its access was revoked."));
    if (!peer.keyFingerprint.isEmpty() && DeviceIdentity::fingerprintForCertificate(peerKey) != peer.keyFingerprint)
        return reject(errorMessage, QStringLiteral("The discovered device key does not match the paired key."));
    for (const Session *session : m_sessions) {
        if ((session->isSynchronizing() || session->isPairing()) && !session->completed
            && session->peerId == peer.deviceId)
            return reject(errorMessage, QStringLiteral("A synchronization or pairing session with this device is already active."));
    }

    auto *session = new Session;
    session->setParent(this);
    session->node = this;
    session->mode = diarySnapshot ? Session::Mode::SnapshotClient : Session::Mode::SyncClient;
    session->endpoint = peer;
    session->peerId = peer.deviceId;
    session->peerKey = peerKey;
    session->peerDevice = *trusted;
    session->socket = new QSslSocket(session);
    session->configure();
    m_sessions.push_back(session);
    session->socket->connectToHostEncrypted(peer.address.toString(), peer.port);
    return accept(errorMessage);
}

bool LanSyncNode::completeDiarySnapshot(
    const Id &deviceId, bool accepted, bool createBackup, QString *errorMessage)
{
    for (Session *session : std::as_const(m_sessions)) {
        const bool pairing = session->mode == Session::Mode::PairingClient;
        if ((!pairing && session->mode != Session::Mode::SnapshotClient) || session->peerId != deviceId
            || !session->diarySnapshotOfferReceived || session->completed) {
            continue;
        }
        if (accepted) {
            const bool applied = pairing
                ? m_repository.applyPairingSnapshot(
                    session->diarySnapshot, session->peerDevice, session->peerKey, createBackup, errorMessage)
                : m_repository.applyDiarySnapshot(session->diarySnapshot, createBackup, errorMessage);
            if (!applied)
                return false;
        }
        if (pairing)
            session->finishPairing(accepted, QString());
        else
            session->finishDiarySnapshot(accepted, QString());
        return accept(errorMessage);
    }
    return reject(errorMessage, QStringLiteral("The snapshot is no longer available."));
}

bool LanSyncNode::renameDevice(const Id &deviceId, const QString &name, QString *errorMessage)
{
    if (!m_repository.renameSynchronizationDevice(deviceId, name, errorMessage))
        return false;
    emit pairedDevicesChanged();
    return accept(errorMessage);
}

bool LanSyncNode::removeDevice(const Id &deviceId, QString *errorMessage)
{
    if (!m_repository.removeDevice(deviceId, errorMessage))
        return false;
    const QList<Session *> sessions = m_sessions;
    for (Session *session : sessions) {
        if (session->isSynchronizing() && session->peerId == deviceId) {
            session->sendError(QStringLiteral("device_revoked"), QStringLiteral("Device access was removed."), false, false);
            session->completed = true;
            session->closingSuccessfully = true;
            session->socket->flush();
            session->socket->disconnectFromHost();
            emit synchronizationFinished(deviceId, QString());
        }
    }
    emit pairedDevicesChanged();
    return accept(errorMessage);
}

QVector<Device> LanSyncNode::pairedDevices() const
{
    return m_repository.synchronizationDevices();
}

void LanSyncNode::acceptSocket(QSslSocket *socket)
{
    auto *session = new Session;
    session->setParent(this);
    session->node = this;
    session->mode = Session::Mode::Unknown;
    session->socket = socket;
    session->socket->setParent(session);
    m_sessions.push_back(session);
    session->configure();
    session->socket->startServerEncryption();
}

void LanSyncNode::removeSession(Session *session)
{
    if (!m_sessions.contains(session))
        return;
    m_sessions.removeOne(session);
    session->socket->disconnect();
    session->socket->abort();
    session->socket->deleteLater();
    session->deleteLater();
}

} // namespace ThatDoIt
