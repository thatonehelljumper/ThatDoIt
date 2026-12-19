#pragma once

#include "core/Device.h"
#include "sync/lan/DeviceIdentity.h"

#include <QDateTime>
#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QList>
#include <QObject>

class QTcpServer;
class QUdpSocket;
class QSslSocket;
class QTimer;

namespace ThatDoIt {

class SqliteRepository;

struct DiscoveredPeer
{
    Id deviceId;
    QString deviceName;
    QHostAddress address;
    quint16 port = 0;
    QString keyFingerprint;
    QDateTime lastSeenAt;
    bool pairingAvailable = false;
    QString announcementId;
    quint64 announcementSequence = 0;
};

struct PairingRequest
{
    Id deviceId;
    Id authorId;
    QString deviceName;
    QString keyFingerprint;
    QHostAddress address;
    QDateTime requestedAt;
    bool hasEmptyHistory = false;
};

struct LanSyncConfig
{
    quint16 listenPort = 0;
    quint16 discoveryPort = 47474;
    bool discoveryEnabled = true;
    int blobChunkBytes = 48 * 1024;
    int sessionTimeoutMs = 30000;
};

class LanSyncNode final : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(LanSyncNode)

public:
    explicit LanSyncNode(SqliteRepository &repository, QObject *parent = nullptr);
    ~LanSyncNode() override;

    bool start(const LanSyncConfig &config = {}, QString *errorMessage = nullptr);
    void stop();
    [[nodiscard]] bool isRunning() const;
    [[nodiscard]] bool hasActiveSession(const Id &deviceId) const;
    [[nodiscard]] quint16 listeningPort() const;
    [[nodiscard]] QString keyFingerprint() const;
    [[nodiscard]] QString localDeviceName() const { return m_localDeviceName; }
    void setLocalDeviceName(const QString &name);

    [[nodiscard]] QVector<DiscoveredPeer> discoveredPeers() const;
    void announceNow();

    QString beginPairing(QString *errorMessage = nullptr);
    void cancelPairing();
    [[nodiscard]] QString pairingCode() const { return m_pairingCode; }
    [[nodiscard]] QVector<PairingRequest> pendingPairingRequests() const;
    bool requestPairing(
        const DiscoveredPeer &peer, const QString &code, QString *errorMessage = nullptr);
    bool confirmPairing(const Id &deviceId, bool accepted, QString *errorMessage = nullptr);

    bool synchronizeWith(const DiscoveredPeer &peer, QString *errorMessage = nullptr);
    bool requestDiarySnapshot(const DiscoveredPeer &peer, QString *errorMessage = nullptr);
    bool completeDiarySnapshot(
        const Id &deviceId, bool accepted, bool createBackup, QString *errorMessage = nullptr);
    bool renameDevice(const Id &deviceId, const QString &name, QString *errorMessage = nullptr);
    bool removeDevice(const Id &deviceId, QString *errorMessage = nullptr);
    [[nodiscard]] QVector<Device> pairedDevices() const;

signals:
    void discoveredPeersChanged();
    void pairingRequestsChanged();
    void pairedDevicesChanged();
    void deviceRevoked(const QString &deviceId, const QString &deviceName);
    void pairingFinished(const QString &deviceId, const QString &errorMessage);
    void synchronizationStarted(const QString &deviceId);
    void synchronizationFinished(const QString &deviceId, const QString &errorMessage);
    void diarySnapshotOffered(
        const QString &deviceId, const QString &deviceName, const QJsonObject &snapshot);
    void blobTransferProgress(const QString &sha256, qint64 receivedBytes, qint64 totalBytes);

private:
    struct Session;
    friend class LanSyncServer;

    void acceptSocket(QSslSocket *socket);
    void removeSession(Session *session);
    void readDiscovery();
    void expireDiscovery();
    bool startSyncSession(const DiscoveredPeer &peer, bool diarySnapshot, QString *errorMessage);

    SqliteRepository &m_repository;
    DeviceIdentity m_identity;
    LanSyncConfig m_config;
    QTcpServer *m_server = nullptr;
    QUdpSocket *m_discoverySocket = nullptr;
    QTimer *m_announceTimer = nullptr;
    QTimer *m_expirationTimer = nullptr;
    QList<Session *> m_sessions;
    QHash<Id, DiscoveredPeer> m_discoveredPeers;
    QString m_localDeviceName;
    QString m_announcementId;
    quint64 m_announcementSequence = 0;
    QString m_pairingCode;
    QDateTime m_pairingCodeExpiresAt;
    int m_pairingFailures = 0;
    bool m_running = false;
};

} // namespace ThatDoIt
