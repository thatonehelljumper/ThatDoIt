#pragma once

#include "core/Operation.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QVector>
#include <optional>

namespace ThatDoIt {

struct SequenceRange
{
    Operation::Sequence first = 1;
    Operation::Sequence last = 0;

    [[nodiscard]] bool isEmpty() const { return last < first; }
    [[nodiscard]] bool operator==(const SequenceRange &other) const
    {
        return first == other.first && last == other.last;
    }
};

using OperationRanges = QMap<Id, QVector<SequenceRange>>;

struct SyncStateMessage
{
    static constexpr quint32 CurrentProtocolVersion = 2;

    quint32 protocolVersion = CurrentProtocolVersion;
    Id deviceId;
    Operation::CausalState receivedSequences;
    QList<Id> availableSpaces;
};

struct SyncAckMessage
{
    quint32 protocolVersion = SyncStateMessage::CurrentProtocolVersion;
    Id deviceId;
    Operation::CausalState receivedSequences;
};

struct BidirectionalMissing
{
    OperationRanges requestFromPeer;
    OperationRanges offerToPeer;
};

class SyncCodec
{
public:
    [[nodiscard]] static QJsonObject toJson(const Operation &operation);
    [[nodiscard]] static std::optional<Operation> operationFromJson(
        const QJsonObject &json, QString *errorMessage = nullptr);
    [[nodiscard]] static QByteArray toBytes(const Operation &operation);
    [[nodiscard]] static std::optional<Operation> operationFromBytes(
        const QByteArray &bytes, QString *errorMessage = nullptr);

    [[nodiscard]] static QJsonObject toJson(const SyncStateMessage &state);
    [[nodiscard]] static std::optional<SyncStateMessage> syncStateFromJson(
        const QJsonObject &json, QString *errorMessage = nullptr);
    [[nodiscard]] static QByteArray toBytes(const SyncStateMessage &state);
    [[nodiscard]] static std::optional<SyncStateMessage> syncStateFromBytes(
        const QByteArray &bytes, QString *errorMessage = nullptr);

    [[nodiscard]] static QJsonObject toJson(const SyncAckMessage &ack);
    [[nodiscard]] static std::optional<SyncAckMessage> syncAckFromJson(
        const QJsonObject &json, QString *errorMessage = nullptr);
};

[[nodiscard]] OperationRanges missingRanges(
    const Operation::CausalState &have, const Operation::CausalState &advertised);
[[nodiscard]] BidirectionalMissing missingInBothDirections(
    const Operation::CausalState &local, const Operation::CausalState &peer);
void addMissingRange(OperationRanges &ranges, const Id &deviceId, const SequenceRange &range);

namespace CausalMerge {

[[nodiscard]] bool precedes(const Operation &first, const Operation &second);
[[nodiscard]] bool areConcurrent(const Operation &first, const Operation &second);
[[nodiscard]] QString mutationField(const Operation &operation);
[[nodiscard]] QJsonValue mutationValue(const Operation &operation);
[[nodiscard]] bool sameMutationValue(const Operation &first, const Operation &second);
[[nodiscard]] Id conflictId(
    const Id &spaceId, const Id &entityId, const QString &field, QStringList operationIds);

} // namespace CausalMerge
} // namespace ThatDoIt
