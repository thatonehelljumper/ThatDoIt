#pragma once

#include "core/Id.h"

#include <QDateTime>
#include <QObject>

namespace ThatDoIt {

struct Space
{
    Q_GADGET
    Q_PROPERTY(Id id MEMBER id)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(Kind kind MEMBER kind)
    Q_PROPERTY(SyncScope syncScope MEMBER syncScope)
    Q_PROPERTY(QDateTime createdAt MEMBER createdAt)
    Q_PROPERTY(QDateTime deletedAt MEMBER deletedAt)

public:
    enum class Kind {
        Diary,
        Category,
    };
    Q_ENUM(Kind)

    enum class SyncScope {
        LocalOnly,
        UserDevices,
    };
    Q_ENUM(SyncScope)

    Id id;
    QString name;
    Kind kind = Kind::Category;
    SyncScope syncScope = SyncScope::UserDevices;
    QDateTime createdAt;
    // Null for an active space. Explicit category deletion writes a tombstone.
    QDateTime deletedAt;
};

} // namespace ThatDoIt
