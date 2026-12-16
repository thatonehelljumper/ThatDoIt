#pragma once

#include "sync/SyncProtocol.h"

#include <QVector>
#include <optional>

namespace ThatDoIt {

// Transport-independent journal boundary used by Sync and implemented by Storage.
class IOperationLog
{
public:
    virtual ~IOperationLog();

    // Appends a fully identified local operation with the next consecutive sequence.
    virtual bool appendLocal(const Operation &operation, QString *errorMessage = nullptr) = 0;
    // Persists remote operations and materializes their state in one transaction.
    // Duplicate operations must be harmless; acknowledgement follows successful commit.
    virtual bool applyRemote(const QVector<Operation> &operations, QString *errorMessage = nullptr) = 0;
    // Persists operations and acknowledged local-only sequence exclusions atomically.
    virtual bool applyRemoteBatch(
        const QVector<Operation> &operations, const OperationRanges &excludedRanges,
        QString *errorMessage = nullptr);
    [[nodiscard]] virtual bool isSequenceExcluded(
        const Id &deviceId, Operation::Sequence sequence) const;

    [[nodiscard]] virtual std::optional<Operation> operation(const Id &opId) const = 0;
    // Inclusive sequence range for one author device, ordered by sequence.
    [[nodiscard]] virtual QVector<Operation> operations(
        const Id &deviceId, Operation::Sequence firstSequence, Operation::Sequence lastSequence) const = 0;
    [[nodiscard]] virtual Operation::Sequence lastSequence(const Id &deviceId) const = 0;
    // Highest continuously received sequence per device, including relayed operations.
    [[nodiscard]] virtual Operation::CausalState receivedSequences() const = 0;
};

} // namespace ThatDoIt
