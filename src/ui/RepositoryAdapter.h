#pragma once

#include "core/Device.h"
#include "core/IAppRepository.h"

#include <QVariantList>
#include <QVariantMap>

namespace ThatDoIt {

class SqliteRepository;

// QML-facing boundary. Screens use the shared repository contract; concrete
// SQLite capabilities are exposed only for the local attachment integration.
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
    Q_PROPERTY(QVariantList notifications READ notifications NOTIFY mockStateChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY mockStateChanged)
    Q_PROPERTY(int unreadNotifications READ unreadNotifications NOTIFY mockStateChanged)

public:
    explicit RepositoryAdapter(
        IAppRepository *repository, QString applicationVersion, QObject *parent = nullptr);

    [[nodiscard]] int revision() const { return m_revision; }
    [[nodiscard]] QString lastError() const { return m_lastError; }
    [[nodiscard]] QString applicationVersion() const { return m_applicationVersion; }
    [[nodiscard]] QString storageDescription() const;
    [[nodiscard]] QString profileName() const { return m_profileName; }
    [[nodiscard]] QString deviceName() const { return m_deviceName; }
    [[nodiscard]] bool showCompleted() const { return m_showCompleted; }
    [[nodiscard]] QVariantList notifications() const;
    [[nodiscard]] QVariantList devices() const;
    [[nodiscard]] int unreadNotifications() const;

    void setProfileName(const QString &value);
    void setDeviceName(const QString &value);
    void setShowCompleted(bool value);

    Q_INVOKABLE QVariantList spaces() const;
    Q_INVOKABLE QString diarySpaceId() const;
    Q_INVOKABLE QVariantList entriesForDay(
        const QString &spaceId, const QString &dateIso, bool includeCompleted) const;
    Q_INVOKABLE QVariantMap entry(const QString &entryId) const;
    Q_INVOKABLE QVariantMap daySummary(const QString &spaceId, const QString &dateIso) const;
    Q_INVOKABLE QVariantList history(const QString &spaceId, const QString &beforeDateIso, int limit = 30) const;
    Q_INVOKABLE QVariantList upcoming(const QString &fromDateIso, int limit = 6) const;
    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE QString spaceName(const QString &spaceId) const;

    Q_INVOKABLE QString createSpace(const QString &name);
    Q_INVOKABLE bool renameSpace(const QString &spaceId, const QString &name);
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
    Q_INVOKABLE bool setEntryCompleted(const QString &entryId, bool completed);
    Q_INVOKABLE bool deleteEntry(const QString &entryId);
    Q_INVOKABLE bool moveEntry(const QString &entryId, int direction);

    Q_INVOKABLE QVariantList attachments(const QString &entryId) const;
    Q_INVOKABLE bool addImageAttachment(const QString &entryId, const QUrl &source);
    Q_INVOKABLE bool pickImageAttachment(const QString &entryId);
    Q_INVOKABLE bool removeAttachment(const QString &entryId, const QString &sha256);

    Q_INVOKABLE void markNotificationRead(const QString &notificationId);
    Q_INVOKABLE void markAllNotificationsRead();
    Q_INVOKABLE bool renameDevice(const QString &deviceId, const QString &name);
    Q_INVOKABLE bool revokeDevice(const QString &deviceId);

signals:
    void revisionChanged();
    void lastErrorChanged();
    void settingsChanged();
    void mockStateChanged();

private:
    struct MockNotification {
        QString id;
        QString title;
        QString text;
        QString kind;
        bool read = false;
    };

    [[nodiscard]] static QVariantMap entryMap(const Entry &entry);
    [[nodiscard]] static QVariantMap spaceMap(const Space &space);
    [[nodiscard]] static QVariantMap summaryMap(const DaySummary &summary);
    bool apply(bool success, const QString &error);
    void bumpRevision();

    IAppRepository *m_repository;
    SqliteRepository *m_sqliteRepository = nullptr;
    QString m_applicationVersion;
    QString m_lastError;
    QString m_profileName = QStringLiteral("Николай");
    QString m_deviceName = QStringLiteral("Этот компьютер");
    bool m_showCompleted = false;
    int m_revision = 0;
    QVector<MockNotification> m_notifications;
    QVector<Device> m_devices;
};

} // namespace ThatDoIt
