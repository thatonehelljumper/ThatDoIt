#pragma once

#include "core/Id.h"

#include <QDateTime>
#include <QJsonObject>
#include <QMap>
#include <QObject>

namespace ThatDoIt {

struct Operation
{
    Q_GADGET
    Q_PROPERTY(Id opId MEMBER opId)
    Q_PROPERTY(quint32 schemaVersion MEMBER schemaVersion)
    Q_PROPERTY(Id deviceId MEMBER deviceId)
    Q_PROPERTY(Sequence sequence MEMBER sequence)
    Q_PROPERTY(Id authorId MEMBER authorId)
    Q_PROPERTY(Id spaceId MEMBER spaceId)
    Q_PROPERTY(Id entityId MEMBER entityId)
    Q_PROPERTY(QString type MEMBER type)
    Q_PROPERTY(QJsonObject payload MEMBER payload)
    Q_PROPERTY(QDateTime createdAt MEMBER createdAt)

public:
    using Sequence = quint64;
    using CausalState = QMap<Id, Sequence>;

    static constexpr quint32 CurrentSchemaVersion = 1;

    Id opId;
    quint32 schemaVersion = CurrentSchemaVersion;
    Id deviceId;
    // Starts at 1 and is strictly consecutive for each deviceId.
    Sequence sequence = 0;
    Id authorId;
    Id spaceId;
    Id entityId;
    // Stable protocol name, for example "entry.set_text".
    QString type;
    QJsonObject payload;
    CausalState causalState;
    // Display/metadata time only; never a conflict winner or revision counter.
    QDateTime createdAt;
};

} // namespace ThatDoIt
