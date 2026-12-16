#pragma once

#include "core/Id.h"

#include <QDateTime>
#include <QObject>
#include <QStringList>

namespace ThatDoIt {

struct Conflict
{
    Q_GADGET
    Q_PROPERTY(Id id MEMBER id)
    Q_PROPERTY(Id spaceId MEMBER spaceId)
    Q_PROPERTY(Id entityId MEMBER entityId)
    Q_PROPERTY(QString field MEMBER field)
    Q_PROPERTY(QStringList operationIds MEMBER operationIds)
    Q_PROPERTY(QDateTime createdAt MEMBER createdAt)
    Q_PROPERTY(Id resolutionOperationId MEMBER resolutionOperationId)
    Q_PROPERTY(bool resolved READ isResolved)

public:
    Id id;
    Id spaceId;
    Id entityId;
    QString field;
    // At least two concurrent operations; their payload values remain in the log.
    QStringList operationIds;
    QDateTime createdAt;
    // Null until a new conflict.resolve operation is recorded.
    Id resolutionOperationId;

    [[nodiscard]] bool isResolved() const { return !resolutionOperationId.isNull(); }
};

} // namespace ThatDoIt
