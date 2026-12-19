#include "core/Validation.h"

#include "core/AttachmentPolicy.h"

#include <QSet>

namespace ThatDoIt {
namespace {

bool accept(QString *errorMessage)
{
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool reject(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

bool validNullableDateTime(const QDateTime &value)
{
    return value.isNull() || value.isValid();
}

bool validNullableTime(const QTime &value)
{
    return value.isNull() || value.isValid();
}

} // namespace

bool validate(const Space &space, QString *errorMessage)
{
    if (!isValidId(space.id))
        return reject(errorMessage, QStringLiteral("Space.id must be a non-nil UUID."));
    if (space.name.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Space.name must not be empty."));
    if (space.kind != Space::Kind::Diary && space.kind != Space::Kind::Category)
        return reject(errorMessage, QStringLiteral("Space.kind is unknown."));
    if (space.syncScope != Space::SyncScope::LocalOnly
        && space.syncScope != Space::SyncScope::UserDevices) {
        return reject(errorMessage, QStringLiteral("Space.syncScope is unknown."));
    }
    if (!space.createdAt.isValid())
        return reject(errorMessage, QStringLiteral("Space.createdAt must be valid."));
    if (!validNullableDateTime(space.deletedAt))
        return reject(errorMessage, QStringLiteral("Space.deletedAt must be null or valid."));
    return accept(errorMessage);
}

bool validate(const Entry &entry, QString *errorMessage)
{
    if (!isValidId(entry.id))
        return reject(errorMessage, QStringLiteral("Entry.id must be a non-nil UUID."));
    if (!isValidId(entry.spaceId))
        return reject(errorMessage, QStringLiteral("Entry.spaceId must be a non-nil UUID."));
    if (!entry.parentId.isNull() && !isValidId(entry.parentId))
        return reject(errorMessage, QStringLiteral("Entry.parentId must be null or a non-nil UUID."));
    if (entry.parentId == entry.id)
        return reject(errorMessage, QStringLiteral("Entry cannot be its own parent."));
    if (entry.kind != Entry::Kind::Point && entry.kind != Entry::Kind::Task)
        return reject(errorMessage, QStringLiteral("Entry.kind must be Point or Task."));
    if (entry.text.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Entry.text must not be empty."));
    if (!entry.date.isValid())
        return reject(errorMessage, QStringLiteral("Entry.date must be valid."));
    if (entry.position < 0)
        return reject(errorMessage, QStringLiteral("Entry.position must not be negative."));
    if (!validNullableTime(entry.time))
        return reject(errorMessage, QStringLiteral("Entry.time must be null or valid."));
    if (!validNullableDateTime(entry.completedAt))
        return reject(errorMessage, QStringLiteral("Entry.completedAt must be null or valid."));
    if (!entry.createdAt.isValid())
        return reject(errorMessage, QStringLiteral("Entry.createdAt must be valid."));
    if (entry.kind == Entry::Kind::Point
        && (!entry.description.isNull() || !entry.time.isNull())) {
        return reject(errorMessage, QStringLiteral("A point has neither description nor time."));
    }
    if (!entry.parentId.isNull() && (!entry.description.isNull() || !entry.time.isNull())) {
        return reject(errorMessage, QStringLiteral("A child entry contains only text and completion state."));
    }
    return accept(errorMessage);
}

bool validate(const AttachmentMetadata &attachment, QString *errorMessage)
{
    if (!AttachmentPolicy::isValidSha256(attachment.sha256)) {
        return reject(errorMessage, QStringLiteral("Attachment SHA-256 must be 64 lowercase hexadecimal characters."));
    }
    if (attachment.size <= 0)
        return reject(errorMessage, QStringLiteral("Attachment.size must be positive."));
    if (attachment.size > AttachmentPolicy::MaximumImageBytes)
        return reject(errorMessage, QStringLiteral("Attachment.size exceeds the 20 MiB image limit."));
    if (!AttachmentPolicy::supportedImageMimeTypes().contains(attachment.mimeType))
        return reject(errorMessage, QStringLiteral("Attachment.mimeType must be PNG, JPEG, GIF or WebP."));
    if (attachment.displayName.trimmed().isEmpty()
        || attachment.displayName != attachment.displayName.trimmed()
        || attachment.displayName == QStringLiteral(".")
        || attachment.displayName == QStringLiteral("..")
        || attachment.displayName.endsWith(QLatin1Char('.'))) {
        return reject(errorMessage, QStringLiteral("Attachment.displayName is not a safe display name."));
    }
    const QString forbidden = QStringLiteral("<>:\"/\\|?*");
    for (const QChar character : attachment.displayName) {
        if (!character.isPrint() || forbidden.contains(character)) {
            return reject(errorMessage, QStringLiteral("Attachment.displayName contains an unsafe character."));
        }
    }
    return accept(errorMessage);
}

bool validate(const Operation &operation, QString *errorMessage)
{
    if (!isValidId(operation.opId))
        return reject(errorMessage, QStringLiteral("Operation.opId must be a non-nil UUID."));
    if (operation.schemaVersion == 0)
        return reject(errorMessage, QStringLiteral("Operation.schemaVersion must be positive."));
    if (!isValidId(operation.deviceId))
        return reject(errorMessage, QStringLiteral("Operation.deviceId must be a non-nil UUID."));
    if (operation.sequence == 0)
        return reject(errorMessage, QStringLiteral("Operation.sequence starts at 1."));
    if (!isValidId(operation.authorId))
        return reject(errorMessage, QStringLiteral("Operation.authorId must be a non-nil UUID."));
    if (!isValidId(operation.spaceId))
        return reject(errorMessage, QStringLiteral("Operation.spaceId must be a non-nil UUID."));
    if (!isValidId(operation.entityId))
        return reject(errorMessage, QStringLiteral("Operation.entityId must be a non-nil UUID."));
    if (operation.type.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Operation.type must not be empty."));
    for (auto it = operation.causalState.cbegin(); it != operation.causalState.cend(); ++it) {
        if (!isValidId(it.key()) || it.value() == 0) {
            return reject(errorMessage, QStringLiteral("Operation.causalState contains an invalid device or sequence."));
        }
    }
    if (!operation.createdAt.isValid())
        return reject(errorMessage, QStringLiteral("Operation.createdAt must be valid."));
    return accept(errorMessage);
}

bool validate(const Device &device, QString *errorMessage)
{
    if (!isValidId(device.id))
        return reject(errorMessage, QStringLiteral("Device.id must be a non-nil UUID."));
    if (!isValidId(device.ownerId))
        return reject(errorMessage, QStringLiteral("Device.ownerId must be a non-nil UUID."));
    if (device.name.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Device.name must not be empty."));
    switch (device.platform) {
    case Device::Platform::Unknown:
    case Device::Platform::Windows:
    case Device::Platform::Android:
    case Device::Platform::Other:
        break;
    default:
        return reject(errorMessage, QStringLiteral("Device.platform is unknown."));
    }
    if (!validNullableDateTime(device.lastSeenAt) || !validNullableDateTime(device.lastSyncedAt))
        return reject(errorMessage, QStringLiteral("Device timestamps must be null or valid."));
    return accept(errorMessage);
}

bool validate(const Conflict &conflict, QString *errorMessage)
{
    if (!isValidId(conflict.id))
        return reject(errorMessage, QStringLiteral("Conflict.id must be a non-nil UUID."));
    if (!isValidId(conflict.spaceId) || !isValidId(conflict.entityId))
        return reject(errorMessage, QStringLiteral("Conflict spaceId and entityId must be non-nil UUIDs."));
    if (conflict.field.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Conflict.field must not be empty."));
    if (conflict.operationIds.size() < 2)
        return reject(errorMessage, QStringLiteral("Conflict requires at least two operations."));
    const QSet<QString> uniqueIds(conflict.operationIds.cbegin(), conflict.operationIds.cend());
    if (uniqueIds.size() != conflict.operationIds.size())
        return reject(errorMessage, QStringLiteral("Conflict.operationIds must be unique."));
    for (const QString &operationId : conflict.operationIds) {
        if (!isValidId(operationId))
            return reject(errorMessage, QStringLiteral("Conflict.operationIds must contain non-nil UUIDs."));
    }
    if (!conflict.createdAt.isValid())
        return reject(errorMessage, QStringLiteral("Conflict.createdAt must be valid."));
    if (!conflict.resolutionOperationId.isNull()) {
        if (!isValidId(conflict.resolutionOperationId) || uniqueIds.contains(conflict.resolutionOperationId)) {
            return reject(errorMessage, QStringLiteral("Conflict resolution must reference a new valid operation."));
        }
    }
    return accept(errorMessage);
}

} // namespace ThatDoIt
