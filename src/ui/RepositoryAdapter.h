#pragma once

#include "core/Conflict.h"
#include "core/Device.h"
#include "core/IAppRepository.h"

#include <QDateTime>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace ThatDoIt {

class LanSyncNode;
class SqliteRepository;

class RepositoryAdapter final : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(RepositoryAdapter)

    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString applicationVersion READ applicationVersion CONSTANT)
    Q_PROPERTY(QString storageDescription READ storageDescription CONSTANT)
    Q_PROPERTY(QString profileName READ profileName WRITE setProfileName NOTIFY settingsChanged)
    Q_PROPERTY(QString deviceName READ deviceName WRITE setDeviceName NOTIFY settingsChanged)
    Q_PROPERTY(bool showCompleted READ showCompleted WRITE setShowCompleted NOTIFY settingsChanged)
    Q_PROPERTY(bool closeToTray READ closeToTray WRITE setCloseToTray NOTIFY settingsChanged)
    Q_PROPERTY(bool launchAtStartup READ launchAtStartup WRITE setLaunchAtStartup NOTIFY settingsChanged)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY appearanceChanged)
    Q_PROPERTY(bool effectiveDark READ effectiveDark NOTIFY appearanceChanged)
    Q_PROPERTY(QString systemColorScheme READ systemColorScheme NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentColor READ accentColor WRITE setAccentColor NOTIFY appearanceChanged)
    Q_PROPERTY(QVariantList accentPresets READ accentPresets CONSTANT)
    Q_PROPERTY(QVariantList notifications READ notifications NOTIFY syncStateChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY syncStateChanged)
    Q_PROPERTY(QVariantList discoveredDevices READ discoveredDevices NOTIFY syncStateChanged)
    Q_PROPERTY(QVariantList pairingRequests READ pairingRequests NOTIFY syncStateChanged)
    Q_PROPERTY(QVariantList conflicts READ conflicts NOTIFY syncStateChanged)
    Q_PROPERTY(QString pairingCode READ pairingCode NOTIFY syncStateChanged)
    Q_PROPERTY(QString syncStatus READ syncStatus NOTIFY syncStateChanged)
    Q_PROPERTY(bool networkRunning READ networkRunning NOTIFY syncStateChanged)
    Q_PROPERTY(bool synchronizing READ synchronizing NOTIFY syncStateChanged)
    Q_PROPERTY(int unreadNotifications READ unreadNotifications NOTIFY syncStateChanged)
    Q_PROPERTY(QVariantMap diarySnapshotOffer READ diarySnapshotOffer NOTIFY diarySnapshotOfferChanged)
    Q_PROPERTY(int windowWidth READ windowWidth CONSTANT)
    Q_PROPERTY(int windowHeight READ windowHeight CONSTANT)

public:
    explicit RepositoryAdapter(
        IAppRepository *repository, QString applicationVersion, LanSyncNode *syncNode = nullptr,
        QObject *parent = nullptr, bool automaticSync = true);

    [[nodiscard]] int revision() const { return m_revision; }
    [[nodiscard]] QString lastError() const { return m_lastError; }
    [[nodiscard]] QString applicationVersion() const { return m_applicationVersion; }
    [[nodiscard]] QString storageDescription() const;
    [[nodiscard]] QString profileName() const { return m_profileName; }
    [[nodiscard]] QString deviceName() const { return m_deviceName; }
    [[nodiscard]] bool showCompleted() const { return m_showCompleted; }
    [[nodiscard]] bool closeToTray() const { return m_closeToTray; }
    [[nodiscard]] bool launchAtStartup() const { return m_launchAtStartup; }
    [[nodiscard]] QString themeMode() const { return m_themeMode; }
    [[nodiscard]] bool effectiveDark() const { return m_effectiveDark; }
    [[nodiscard]] QString systemColorScheme() const;
    [[nodiscard]] QString accentColor() const { return m_accentColor; }
    [[nodiscard]] QVariantList accentPresets() const;
    [[nodiscard]] QVariantList notifications() const;
    [[nodiscard]] QVariantList devices() const;
    [[nodiscard]] QVariantList discoveredDevices() const;
    [[nodiscard]] QVariantList pairingRequests() const;
    [[nodiscard]] QVariantList conflicts() const;
    [[nodiscard]] QString pairingCode() const;
    [[nodiscard]] QString syncStatus() const;
    [[nodiscard]] bool networkRunning() const;
    [[nodiscard]] bool synchronizing() const { return !m_activeSynchronizations.isEmpty(); }
    [[nodiscard]] int unreadNotifications() const;
    [[nodiscard]] QVariantMap diarySnapshotOffer() const { return m_diarySnapshotOffer; }
    [[nodiscard]] int windowWidth() const { return m_windowWidth; }
    [[nodiscard]] int windowHeight() const { return m_windowHeight; }

    void setProfileName(const QString &value);
    void setDeviceName(const QString &value);
    void setShowCompleted(bool value);
    void setCloseToTray(bool value);
    void setLaunchAtStartup(bool value);
    void setThemeMode(const QString &value);
    void setAccentColor(const QString &value);

    Q_INVOKABLE QVariantList spaces() const;
    Q_INVOKABLE QString diarySpaceId() const;
    Q_INVOKABLE QVariantList entriesForDay(
        const QString &spaceId, const QString &dateIso, bool includeCompleted) const;
    Q_INVOKABLE QVariantMap entry(const QString &entryId) const;
    Q_INVOKABLE QVariantMap daySummary(const QString &spaceId, const QString &dateIso) const;
    Q_INVOKABLE QVariantList history(const QString &spaceId, int limit = 30) const;
    Q_INVOKABLE QVariantList upcoming(const QString &fromDateIso, int limit = 6) const;
    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE QString spaceName(const QString &spaceId) const;
    Q_INVOKABLE QString spaceSyncScope(const QString &spaceId) const;
    // Русское форматирование дат для QML: «d MMMM yyyy» / «d MMM».
    // Не зависит от системной локали ОС (на Android она может быть английской).
    Q_INVOKABLE QString formatDateLong(const QString &dateIso) const;
    Q_INVOKABLE QString formatDateShort(const QString &dateIso) const;

    Q_INVOKABLE QString createSpace(const QString &name, bool localOnly = false);
    Q_INVOKABLE bool renameSpace(const QString &spaceId, const QString &name);
    Q_INVOKABLE bool setSpaceSyncScope(const QString &spaceId, bool localOnly);
    Q_INVOKABLE bool deleteSpace(const QString &spaceId);
    Q_INVOKABLE bool clearAllData();
    Q_INVOKABLE QString createEntry(
        const QString &spaceId,
        const QString &dateIso,
        bool task,
        const QString &text,
        const QString &description = QString(),
        const QString &time = QString(),
        bool completed = false,
        const QString &parentId = QString());
    Q_INVOKABLE bool setEntryText(const QString &entryId, const QString &text);
    Q_INVOKABLE bool setEntryDescription(const QString &entryId, const QString &description);
    Q_INVOKABLE bool setEntryDate(const QString &entryId, const QString &dateIso);
    Q_INVOKABLE bool setEntryTime(const QString &entryId, const QString &time);
    Q_INVOKABLE bool setEntryCompleted(const QString &entryId, bool completed);
    Q_INVOKABLE bool deleteEntry(const QString &entryId);
    Q_INVOKABLE bool moveEntry(const QString &entryId, int direction);

    Q_INVOKABLE QVariantList attachments(const QString &entryId) const;
    Q_INVOKABLE bool addImageAttachment(const QString &entryId, const QUrl &source);
    Q_INVOKABLE bool pickImageAttachment(const QString &entryId);
    Q_INVOKABLE bool removeAttachment(const QString &entryId, const QString &sha256);

    Q_INVOKABLE QVariantMap conflict(const QString &conflictId) const;
    Q_INVOKABLE bool resolveConflict(const QString &conflictId, const QString &selectedOperationId);
    Q_INVOKABLE void markNotificationRead(const QString &notificationId);
    Q_INVOKABLE void markAllNotificationsRead();

    Q_INVOKABLE bool beginPairing();
    Q_INVOKABLE void cancelPairing();
    Q_INVOKABLE bool requestPairing(const QString &deviceId, const QString &code);
    Q_INVOKABLE QString normalizePairingCode(const QString &code) const;
    Q_INVOKABLE QString formatPairingCode(const QString &code) const;
    Q_INVOKABLE bool isPairingCodeValid(const QString &code) const;
    Q_INVOKABLE bool confirmPairing(const QString &deviceId, bool accepted);
    Q_INVOKABLE bool startNetwork();
    Q_INVOKABLE void shutdown();
    Q_INVOKABLE void saveWindowSize(int width, int height);
    Q_INVOKABLE bool synchronizeDevice(const QString &deviceId);
    Q_INVOKABLE bool requestDiarySnapshot(const QString &deviceId);
    Q_INVOKABLE bool acceptDiarySnapshot(bool createBackup);
    Q_INVOKABLE void cancelDiarySnapshot();
    Q_INVOKABLE bool synchronizeAll();
    Q_INVOKABLE bool renameDevice(const QString &deviceId, const QString &name);
    Q_INVOKABLE bool removeDevice(const QString &deviceId);

signals:
    void revisionChanged();
    void lastErrorChanged();
    void settingsChanged();
    void appearanceChanged();
    void syncStateChanged();
    void diarySnapshotOfferChanged();
    void conflictDetected(const QString &conflictId);
    void conflictResolved(const QString &conflictId);

private:
    struct Notification {
        QString id;
        QString title;
        QString text;
        QString kind;
        QString targetId;
        QDateTime createdAt;
        bool read = false;
    };

    [[nodiscard]] static QVariantMap entryMap(const Entry &entry);
    [[nodiscard]] static QVariantMap spaceMap(const Space &space);
    [[nodiscard]] static QVariantMap summaryMap(const DaySummary &summary);
    [[nodiscard]] QVariantMap conflictMap(const Conflict &conflict) const;
    [[nodiscard]] QVariantMap notificationMap(const Notification &notification) const;
    [[nodiscard]] QString deviceDisplayName(const Id &deviceId) const;
    [[nodiscard]] bool startSynchronization(const Id &deviceId, bool automatic);
    void configureSync(bool automaticSync);
    void refreshSyncState();
    void refreshPairingRequests();
    void addNotification(
        const QString &kind, const QString &title, const QString &text, const QString &targetId = QString());
    void saveReadConflicts() const;
    [[nodiscard]] bool hasPendingSynchronization() const;
    void scheduleAutomaticSync(bool onlyWhenPending = false, int delayMs = 1500);
    void runAutomaticSync();
    bool apply(bool success, const QString &error);
    bool updateEffectiveDark();
    void bumpRevision();

    IAppRepository *m_repository;
    SqliteRepository *m_sqliteRepository = nullptr;
    LanSyncNode *m_syncNode = nullptr;
    QString m_applicationVersion;
    QString m_lastError;
    QString m_profileName = QStringLiteral("Николай");
    QString m_deviceName;
    bool m_showCompleted = false;
    bool m_closeToTray = false;
    bool m_launchAtStartup = false;
    QString m_themeMode = QStringLiteral("system");
    bool m_effectiveDark = false;
    QString m_accentColor = QStringLiteral("#4b3f8f");
    int m_revision = 0;
    Device m_currentDevice;
    QVector<Notification> m_notifications;
    QSet<QString> m_readConflictIds;
    QSet<QString> m_unresolvedConflictIds;
    QSet<QString> m_knownPairingRequests;
    QSet<QString> m_activeSynchronizations;
    QSet<QString> m_revokedDuringSync;
    QString m_pairingCode;
    QString m_transferDescription;
    QVariantMap m_diarySnapshotOffer;
    int m_windowWidth = 1280;
    int m_windowHeight = 800;
    QTimer m_autoSyncTimer;
    QTimer m_activeSyncTimer;
    bool m_applicationActive = true;
    bool m_automaticSyncEnabled = false;
    bool m_networkRequested = false;
    bool m_shuttingDown = false;
};

} // namespace ThatDoIt
