#include "ui/RepositoryAdapter.h"

#include "core/Validation.h"

#include <QDateTime>

namespace ThatDoIt {

RepositoryAdapter::RepositoryAdapter(
    IAppRepository *repository, QString applicationVersion, QObject *parent)
    : QObject(parent)
    , m_repository(repository)
    , m_applicationVersion(std::move(applicationVersion))
{
    Q_ASSERT(m_repository);
    connect(m_repository, &IAppRepository::spacesChanged, this, &RepositoryAdapter::bumpRevision);
    connect(m_repository, &IAppRepository::entriesChanged, this, [this](const QString &, const QDate &) {
        bumpRevision();
    });

    m_notifications = {
        {createId(), QStringLiteral("Синхронизация не подключена"),
            QStringLiteral("Это демонстрационное уведомление. Сетевой обмен будет добавлен на следующем этапе."),
            QStringLiteral("info"), false},
        {createId(), QStringLiteral("Проверьте макет на телефоне"),
            QStringLiteral("На узком экране навигация, история и задача открываются отдельными панелями."),
            QStringLiteral("info"), false},
    };

    Device current;
    current.id = createId();
    current.ownerId = createId();
    current.name = m_deviceName;
    current.platform = Device::Platform::Windows;
    current.lastSeenAt = QDateTime::currentDateTimeUtc();
    current.lastSyncedAt = QDateTime();
    m_devices.push_back(current);

    Device phone;
    phone.id = createId();
    phone.ownerId = current.ownerId;
    phone.name = QStringLiteral("Телефон Android");
    phone.platform = Device::Platform::Android;
    phone.lastSeenAt = current.lastSeenAt.addDays(-2);
    phone.lastSyncedAt = QDateTime();
    phone.hasPendingChanges = true;
    m_devices.push_back(phone);
}

QVariantList RepositoryAdapter::notifications() const
{
    QVariantList result;
    for (const MockNotification &notification : m_notifications) {
        result.push_back(QVariantMap{
            {QStringLiteral("id"), notification.id},
            {QStringLiteral("title"), notification.title},
            {QStringLiteral("text"), notification.text},
            {QStringLiteral("kind"), notification.kind},
            {QStringLiteral("read"), notification.read},
        });
    }
    return result;
}

QVariantList RepositoryAdapter::devices() const
{
    QVariantList result;
    for (const Device &device : m_devices) {
        QString platform = QStringLiteral("Другое");
        if (device.platform == Device::Platform::Windows)
            platform = QStringLiteral("Windows");
        else if (device.platform == Device::Platform::Android)
            platform = QStringLiteral("Android");
        result.push_back(QVariantMap{
            {QStringLiteral("id"), device.id},
            {QStringLiteral("name"), device.name},
            {QStringLiteral("platform"), platform},
            {QStringLiteral("current"), device.id == m_devices.first().id},
            {QStringLiteral("available"), device.id == m_devices.first().id && !device.revoked},
            {QStringLiteral("lastSeen"), device.lastSeenAt.isValid()
                    ? device.lastSeenAt.toLocalTime().toString(QStringLiteral("d MMM yyyy, HH:mm"))
                    : QStringLiteral("Никогда")},
            {QStringLiteral("lastSync"), device.lastSyncedAt.isValid()
                    ? device.lastSyncedAt.toLocalTime().toString(QStringLiteral("d MMM yyyy, HH:mm"))
                    : QStringLiteral("Ещё не было")},
            {QStringLiteral("pending"), device.hasPendingChanges},
            {QStringLiteral("revoked"), device.revoked},
        });
    }
    return result;
}

int RepositoryAdapter::unreadNotifications() const
{
    int result = 0;
    for (const MockNotification &notification : m_notifications) {
        if (!notification.read)
            ++result;
    }
    return result;
}

void RepositoryAdapter::setProfileName(const QString &value)
{
    const QString cleaned = value.trimmed();
    if (cleaned.isEmpty() || cleaned == m_profileName)
        return;
    m_profileName = cleaned;
    emit settingsChanged();
}

void RepositoryAdapter::setDeviceName(const QString &value)
{
    const QString cleaned = value.trimmed();
    if (cleaned.isEmpty() || cleaned == m_deviceName)
        return;
    m_deviceName = cleaned;
    if (!m_devices.isEmpty())
        m_devices[0].name = cleaned;
    emit settingsChanged();
    emit mockStateChanged();
}

void RepositoryAdapter::setShowCompleted(bool value)
{
    if (m_showCompleted == value)
        return;
    m_showCompleted = value;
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

QVariantList RepositoryAdapter::history(const QString &spaceId, const QString &beforeDateIso, int limit) const
{
    QVariantList result;
    const QVector<DaySummary> values = m_repository->history(
        spaceId, QDate::fromString(beforeDateIso, Qt::ISODate), limit);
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

QString RepositoryAdapter::createSpace(const QString &name)
{
    Space space;
    space.id = createId();
    space.name = name.trimmed();
    space.kind = Space::Kind::Category;
    space.syncScope = Space::SyncScope::UserDevices;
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
        entry.time = QTime::fromString(time, QStringLiteral("HH:mm"));
        if (!entry.time.isValid()) {
            apply(false, QStringLiteral("Время указывается в формате ЧЧ:мм."));
            return {};
        }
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
        return apply(false, QStringLiteral("Эту запись нельзя переместить."));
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

void RepositoryAdapter::markNotificationRead(const QString &notificationId)
{
    for (MockNotification &notification : m_notifications) {
        if (notification.id == notificationId && !notification.read) {
            notification.read = true;
            emit mockStateChanged();
            return;
        }
    }
}

void RepositoryAdapter::markAllNotificationsRead()
{
    bool changed = false;
    for (MockNotification &notification : m_notifications) {
        if (!notification.read) {
            notification.read = true;
            changed = true;
        }
    }
    if (changed)
        emit mockStateChanged();
}

bool RepositoryAdapter::renameDevice(const QString &deviceId, const QString &name)
{
    if (name.trimmed().isEmpty())
        return apply(false, QStringLiteral("Название устройства не должно быть пустым."));
    for (Device &device : m_devices) {
        if (device.id == deviceId) {
            device.name = name.trimmed();
            if (device.id == m_devices.first().id)
                m_deviceName = device.name;
            emit mockStateChanged();
            emit settingsChanged();
            return apply(true, {});
        }
    }
    return apply(false, QStringLiteral("Устройство не найдено."));
}

bool RepositoryAdapter::revokeDevice(const QString &deviceId)
{
    if (!m_devices.isEmpty() && deviceId == m_devices.first().id)
        return apply(false, QStringLiteral("Текущее устройство нельзя отозвать."));
    for (Device &device : m_devices) {
        if (device.id == deviceId) {
            device.revoked = true;
            emit mockStateChanged();
            return apply(true, {});
        }
    }
    return apply(false, QStringLiteral("Устройство не найдено."));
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

void RepositoryAdapter::bumpRevision()
{
    ++m_revision;
    emit revisionChanged();
}

} // namespace ThatDoIt
