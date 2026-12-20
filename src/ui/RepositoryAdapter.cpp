#include "ui/RepositoryAdapter.h"

#include "core/Validation.h"
#include "platform/DeviceName.h"
#include "platform/ImagePicker.h"
#include "platform/LaunchAtStartup.h"
#include "platform/SystemTheme.h"
#include "storage/SqliteRepository.h"
#include "sync/SyncProtocol.h"
#include "sync/lan/LanSyncNode.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStyleHints>
#include <algorithm>

namespace ThatDoIt {

namespace {

bool isValidThemeMode(const QString &value)
{
    return value == QLatin1String("system") || value == QLatin1String("light") || value == QLatin1String("dark");
}

QString normalizeAccentColor(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    const QString cleaned = value.trimmed();
    if (!pattern.match(cleaned).hasMatch())
        return {};
    const QString normalized = cleaned.toLower();
    if (normalized == QStringLiteral("#5856d6") || normalized == QStringLiteral("#625a9f"))
        return QStringLiteral("#4b3f8f");
    if (normalized == QStringLiteral("#2b6de8") || normalized == QStringLiteral("#3e6e9e"))
        return QStringLiteral("#1d4f8a");
    if (normalized == QStringLiteral("#0d7f74") || normalized == QStringLiteral("#387d75"))
        return QStringLiteral("#14655d");
    if (normalized == QStringLiteral("#257a43") || normalized == QStringLiteral("#4b7a57"))
        return QStringLiteral("#256636");
    if (normalized == QStringLiteral("#b4690e") || normalized == QStringLiteral("#96652f"))
        return QStringLiteral("#7d4f0f");
    if (normalized == QStringLiteral("#c42b3a")) return QStringLiteral("#a81e2d");
    if (normalized == QStringLiteral("#a93b82") || normalized == QStringLiteral("#98577e"))
        return QStringLiteral("#7d3868");
    return normalized;
}

std::optional<QTime> parseEntryTime(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("^(?:[01][0-9]|2[0-3]):[0-5][0-9]$"));
    if (value.isEmpty())
        return QTime();
    const QTime parsed = QTime::fromString(value, QStringLiteral("HH:mm"));
    if (!pattern.match(value).hasMatch() || !parsed.isValid())
        return std::nullopt;
    return parsed;
}

// Даты в интерфейсе всегда форматируются на русском, независимо от локали ОС
// (на Android системная локаль может быть английской).
QString formatDateTimeRu(const QDateTime &value, const QString &format)
{
    return QLocale(QLocale::Russian, QLocale::Russia).toString(value.toLocalTime(), format);
}

} // namespace

RepositoryAdapter::RepositoryAdapter(
    IAppRepository *repository, QString applicationVersion, LanSyncNode *syncNode,
    QObject *parent, bool automaticSync)
    : QObject(parent)
    , m_repository(repository)
    , m_syncNode(syncNode)
    , m_applicationVersion(std::move(applicationVersion))
{
    Q_ASSERT(m_repository);
    m_sqliteRepository = qobject_cast<SqliteRepository *>(m_repository);
    connect(m_repository, &IAppRepository::spacesChanged, this, [this] {
        bumpRevision();
        scheduleAutomaticSync(true);
    });
    connect(m_repository, &IAppRepository::entriesChanged, this, [this](const QString &, const QDate &) {
        bumpRevision();
        scheduleAutomaticSync(true);
    });
    if (m_sqliteRepository) {
        connect(m_sqliteRepository, &SqliteRepository::attachmentsChanged,
            this, [this](const QString &) {
                bumpRevision();
                scheduleAutomaticSync(true);
            });
        for (const Conflict &conflict : m_sqliteRepository->conflicts(false))
            m_unresolvedConflictIds.insert(conflict.id);
        connect(m_sqliteRepository, &SqliteRepository::conflictsChanged, this, [this] {
            bumpRevision();
            QString newConflictId;
            QSet<QString> unresolvedIds;
            const QVector<Conflict> unresolved = m_sqliteRepository->conflicts(false);
            for (const Conflict &conflict : unresolved) {
                unresolvedIds.insert(conflict.id);
                if (m_unresolvedConflictIds.contains(conflict.id))
                    continue;
                if (newConflictId.isEmpty())
                    newConflictId = conflict.id;
            }
            const QSet<QString> resolvedIds = m_unresolvedConflictIds - unresolvedIds;
            m_unresolvedConflictIds = unresolvedIds;
            emit syncStateChanged();
            for (const QString &conflictId : resolvedIds)
                emit conflictResolved(conflictId);
            if (!newConflictId.isEmpty())
                emit conflictDetected(newConflictId);
        });
    }

    QSettings settings;
    m_profileName = settings.value(QStringLiteral("profile/name"), m_profileName).toString();
    const QString storedDeviceName = settings.value(QStringLiteral("device/name")).toString().trimmed();
    if (storedDeviceName.isEmpty()) {
        m_deviceName = defaultDeviceName();
        settings.setValue(QStringLiteral("device/name"), m_deviceName);
        settings.sync();
    } else {
        m_deviceName = storedDeviceName;
    }
    m_showCompleted = settings.value(QStringLiteral("view/show_completed"), false).toBool();
    m_closeToTray = settings.value(QStringLiteral("window/close_to_tray"), false).toBool();
    m_launchAtStartup = launchAtStartupEnabled();
    const QString storedThemeMode = settings.value(QStringLiteral("appearance/theme_mode"), m_themeMode).toString();
    if (isValidThemeMode(storedThemeMode))
        m_themeMode = storedThemeMode;
    const QString storedAccent = normalizeAccentColor(
        settings.value(QStringLiteral("appearance/accent_color"), m_accentColor).toString());
    if (!storedAccent.isEmpty())
        m_accentColor = storedAccent;
    m_windowWidth = std::max(360, settings.value(QStringLiteral("window/width"), m_windowWidth).toInt());
    m_windowHeight = std::max(400, settings.value(QStringLiteral("window/height"), m_windowHeight).toInt());
    updateEffectiveDark();
    if (auto *application = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(application->styleHints(), &QStyleHints::colorSchemeChanged, this,
            [this](Qt::ColorScheme) {
                if (updateEffectiveDark())
                    emit appearanceChanged();
            });
        connect(application, &QGuiApplication::applicationStateChanged, this,
            [this](Qt::ApplicationState state) {
                if (state == Qt::ApplicationActive && updateEffectiveDark())
                    emit appearanceChanged();
            });
    }
    const QStringList readConflicts = settings.value(QStringLiteral("notifications/read_conflicts")).toStringList();
    for (const QString &id : readConflicts)
        m_readConflictIds.insert(id);

    m_currentDevice.id = m_sqliteRepository ? m_sqliteRepository->deviceId() : createId();
    m_currentDevice.ownerId = m_sqliteRepository ? m_sqliteRepository->authorId() : createId();
    m_currentDevice.name = m_deviceName;
#if defined(Q_OS_WIN)
    m_currentDevice.platform = Device::Platform::Windows;
#elif defined(Q_OS_ANDROID)
    m_currentDevice.platform = Device::Platform::Android;
#else
    m_currentDevice.platform = Device::Platform::Other;
#endif
    if (m_syncNode)
        m_syncNode->setLocalDeviceName(m_deviceName);
    configureSync(automaticSync);
}

QString RepositoryAdapter::storageDescription() const
{
    if (m_sqliteRepository && m_sqliteRepository->isOpen())
        return QStringLiteral("SQLite · %1").arg(m_sqliteRepository->databasePath());
    return QStringLiteral("Временный репозиторий · память текущего запуска");
}

QString RepositoryAdapter::systemColorScheme() const
{
    switch (querySystemColorScheme()) {
    case Qt::ColorScheme::Light:
        return QStringLiteral("light");
    case Qt::ColorScheme::Dark:
        return QStringLiteral("dark");
    default:
        return QStringLiteral("unknown");
    }
}

QVariantList RepositoryAdapter::accentPresets() const
{
    return {
        QVariantMap{{QStringLiteral("id"), QStringLiteral("indigo")},
            {QStringLiteral("name"), tr("Индиго")}, {QStringLiteral("color"), QStringLiteral("#4b3f8f")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("blue")},
            {QStringLiteral("name"), tr("Синий")}, {QStringLiteral("color"), QStringLiteral("#1d4f8a")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("teal")},
            {QStringLiteral("name"), tr("Бирюзовый")}, {QStringLiteral("color"), QStringLiteral("#14655d")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("green")},
            {QStringLiteral("name"), tr("Зелёный")}, {QStringLiteral("color"), QStringLiteral("#256636")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("amber")},
            {QStringLiteral("name"), tr("Янтарный")}, {QStringLiteral("color"), QStringLiteral("#7d4f0f")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("red")},
            {QStringLiteral("name"), tr("Красный")}, {QStringLiteral("color"), QStringLiteral("#a81e2d")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("magenta")},
            {QStringLiteral("name"), tr("Пурпурный")}, {QStringLiteral("color"), QStringLiteral("#7d3868")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("monochrome")},
            {QStringLiteral("name"), tr("Белый")}, {QStringLiteral("color"), QStringLiteral("#ffffff")}},
    };
}

QVariantList RepositoryAdapter::notifications() const
{
    QVariantList result;
    if (m_sqliteRepository) {
        const QVector<Conflict> unresolved = m_sqliteRepository->conflicts(false);
        for (const Conflict &conflict : unresolved) {
            const QVariantMap details = conflictMap(conflict);
            Notification notification;
            notification.id = QStringLiteral("conflict:") + conflict.id;
            notification.title = QStringLiteral("Конфликт синхронизации");
            notification.text = QStringLiteral("%1 · %2. Выберите версию, чтобы сохранить её на всех устройствах.")
                .arg(details.value(QStringLiteral("spaceName")).toString(),
                    details.value(QStringLiteral("fieldLabel")).toString());
            notification.kind = QStringLiteral("conflict");
            notification.targetId = conflict.id;
            notification.createdAt = conflict.createdAt;
            notification.read = m_readConflictIds.contains(conflict.id);
            result.push_back(notificationMap(notification));
        }
    }
    for (auto it = m_notifications.crbegin(); it != m_notifications.crend(); ++it)
        result.push_back(notificationMap(*it));
    return result;
}

QVariantList RepositoryAdapter::devices() const
{
    QVariantList result;
    result.push_back(QVariantMap{
        {QStringLiteral("id"), m_currentDevice.id},
        {QStringLiteral("name"), m_deviceName},
        {QStringLiteral("platform"), m_currentDevice.platform == Device::Platform::Android
                ? QStringLiteral("Android") : m_currentDevice.platform == Device::Platform::Windows
                ? QStringLiteral("Windows") : QStringLiteral("Другое")},
        {QStringLiteral("current"), true},
        {QStringLiteral("available"), true},
        {QStringLiteral("active"), false},
        {QStringLiteral("state"), QStringLiteral("Данные доступны локально")},
        {QStringLiteral("lastSeen"), QStringLiteral("Сейчас")},
        {QStringLiteral("lastSync"), QStringLiteral("—")},
        {QStringLiteral("pending"), false},
        {QStringLiteral("pendingText"), QStringLiteral("Локальные изменения сохраняются автоматически")},
    });
    if (!m_syncNode)
        return result;

    const QVector<DiscoveredPeer> discovered = m_syncNode->discoveredPeers();
    const QVector<Device> paired = m_syncNode->pairedDevices();
    for (const Device &device : paired) {
        const DiscoveredPeer *onlinePeer = nullptr;
        for (const DiscoveredPeer &peer : discovered) {
            if (peer.deviceId == device.id) {
                onlinePeer = &peer;
                break;
            }
        }
        const bool available = onlinePeer != nullptr;
        const bool active = m_activeSynchronizations.contains(device.id);
        const QDateTime lastSeen = onlinePeer ? onlinePeer->lastSeenAt : device.lastSeenAt;
        QString state = QStringLiteral("Не в сети");
        if (active)
            state = QStringLiteral("Передача данных…");
        else if (available)
            state = QStringLiteral("В сети");
        result.push_back(QVariantMap{
            {QStringLiteral("id"), device.id},
            {QStringLiteral("name"), device.name},
            {QStringLiteral("platform"), device.platform == Device::Platform::Android
                    ? QStringLiteral("Android") : device.platform == Device::Platform::Windows
                    ? QStringLiteral("Windows") : QStringLiteral("Другое")},
            {QStringLiteral("current"), false},
            {QStringLiteral("available"), available},
            {QStringLiteral("active"), active},
            {QStringLiteral("state"), state},
            {QStringLiteral("lastSeen"), lastSeen.isValid()
                    ? formatDateTimeRu(lastSeen, QStringLiteral("d MMM yyyy, HH:mm"))
                    : QStringLiteral("Никогда")},
            {QStringLiteral("lastSync"), device.lastSyncedAt.isValid()
                    ? formatDateTimeRu(device.lastSyncedAt, QStringLiteral("d MMM yyyy, HH:mm"))
                    : QStringLiteral("Ещё не было")},
            {QStringLiteral("pending"), device.hasPendingChanges},
            {QStringLiteral("pendingText"), device.hasPendingChanges
                    ? QStringLiteral("Есть непереданные изменения")
                    : QStringLiteral("Все известные изменения переданы")},
        });
    }
    return result;
}

QVariantList RepositoryAdapter::discoveredDevices() const
{
    QVariantList result;
    if (!m_syncNode)
        return result;
    const QVector<DiscoveredPeer> peers = m_syncNode->discoveredPeers();
    for (const DiscoveredPeer &peer : peers) {
        const auto paired = m_sqliteRepository ? m_sqliteRepository->synchronizationDevice(peer.deviceId) : std::nullopt;
        result.push_back(QVariantMap{
            {QStringLiteral("id"), peer.deviceId},
            {QStringLiteral("name"), paired ? paired->name : !peer.deviceName.isEmpty()
                    ? peer.deviceName : QStringLiteral("Новое устройство %1").arg(peer.deviceId.left(8))},
            {QStringLiteral("address"), peer.address.toString()},
            {QStringLiteral("port"), peer.port},
            {QStringLiteral("fingerprint"), peer.keyFingerprint},
            {QStringLiteral("pairingAvailable"), peer.pairingAvailable},
            {QStringLiteral("paired"), paired.has_value()},
        });
    }
    return result;
}

QVariantList RepositoryAdapter::pairingRequests() const
{
    QVariantList result;
    if (!m_syncNode)
        return result;
    const QVector<PairingRequest> requests = m_syncNode->pendingPairingRequests();
    for (const PairingRequest &request : requests) {
        result.push_back(QVariantMap{
            {QStringLiteral("id"), request.deviceId},
            {QStringLiteral("name"), request.deviceName},
            {QStringLiteral("address"), request.address.toString()},
            {QStringLiteral("fingerprint"), request.keyFingerprint},
            {QStringLiteral("requestedAt"), formatDateTimeRu(request.requestedAt, QStringLiteral("d MMM yyyy, HH:mm"))},
        });
    }
    return result;
}

QVariantList RepositoryAdapter::conflicts() const
{
    QVariantList result;
    if (!m_sqliteRepository)
        return result;
    const QVector<Conflict> values = m_sqliteRepository->conflicts(false);
    for (const Conflict &value : values)
        result.push_back(conflictMap(value));
    return result;
}

QString RepositoryAdapter::syncStatus() const
{
    if (!m_syncNode)
        return QStringLiteral("Локальный режим");
    if (!m_syncNode->isRunning())
        return QStringLiteral("Сеть недоступна");
    if (synchronizing())
        return m_transferDescription.isEmpty() ? QStringLiteral("Передача данных…") : m_transferDescription;
    if (!m_pairingCode.isEmpty())
        return QStringLiteral("Ожидание сопряжения");
    if (m_syncNode->discoveredPeers().isEmpty())
        return QStringLiteral("Устройства не подключены");
    return QStringLiteral("Устройства доступны");
}

QString RepositoryAdapter::pairingCode() const
{
    return formatPairingCode(m_pairingCode);
}

QString RepositoryAdapter::normalizePairingCode(const QString &code) const
{
    QString digits;
    digits.reserve(code.size());
    for (const QChar character : code) {
        if (character >= QLatin1Char('0') && character <= QLatin1Char('9'))
            digits.append(character);
    }
    return digits;
}

QString RepositoryAdapter::formatPairingCode(const QString &code) const
{
    const QString digits = normalizePairingCode(code).left(8);
    if (digits.size() <= 4)
        return digits;
    return digits.left(4) + QLatin1Char('-') + digits.mid(4);
}

bool RepositoryAdapter::isPairingCodeValid(const QString &code) const
{
    return normalizePairingCode(code).size() == 8;
}

bool RepositoryAdapter::networkRunning() const
{
    return m_syncNode && m_syncNode->isRunning();
}

int RepositoryAdapter::unreadNotifications() const
{
    int result = 0;
    for (const Notification &notification : m_notifications) {
        if (!notification.read)
            ++result;
    }
    if (m_sqliteRepository) {
        const QVector<Conflict> unresolved = m_sqliteRepository->conflicts(false);
        for (const Conflict &conflict : unresolved) {
            if (!m_readConflictIds.contains(conflict.id))
                ++result;
        }
    }
    return result;
}

void RepositoryAdapter::setProfileName(const QString &value)
{
    const QString cleaned = value.trimmed();
    if (cleaned.isEmpty()) {
        apply(false, QStringLiteral("Название профиля не должно быть пустым."));
        return;
    }
    if (cleaned == m_profileName)
        return;
    m_profileName = cleaned;
    QSettings settings;
    settings.setValue(QStringLiteral("profile/name"), m_profileName);
    settings.sync();
    emit settingsChanged();
}

void RepositoryAdapter::setDeviceName(const QString &value)
{
    const QString cleaned = value.trimmed();
    if (cleaned.isEmpty()) {
        apply(false, QStringLiteral("Название устройства не должно быть пустым."));
        return;
    }
    if (cleaned == m_deviceName)
        return;
    m_deviceName = cleaned.left(120);
    m_currentDevice.name = m_deviceName;
    if (m_syncNode)
        m_syncNode->setLocalDeviceName(m_deviceName);
    QSettings settings;
    settings.setValue(QStringLiteral("device/name"), m_deviceName);
    settings.sync();
    emit settingsChanged();
    emit syncStateChanged();
}

void RepositoryAdapter::setShowCompleted(bool value)
{
    if (m_showCompleted == value)
        return;
    m_showCompleted = value;
    QSettings settings;
    settings.setValue(QStringLiteral("view/show_completed"), m_showCompleted);
    settings.sync();
    emit settingsChanged();
}

void RepositoryAdapter::setCloseToTray(bool value)
{
    if (m_closeToTray == value)
        return;
    m_closeToTray = value;
    QSettings settings;
    settings.setValue(QStringLiteral("window/close_to_tray"), m_closeToTray);
    settings.sync();
    emit settingsChanged();
}

void RepositoryAdapter::setLaunchAtStartup(bool value)
{
    if (m_launchAtStartup == value)
        return;
    if (!setLaunchAtStartupEnabled(value)) {
        apply(false, QStringLiteral("Не удалось изменить настройку автозапуска Windows."));
        emit settingsChanged();
        return;
    }
    m_launchAtStartup = value;
    apply(true, QString());
    emit settingsChanged();
}

void RepositoryAdapter::setThemeMode(const QString &value)
{
    const QString normalized = value.trimmed().toLower();
    if (!isValidThemeMode(normalized) || m_themeMode == normalized)
        return;
    m_themeMode = normalized;
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/theme_mode"), m_themeMode);
    settings.sync();
    updateEffectiveDark();
    emit appearanceChanged();
    emit settingsChanged();
}

void RepositoryAdapter::setAccentColor(const QString &value)
{
    QString normalized = normalizeAccentColor(value);
    if (normalized == QStringLiteral("#ffffff") || normalized == QStringLiteral("#000000"))
        normalized = m_effectiveDark ? QStringLiteral("#ffffff") : QStringLiteral("#000000");
    if (normalized.isEmpty() || m_accentColor == normalized)
        return;
    m_accentColor = normalized;
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/accent_color"), m_accentColor);
    settings.sync();
    emit appearanceChanged();
    emit settingsChanged();
}

QVariantList RepositoryAdapter::spaces() const
{
    QVariantList result;
    const QVector<Space> values = m_repository->spaces();
    for (const Space &space : values)
        result.push_back(spaceMap(space));
    return result;
}

QString RepositoryAdapter::diarySpaceId() const
{
    const QVector<Space> values = m_repository->spaces();
    for (const Space &space : values) {
        if (space.kind == Space::Kind::Diary)
            return space.id;
    }
    return {};
}

QVariantList RepositoryAdapter::entriesForDay(
    const QString &spaceId, const QString &dateIso, bool includeCompleted) const
{
    QVariantList result;
    const QVector<Entry> values = m_repository->entries(
        spaceId, QDate::fromString(dateIso, Qt::ISODate), includeCompleted);
    for (const Entry &entry : values)
        result.push_back(entryMap(entry));
    return result;
}

QVariantMap RepositoryAdapter::entry(const QString &entryId) const
{
    const auto value = m_repository->entry(entryId);
    return value ? entryMap(*value) : QVariantMap();
}

QVariantMap RepositoryAdapter::daySummary(const QString &spaceId, const QString &dateIso) const
{
    return summaryMap(m_repository->daySummary(spaceId, QDate::fromString(dateIso, Qt::ISODate)));
}

QVariantList RepositoryAdapter::history(const QString &spaceId, int limit) const
{
    QVariantList result;
    const QVector<DaySummary> values = m_repository->history(spaceId, limit);
    for (const DaySummary &summary : values)
        result.push_back(summaryMap(summary));
    return result;
}

QVariantList RepositoryAdapter::upcoming(const QString &fromDateIso, int limit) const
{
    QVariantList result;
    const QVector<Entry> values = m_repository->upcomingEntries(QDate::fromString(fromDateIso, Qt::ISODate), limit);
    for (const Entry &entry : values)
        result.push_back(entryMap(entry));
    return result;
}

QVariantList RepositoryAdapter::search(const QString &query) const
{
    QVariantList result;
    const QVector<Entry> values = m_repository->search(query);
    for (const Entry &entry : values)
        result.push_back(entryMap(entry));
    return result;
}

QString RepositoryAdapter::spaceName(const QString &spaceId) const
{
    const auto value = m_repository->space(spaceId);
    return value ? value->name : QString();
}

QString RepositoryAdapter::spaceSyncScope(const QString &spaceId) const
{
    const auto value = m_repository->space(spaceId);
    if (!value)
        return {};
    return value->syncScope == Space::SyncScope::LocalOnly
        ? QStringLiteral("local_only") : QStringLiteral("user_devices");
}

QString RepositoryAdapter::formatDateLong(const QString &dateIso) const
{
    const QDate date = QDate::fromString(dateIso, Qt::ISODate);
    if (!date.isValid())
        return dateIso;
    return QLocale(QLocale::Russian, QLocale::Russia).toString(date, QStringLiteral("d MMMM yyyy"));
}

QString RepositoryAdapter::formatDateShort(const QString &dateIso) const
{
    const QDate date = QDate::fromString(dateIso, Qt::ISODate);
    if (!date.isValid())
        return dateIso;
    return QLocale(QLocale::Russian, QLocale::Russia).toString(date, QStringLiteral("d MMM"));
}

QString RepositoryAdapter::createSpace(const QString &name, bool localOnly)
{
    Space space;
    space.id = createId();
    space.name = name.trimmed();
    space.kind = Space::Kind::Category;
    space.syncScope = localOnly ? Space::SyncScope::LocalOnly : Space::SyncScope::UserDevices;
    space.createdAt = QDateTime::currentDateTimeUtc();
    QString error;
    if (!apply(m_repository->createSpace(space, &error), error))
        return {};
    return space.id;
}

bool RepositoryAdapter::renameSpace(const QString &spaceId, const QString &name)
{
    QString error;
    return apply(m_repository->renameSpace(spaceId, name, &error), error);
}

bool RepositoryAdapter::setSpaceSyncScope(const QString &spaceId, bool localOnly)
{
    QString error;
    const Space::SyncScope scope = localOnly ? Space::SyncScope::LocalOnly : Space::SyncScope::UserDevices;
    return apply(m_repository->setSpaceSyncScope(spaceId, scope, &error), error);
}

bool RepositoryAdapter::deleteSpace(const QString &spaceId)
{
    QString error;
    return apply(m_repository->deleteSpace(spaceId, &error), error);
}

bool RepositoryAdapter::clearAllData()
{
    if (m_shuttingDown)
        return apply(false, QStringLiteral("Приложение завершает работу."));

    const bool restartNetwork = m_networkRequested && m_syncNode;
    m_autoSyncTimer.stop();
    m_activeSyncTimer.stop();
    if (m_syncNode)
        m_syncNode->stop();
    m_activeSynchronizations.clear();
    m_pairingCode.clear();
    m_diarySnapshotOffer.clear();

    QString error;
    const bool success = m_repository->clearAllData(&error);
    if (success) {
        if (m_sqliteRepository) {
            m_currentDevice.id = m_sqliteRepository->deviceId();
            m_currentDevice.ownerId = m_sqliteRepository->authorId();
        }
        m_notifications.clear();
        m_readConflictIds.clear();
        m_unresolvedConflictIds.clear();
        m_knownPairingRequests.clear();
        m_revokedDuringSync.clear();
        QSettings settings;
        settings.remove(QStringLiteral("notifications/read_conflicts"));
        settings.sync();
        bumpRevision();
    }

    emit syncStateChanged();
    emit diarySnapshotOfferChanged();
    if (restartNetwork) {
        startNetwork();
        if (m_automaticSyncEnabled)
            m_activeSyncTimer.start();
    }
    return apply(success, error);
}

QString RepositoryAdapter::createEntry(
    const QString &spaceId,
    const QString &dateIso,
    bool task,
    const QString &text,
    const QString &description,
    const QString &time,
    bool completed,
    const QString &parentId)
{
    Entry entry;
    entry.id = createId();
    entry.spaceId = spaceId;
    entry.parentId = parentId.isEmpty() ? Id() : parentId;
    entry.kind = task ? Entry::Kind::Task : Entry::Kind::Point;
    entry.text = text.trimmed();
    entry.date = QDate::fromString(dateIso, Qt::ISODate);
    entry.createdAt = QDateTime::currentDateTimeUtc();
    if (task && !description.isEmpty())
        entry.description = description;
    if (task && !time.isEmpty()) {
        const auto parsedTime = parseEntryTime(time);
        if (!parsedTime) {
            apply(false, QStringLiteral("Время указывается в формате ЧЧ:ММ."));
            return {};
        }
        entry.time = *parsedTime;
    }
    if (completed)
        entry.completedAt = entry.createdAt;
    QString error;
    if (!apply(m_repository->createEntry(entry, &error), error))
        return {};
    return entry.id;
}

bool RepositoryAdapter::setEntryText(const QString &entryId, const QString &text)
{
    QString error;
    return apply(m_repository->setEntryText(entryId, text, &error), error);
}

bool RepositoryAdapter::setEntryDescription(const QString &entryId, const QString &description)
{
    QString error;
    return apply(m_repository->setEntryDescription(entryId, description, &error), error);
}

bool RepositoryAdapter::setEntryDate(const QString &entryId, const QString &dateIso)
{
    QString error;
    return apply(m_repository->setEntryDate(entryId, QDate::fromString(dateIso, Qt::ISODate), &error), error);
}

bool RepositoryAdapter::setEntryTime(const QString &entryId, const QString &time)
{
    const auto parsedTime = parseEntryTime(time);
    if (!parsedTime)
        return apply(false, QStringLiteral("Время указывается в формате ЧЧ:ММ."));
    QString error;
    return apply(m_repository->setEntryTime(entryId, *parsedTime, &error), error);
}

bool RepositoryAdapter::setEntryCompleted(const QString &entryId, bool completed)
{
    QString error;
    return apply(m_repository->setEntryCompleted(entryId, completed, &error), error);
}

bool RepositoryAdapter::deleteEntry(const QString &entryId)
{
    QString error;
    return apply(m_repository->deleteEntry(entryId, &error), error);
}

bool RepositoryAdapter::moveEntry(const QString &entryId, int direction)
{
    const auto selected = m_repository->entry(entryId);
    if (!selected || !selected->isTopLevel() || direction == 0)
        return apply(false, QStringLiteral("Эту задачу нельзя переместить."));
    const QVector<Entry> values = m_repository->entries(selected->spaceId, selected->date, true);
    QVector<Entry> topLevel;
    for (const Entry &value : values) {
        if (value.isTopLevel())
            topLevel.push_back(value);
    }
    int index = -1;
    for (int i = 0; i < topLevel.size(); ++i) {
        if (topLevel.at(i).id == entryId) {
            index = i;
            break;
        }
    }
    const int target = index + (direction < 0 ? -1 : 1);
    if (index < 0 || target < 0 || target >= topLevel.size())
        return true;

    QString error;
    const qint64 selectedPosition = topLevel.at(index).position;
    const qint64 targetPosition = topLevel.at(target).position;
    if (!m_repository->setEntryPosition(entryId, targetPosition, &error))
        return apply(false, error);
    if (!m_repository->setEntryPosition(topLevel.at(target).id, selectedPosition, &error))
        return apply(false, error);
    return apply(true, {});
}

QVariantList RepositoryAdapter::attachments(const QString &entryId) const
{
    QVariantList result;
    if (!m_sqliteRepository)
        return result;
    const QVector<AttachmentMetadata> values = m_sqliteRepository->attachments(entryId);
    for (const AttachmentMetadata &value : values) {
        const QString path = m_sqliteRepository->attachmentBlobPath(value.sha256);
        result.push_back(QVariantMap{
            {QStringLiteral("sha256"), value.sha256},
            {QStringLiteral("size"), value.size},
            {QStringLiteral("mimeType"), value.mimeType},
            {QStringLiteral("displayName"), value.displayName},
            {QStringLiteral("available"), !path.isEmpty()},
            {QStringLiteral("url"), path.isEmpty() ? QVariant() : QVariant(QUrl::fromLocalFile(path))},
        });
    }
    return result;
}

bool RepositoryAdapter::addImageAttachment(const QString &entryId, const QUrl &source)
{
    if (!m_sqliteRepository)
        return apply(false, QStringLiteral("Вложения доступны только с локальным хранилищем SQLite."));
    if (source.isEmpty())
        return false;
    QString error;
    const auto metadata = m_sqliteRepository->addImageAttachment(entryId, source, &error);
    return apply(metadata.has_value(), error);
}

bool RepositoryAdapter::pickImageAttachment(const QString &entryId)
{
    const QUrl source = ImagePicker::pickImage();
    return source.isEmpty() ? false : addImageAttachment(entryId, source);
}

bool RepositoryAdapter::removeAttachment(const QString &entryId, const QString &sha256)
{
    if (!m_sqliteRepository)
        return apply(false, QStringLiteral("Вложения доступны только с локальным хранилищем SQLite."));
    QString error;
    return apply(m_sqliteRepository->removeAttachment(entryId, sha256, &error), error);
}

QVariantMap RepositoryAdapter::conflict(const QString &conflictId) const
{
    if (!m_sqliteRepository)
        return {};
    const auto value = m_sqliteRepository->conflict(conflictId);
    return value ? conflictMap(*value) : QVariantMap();
}

QVariantMap RepositoryAdapter::conflictMap(const Conflict &conflict) const
{
    static const QHash<QString, QString> fieldLabels{
        {QStringLiteral("text"), QStringLiteral("Текст задачи")},
        {QStringLiteral("description"), QStringLiteral("Описание")},
        {QStringLiteral("date"), QStringLiteral("Дата")},
        {QStringLiteral("time"), QStringLiteral("Время")},
        {QStringLiteral("position"), QStringLiteral("Позиция")},
        {QStringLiteral("parent_id"), QStringLiteral("Родительская задача")},
        {QStringLiteral("completed_at"), QStringLiteral("Выполнение")},
        {QStringLiteral("deleted_at"), QStringLiteral("Удаление задачи")},
        {QStringLiteral("name"), QStringLiteral("Название пространства")},
        {QStringLiteral("sync_scope"), QStringLiteral("Режим синхронизации")},
        {QStringLiteral("replace"), QStringLiteral("Принятие состояния ежедневника")},
    };
    const QString fieldLabel = conflict.field.startsWith(QStringLiteral("attachment:"))
        ? QStringLiteral("Изображение") : fieldLabels.value(conflict.field, conflict.field);
    const auto entryValue = m_repository->entry(conflict.entityId);
    const auto spaceValue = m_repository->space(conflict.spaceId);
    QVariantList versions;
    for (const QString &operationId : conflict.operationIds) {
        const auto operation = m_sqliteRepository->operation(operationId);
        if (!operation)
            continue;
        Operation valueOperation = *operation;
        QSet<Id> visited;
        while (valueOperation.type == QStringLiteral("conflict.resolve") && !visited.contains(valueOperation.opId)) {
            visited.insert(valueOperation.opId);
            const auto selected = m_sqliteRepository->operation(
                valueOperation.payload.value(QStringLiteral("selected_op_id")).toString());
            if (!selected)
                break;
            valueOperation = *selected;
        }
        const QJsonValue value = CausalMerge::mutationValue(valueOperation);
        QString valueText;
        if (conflict.field == QStringLiteral("deleted_at"))
            valueText = value.isNull() ? QStringLiteral("Восстановить задачу") : QStringLiteral("Удалить задачу");
        else if (conflict.field == QStringLiteral("completed_at"))
            valueText = value.isNull() ? QStringLiteral("Не выполнено") : QStringLiteral("Выполнено");
        else if (value.isNull() || value.isUndefined())
            valueText = conflict.field == QStringLiteral("description") ? QStringLiteral("Без описания") : QStringLiteral("Пусто");
        else if (value.isObject()) {
            const QJsonObject object = value.toObject();
            const QString displayName = object.value(QStringLiteral("display_name")).toString();
            const QString sha256 = object.value(QStringLiteral("sha256")).toString();
            valueText = !displayName.isEmpty() ? displayName
                : !sha256.isEmpty() ? QStringLiteral("Изображение %1…").arg(sha256.left(12))
                : QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
        } else if (value.isDouble())
            valueText = QString::number(value.toDouble());
        else
            valueText = value.toVariant().toString();
        versions.push_back(QVariantMap{
            {QStringLiteral("operationId"), operation->opId},
            {QStringLiteral("deviceId"), operation->deviceId},
            {QStringLiteral("deviceName"), deviceDisplayName(operation->deviceId)},
            {QStringLiteral("createdAt"), formatDateTimeRu(operation->createdAt, QStringLiteral("d MMM yyyy, HH:mm:ss"))},
            {QStringLiteral("value"), value.toVariant()},
            {QStringLiteral("valueText"), valueText},
        });
    }
    return {
        {QStringLiteral("id"), conflict.id},
        {QStringLiteral("spaceId"), conflict.spaceId},
        {QStringLiteral("spaceName"), spaceValue ? spaceValue->name : QStringLiteral("Пространство")},
        {QStringLiteral("entryId"), conflict.entityId},
        {QStringLiteral("entryTitle"), entryValue ? entryValue->text : QStringLiteral("Задача %1…").arg(conflict.entityId.left(8))},
        {QStringLiteral("field"), conflict.field},
        {QStringLiteral("fieldLabel"), fieldLabel},
        {QStringLiteral("createdAt"), formatDateTimeRu(conflict.createdAt, QStringLiteral("d MMM yyyy, HH:mm"))},
        {QStringLiteral("resolved"), conflict.isResolved()},
        {QStringLiteral("versions"), versions},
    };
}

QVariantMap RepositoryAdapter::notificationMap(const Notification &notification) const
{
    return {
        {QStringLiteral("id"), notification.id},
        {QStringLiteral("title"), notification.title},
        {QStringLiteral("text"), notification.text},
        {QStringLiteral("kind"), notification.kind},
        {QStringLiteral("targetId"), notification.targetId},
        {QStringLiteral("read"), notification.read},
        {QStringLiteral("createdAt"), formatDateTimeRu(notification.createdAt, QStringLiteral("d MMM yyyy, HH:mm"))},
    };
}

QString RepositoryAdapter::deviceDisplayName(const Id &deviceId) const
{
    if (deviceId == m_currentDevice.id)
        return m_deviceName;
    if (m_sqliteRepository) {
        const auto device = m_sqliteRepository->synchronizationDevice(deviceId);
        if (device)
            return device->name;
    }
    return QStringLiteral("Устройство %1…").arg(deviceId.left(8));
}

bool RepositoryAdapter::resolveConflict(const QString &conflictId, const QString &selectedOperationId)
{
    if (!m_sqliteRepository)
        return apply(false, QStringLiteral("Конфликты доступны с локальным хранилищем SQLite."));
    QString error;
    return apply(m_sqliteRepository->resolveConflict(conflictId, selectedOperationId, &error), error);
}

void RepositoryAdapter::markNotificationRead(const QString &notificationId)
{
    if (notificationId.startsWith(QStringLiteral("conflict:"))) {
        const QString conflictId = notificationId.mid(QStringLiteral("conflict:").size());
        if (!m_readConflictIds.contains(conflictId)) {
            m_readConflictIds.insert(conflictId);
            saveReadConflicts();
            emit syncStateChanged();
        }
        return;
    }
    for (Notification &notification : m_notifications) {
        if (notification.id == notificationId && !notification.read) {
            notification.read = true;
            emit syncStateChanged();
            return;
        }
    }
}

void RepositoryAdapter::markAllNotificationsRead()
{
    for (Notification &notification : m_notifications)
        notification.read = true;
    if (m_sqliteRepository) {
        const QVector<Conflict> unresolved = m_sqliteRepository->conflicts(false);
        for (const Conflict &conflict : unresolved)
            m_readConflictIds.insert(conflict.id);
        saveReadConflicts();
    }
    emit syncStateChanged();
}

void RepositoryAdapter::saveReadConflicts() const
{
    QStringList ids;
    ids.reserve(m_readConflictIds.size());
    for (const QString &id : m_readConflictIds)
        ids.push_back(id);
    QSettings settings;
    settings.setValue(QStringLiteral("notifications/read_conflicts"), ids);
    settings.sync();
}

bool RepositoryAdapter::beginPairing()
{
    if (!m_syncNode)
        return apply(false, QStringLiteral("Сопряжение доступно при активной синхронизации."));
    QString error;
    const QString code = m_syncNode->beginPairing(&error);
    if (code.isEmpty())
        return apply(false, error);
    m_pairingCode = code;
    emit syncStateChanged();
    return apply(true, {});
}

void RepositoryAdapter::cancelPairing()
{
    if (m_syncNode)
        m_syncNode->cancelPairing();
    m_pairingCode.clear();
    emit syncStateChanged();
}

bool RepositoryAdapter::requestPairing(const QString &deviceId, const QString &code)
{
    if (!m_syncNode)
        return apply(false, QStringLiteral("Сопряжение доступно при активной синхронизации."));
    const QVector<DiscoveredPeer> peers = m_syncNode->discoveredPeers();
    for (const DiscoveredPeer &peer : peers) {
        if (peer.deviceId != deviceId)
            continue;
        const QString digits = normalizePairingCode(code);
        if (digits.size() != 8)
            return apply(false, QStringLiteral("Код сопряжения должен содержать 8 цифр."));
        QString error;
        return apply(m_syncNode->requestPairing(peer, digits, &error), error);
    }
    return apply(false, QStringLiteral("Устройство больше не доступно в локальной сети."));
}

bool RepositoryAdapter::confirmPairing(const QString &deviceId, bool accepted)
{
    if (!m_syncNode)
        return apply(false, QStringLiteral("Сопряжение доступно при активной синхронизации."));
    QString error;
    const bool success = m_syncNode->confirmPairing(deviceId, accepted, &error);
    refreshPairingRequests();
    return apply(success, error);
}

bool RepositoryAdapter::startNetwork()
{
    if (m_shuttingDown)
        return false;
    if (!m_syncNode)
        return apply(false, QStringLiteral("LAN-синхронизация недоступна."));
    m_networkRequested = true;
    if (m_syncNode->isRunning())
        return apply(true, {});
    QString error;
    if (!m_syncNode->start({}, &error)) {
        addNotification(QStringLiteral("error"), QStringLiteral("Сетевая синхронизация недоступна"),
            QStringLiteral("Локальные данные доступны. Проверьте поддержку TLS и доступ к локальной сети.\n%1").arg(error));
        return apply(false, error);
    }
    emit syncStateChanged();
    if (m_automaticSyncEnabled)
        scheduleAutomaticSync();
    return apply(true, {});
}

void RepositoryAdapter::shutdown()
{
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;
    m_applicationActive = false;
    m_autoSyncTimer.stop();
    m_activeSyncTimer.stop();
    if (m_syncNode)
        m_syncNode->stop();
    m_activeSynchronizations.clear();
    m_diarySnapshotOffer.clear();
    emit syncStateChanged();
    emit diarySnapshotOfferChanged();
}

void RepositoryAdapter::saveWindowSize(int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
    m_windowWidth = width;
    m_windowHeight = height;
    QSettings settings;
    settings.setValue(QStringLiteral("window/width"), m_windowWidth);
    settings.setValue(QStringLiteral("window/height"), m_windowHeight);
    settings.sync();
}

bool RepositoryAdapter::startSynchronization(const Id &deviceId, bool automatic)
{
    if (!m_syncNode)
        return automatic ? false : apply(false, QStringLiteral("Синхронизация недоступна."));
    if (m_activeSynchronizations.contains(deviceId))
        return true;
    const QVector<DiscoveredPeer> peers = m_syncNode->discoveredPeers();
    for (const DiscoveredPeer &peer : peers) {
        if (peer.deviceId != deviceId)
            continue;
        QString error;
        if (!m_syncNode->synchronizeWith(peer, &error))
            return automatic ? false : apply(false, error);
        m_activeSynchronizations.insert(deviceId);
        m_transferDescription.clear();
        emit syncStateChanged();
        return true;
    }
    return automatic ? false : apply(false, QStringLiteral("Устройство сейчас не в сети. Изменения сохранены локально."));
}

bool RepositoryAdapter::synchronizeDevice(const QString &deviceId)
{
    return startSynchronization(deviceId, false);
}

bool RepositoryAdapter::requestDiarySnapshot(const QString &deviceId)
{
    if (!m_syncNode || !m_sqliteRepository)
        return apply(false, QStringLiteral("Принятие изменений доступно при активной синхронизации."));
    if (!m_diarySnapshotOffer.isEmpty())
        return apply(false, QStringLiteral("Сначала завершите текущее принятие изменений."));
    const QVector<DiscoveredPeer> peers = m_syncNode->discoveredPeers();
    for (const DiscoveredPeer &peer : peers) {
        if (peer.deviceId != deviceId)
            continue;
        QString error;
        if (!m_syncNode->requestDiarySnapshot(peer, &error))
            return apply(false, error);
        m_activeSynchronizations.insert(deviceId);
        m_transferDescription.clear();
        emit syncStateChanged();
        return apply(true, {});
    }
    return apply(false, QStringLiteral("Устройство сейчас не в сети. Повторите запрос после его появления."));
}

bool RepositoryAdapter::acceptDiarySnapshot(bool createBackup)
{
    if (!m_syncNode || m_diarySnapshotOffer.isEmpty())
        return apply(false, QStringLiteral("Предложение изменений больше не доступно."));
    const QString deviceId = m_diarySnapshotOffer.value(QStringLiteral("deviceId")).toString();
    QString error;
    return apply(m_syncNode->completeDiarySnapshot(deviceId, true, createBackup, &error), error);
}

void RepositoryAdapter::cancelDiarySnapshot()
{
    if (!m_syncNode || m_diarySnapshotOffer.isEmpty())
        return;
    const QString deviceId = m_diarySnapshotOffer.value(QStringLiteral("deviceId")).toString();
    QString error;
    apply(m_syncNode->completeDiarySnapshot(deviceId, false, false, &error), error);
}

bool RepositoryAdapter::synchronizeAll()
{
    if (!m_syncNode)
        return apply(false, QStringLiteral("Синхронизация недоступна."));
    bool started = false;
    const QVector<DiscoveredPeer> peers = m_syncNode->discoveredPeers();
    for (const DiscoveredPeer &peer : peers) {
        const auto device = m_sqliteRepository->synchronizationDevice(peer.deviceId);
        if (device)
            started = startSynchronization(peer.deviceId, false) || started;
    }
    if (!started)
        return apply(false, QStringLiteral("Нет доступных сопряжённых устройств. Изменения сохранены локально."));
    return apply(true, {});
}

bool RepositoryAdapter::renameDevice(const QString &deviceId, const QString &name)
{
    if (deviceId == m_currentDevice.id) {
        if (name.trimmed().isEmpty())
            return apply(false, QStringLiteral("Название устройства не должно быть пустым."));
        setDeviceName(name);
        return apply(true, {});
    }
    return apply(false, QStringLiteral("Имя другого устройства может изменить только само это устройство."));
}

bool RepositoryAdapter::removeDevice(const QString &deviceId)
{
    if (deviceId == m_currentDevice.id)
        return apply(false, QStringLiteral("Текущее устройство нельзя удалить из списка синхронизации."));
    if (!m_syncNode)
        return apply(false, QStringLiteral("Управление сопряжёнными устройствами доступно после подключения синхронизации."));
    QString error;
    return apply(m_syncNode->removeDevice(deviceId, &error), error);
}

void RepositoryAdapter::configureSync(bool automaticSync)
{
    m_automaticSyncEnabled = automaticSync;
    m_autoSyncTimer.setSingleShot(true);
    connect(&m_autoSyncTimer, &QTimer::timeout, this, &RepositoryAdapter::runAutomaticSync);
    m_activeSyncTimer.setInterval(60000);
    connect(&m_activeSyncTimer, &QTimer::timeout, this, [this] { scheduleAutomaticSync(); });
    if (!m_syncNode)
        return;

    connect(m_syncNode, &LanSyncNode::discoveredPeersChanged, this, [this] {
        refreshSyncState();
        scheduleAutomaticSync();
    });
    connect(m_syncNode, &LanSyncNode::pairedDevicesChanged, this, [this] {
        refreshSyncState();
    });
    connect(m_syncNode, &LanSyncNode::pairingRequestsChanged,
        this, &RepositoryAdapter::refreshPairingRequests);
    connect(m_syncNode, &LanSyncNode::pairingFinished, this,
        [this](const QString &deviceId, const QString &errorMessage) {
            m_pairingCode = m_syncNode->pairingCode();
            if (m_diarySnapshotOffer.value(QStringLiteral("deviceId")).toString() == deviceId) {
                m_diarySnapshotOffer.clear();
                emit diarySnapshotOfferChanged();
            }
            const bool paired = m_sqliteRepository
                && m_sqliteRepository->synchronizationDevice(deviceId).has_value();
            if (errorMessage.isEmpty() && paired) {
                m_currentDevice.ownerId = m_sqliteRepository->authorId();
                addNotification(QStringLiteral("pairing"), QStringLiteral("Устройство сопряжено"),
                    QStringLiteral("%1 теперь может обмениваться изменениями в локальной сети.")
                        .arg(deviceDisplayName(deviceId)), deviceId);
                scheduleAutomaticSync();
            } else if (!errorMessage.isEmpty()) {
                addNotification(QStringLiteral("error"), QStringLiteral("Ошибка сопряжения"),
                    QStringLiteral("Проверьте код и повторите попытку.\n%1").arg(errorMessage), deviceId);
            }
            emit syncStateChanged();
        });
    connect(m_syncNode, &LanSyncNode::synchronizationStarted, this, [this](const QString &deviceId) {
        m_activeSynchronizations.insert(deviceId);
        emit syncStateChanged();
    });
    connect(m_syncNode, &LanSyncNode::deviceRevoked, this,
        [this](const QString &deviceId, const QString &deviceName) {
            m_revokedDuringSync.insert(deviceId);
            addNotification(QStringLiteral("revoked"), QStringLiteral("Сопряжение отозвано"),
                QStringLiteral("%1 удалил это устройство из сопряжённых. Автоматическая синхронизация с ним остановлена; задачи сохранены. Для повторного обмена выполните сопряжение по новому коду.")
                    .arg(deviceName), deviceId);
        });
    connect(m_syncNode, &LanSyncNode::diarySnapshotOffered, this,
        [this](const QString &deviceId, const QString &deviceName, const QJsonObject &snapshot) {
            const bool pairing = snapshot.value(QStringLiteral("spaces")).isArray();
            int entryCount = 0;
            const QJsonArray spaces = snapshot.value(QStringLiteral("spaces")).toArray();
            for (const QJsonValue &space : spaces)
                entryCount += space.toObject().value(QStringLiteral("entries")).toArray().size();
            if (!pairing)
                entryCount = snapshot.value(QStringLiteral("entries")).toArray().size();
            m_diarySnapshotOffer = QVariantMap{
                {QStringLiteral("deviceId"), deviceId},
                {QStringLiteral("deviceName"), deviceName},
                {QStringLiteral("entryCount"), entryCount},
                {QStringLiteral("spaceCount"), spaces.size()},
                {QStringLiteral("pairing"), pairing},
            };
            emit diarySnapshotOfferChanged();
        });
    connect(m_syncNode, &LanSyncNode::synchronizationFinished, this,
        [this](const QString &deviceId, const QString &errorMessage) {
            if (!m_syncNode->hasActiveSession(deviceId))
                m_activeSynchronizations.remove(deviceId);
            if (m_diarySnapshotOffer.value(QStringLiteral("deviceId")).toString() == deviceId) {
                m_diarySnapshotOffer.clear();
                emit diarySnapshotOfferChanged();
            }
            m_transferDescription.clear();
            bumpRevision();
            if (!errorMessage.isEmpty() && !m_revokedDuringSync.contains(deviceId)) {
                addNotification(QStringLiteral("error"), QStringLiteral("Ошибка синхронизации"),
                    QStringLiteral("%1: %2").arg(deviceDisplayName(deviceId), errorMessage), deviceId);
            }
            if (m_revokedDuringSync.contains(deviceId))
                m_autoSyncTimer.stop();
            else
                scheduleAutomaticSync(true, errorMessage.isEmpty() ? 1500 : 15000);
            m_revokedDuringSync.remove(deviceId);
            emit syncStateChanged();
        });
    connect(m_syncNode, &LanSyncNode::blobTransferProgress, this,
        [this](const QString &, qint64 receivedBytes, qint64 totalBytes) {
            if (totalBytes <= 0)
                return;
            m_transferDescription = QStringLiteral("Передача изображения: %1 / %2 МБ")
                .arg(receivedBytes / 1048576.0, 0, 'f', 1)
                .arg(totalBytes / 1048576.0, 0, 'f', 1);
            if (receivedBytes == totalBytes)
                bumpRevision();
            emit syncStateChanged();
        });

    if (auto *application = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        m_applicationActive = application->applicationState() == Qt::ApplicationActive;
        connect(application, &QGuiApplication::applicationStateChanged, this,
            [this](Qt::ApplicationState state) {
                if (m_shuttingDown)
                    return;
                m_applicationActive = state == Qt::ApplicationActive;
                if (m_applicationActive) {
#if defined(Q_OS_ANDROID)
                    if (m_networkRequested && m_syncNode && !m_syncNode->isRunning())
                        startNetwork();
#endif
                    if (m_automaticSyncEnabled)
                        m_activeSyncTimer.start();
                    scheduleAutomaticSync();
                    return;
                }
                m_autoSyncTimer.stop();
#if defined(Q_OS_ANDROID)
                if (state == Qt::ApplicationSuspended) {
                    m_activeSyncTimer.stop();
                    if (m_syncNode)
                        m_syncNode->stop();
                    m_activeSynchronizations.clear();
                    emit syncStateChanged();
                }
#endif
            });
    }
    if (automaticSync) {
        m_activeSyncTimer.start();
        scheduleAutomaticSync();
    }
}

void RepositoryAdapter::refreshSyncState()
{
    emit syncStateChanged();
}

void RepositoryAdapter::refreshPairingRequests()
{
    if (!m_syncNode)
        return;
    m_pairingCode = m_syncNode->pairingCode();
    QSet<QString> currentRequests;
    const QVector<PairingRequest> requests = m_syncNode->pendingPairingRequests();
    for (const PairingRequest &request : requests) {
        currentRequests.insert(request.deviceId);
        if (m_knownPairingRequests.contains(request.deviceId))
            continue;
        addNotification(QStringLiteral("pairing"), QStringLiteral("Запрос на сопряжение"),
            QStringLiteral("%1 (%2) просит подтверждение на экране «Устройства».")
                .arg(request.deviceName, request.address.toString()), request.deviceId);
    }
    m_knownPairingRequests = currentRequests;
    emit syncStateChanged();
}

void RepositoryAdapter::addNotification(
    const QString &kind, const QString &title, const QString &text, const QString &targetId)
{
    Notification notification;
    notification.id = createId();
    notification.kind = kind;
    notification.title = title;
    notification.text = text;
    notification.targetId = targetId;
    notification.createdAt = QDateTime::currentDateTimeUtc();
    m_notifications.push_back(notification);
    if (m_notifications.size() > 100)
        m_notifications.removeFirst();
    emit syncStateChanged();
}

bool RepositoryAdapter::hasPendingSynchronization() const
{
    if (!m_syncNode)
        return false;
    const QVector<DiscoveredPeer> peers = m_syncNode->discoveredPeers();
    return std::any_of(peers.cbegin(), peers.cend(), [this](const DiscoveredPeer &peer) {
        const auto device = m_sqliteRepository->synchronizationDevice(peer.deviceId);
        return device && device->hasPendingChanges;
    });
}

void RepositoryAdapter::scheduleAutomaticSync(bool onlyWhenPending, int delayMs)
{
    if (m_shuttingDown || !m_automaticSyncEnabled || !m_syncNode || !m_applicationActive || !m_syncNode->isRunning())
        return;
    if (onlyWhenPending && !hasPendingSynchronization())
        return;
    m_autoSyncTimer.start(delayMs);
}

void RepositoryAdapter::runAutomaticSync()
{
    if (m_shuttingDown || !m_syncNode || !m_applicationActive || !m_syncNode->isRunning() || synchronizing())
        return;
    QVector<Id> candidates;
    const QVector<DiscoveredPeer> peers = m_syncNode->discoveredPeers();
    for (const DiscoveredPeer &peer : peers) {
        const auto device = m_sqliteRepository->synchronizationDevice(peer.deviceId);
        if (device && !m_activeSynchronizations.contains(peer.deviceId))
            candidates.push_back(peer.deviceId);
    }
    for (const Id &deviceId : candidates)
        (void)startSynchronization(deviceId, true);
}

QVariantMap RepositoryAdapter::entryMap(const Entry &entry)
{
    return {
        {QStringLiteral("id"), entry.id},
        {QStringLiteral("spaceId"), entry.spaceId},
        {QStringLiteral("parentId"), entry.parentId.isNull() ? QVariant() : QVariant(entry.parentId)},
        {QStringLiteral("kind"), entry.kind == Entry::Kind::Task ? QStringLiteral("task") : QStringLiteral("point")},
        {QStringLiteral("text"), entry.text},
        {QStringLiteral("description"), entry.description.isNull() ? QVariant() : QVariant(entry.description)},
        {QStringLiteral("date"), entry.date.toString(Qt::ISODate)},
        {QStringLiteral("time"), entry.time.isNull() ? QVariant() : QVariant(entry.time.toString(QStringLiteral("HH:mm")))},
        {QStringLiteral("position"), entry.position},
        {QStringLiteral("completed"), entry.isCompleted()},
        {QStringLiteral("topLevel"), entry.isTopLevel()},
        {QStringLiteral("createdAt"), entry.createdAt.toLocalTime().toString(Qt::ISODate)},
    };
}

QVariantMap RepositoryAdapter::spaceMap(const Space &space)
{
    return {
        {QStringLiteral("id"), space.id},
        {QStringLiteral("name"), space.name},
        {QStringLiteral("kind"), space.kind == Space::Kind::Diary ? QStringLiteral("diary") : QStringLiteral("category")},
        {QStringLiteral("syncScope"), space.syncScope == Space::SyncScope::LocalOnly
                ? QStringLiteral("local_only") : QStringLiteral("user_devices")},
    };
}

QVariantMap RepositoryAdapter::summaryMap(const DaySummary &summary)
{
    return {
        {QStringLiteral("date"), summary.date.toString(Qt::ISODate)},
        {QStringLiteral("total"), summary.total},
        {QStringLiteral("completed"), summary.completed},
    };
}

bool RepositoryAdapter::apply(bool success, const QString &error)
{
    const QString message = success ? QString() : error;
    if (m_lastError != message) {
        m_lastError = message;
        emit lastErrorChanged();
    }
    return success;
}

bool RepositoryAdapter::updateEffectiveDark()
{
    const Qt::ColorScheme scheme = querySystemColorScheme();
    const bool dark = m_themeMode == QLatin1String("dark")
        || (m_themeMode == QLatin1String("system") && scheme == Qt::ColorScheme::Dark);
    if (m_accentColor == QStringLiteral("#ffffff") || m_accentColor == QStringLiteral("#000000")) {
        const QString replacement = dark ? QStringLiteral("#ffffff") : QStringLiteral("#000000");
        if (m_accentColor != replacement) {
            m_accentColor = replacement;
            QSettings settings;
            settings.setValue(QStringLiteral("appearance/accent_color"), m_accentColor);
            settings.sync();
        }
    }
    if (m_effectiveDark == dark)
        return false;
    m_effectiveDark = dark;
    return true;
}

void RepositoryAdapter::bumpRevision()
{
    ++m_revision;
    emit revisionChanged();
}

} // namespace ThatDoIt
