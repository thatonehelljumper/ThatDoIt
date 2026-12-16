#pragma once

#include "core/Id.h"

#include <QDateTime>
#include <QObject>

namespace ThatDoIt {

struct Device
{
    Q_GADGET
    Q_PROPERTY(Id id MEMBER id)
    Q_PROPERTY(Id ownerId MEMBER ownerId)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(Platform platform MEMBER platform)
    Q_PROPERTY(QDateTime lastSeenAt MEMBER lastSeenAt)
    Q_PROPERTY(QDateTime lastSyncedAt MEMBER lastSyncedAt)
    Q_PROPERTY(bool hasPendingChanges MEMBER hasPendingChanges)
    Q_PROPERTY(bool revoked MEMBER revoked)

public:
    enum class Platform {
        Unknown,
        Windows,
        Android,
        Other,
    };
    Q_ENUM(Platform)

    Id id;
    Id ownerId;
    QString name;
    Platform platform = Platform::Unknown;
    QDateTime lastSeenAt;
    QDateTime lastSyncedAt;
    bool hasPendingChanges = false;
    bool revoked = false;
};

} // namespace ThatDoIt
