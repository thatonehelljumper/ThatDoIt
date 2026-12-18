#pragma once

#include "sync/IOperationLog.h"
#include "sync/SyncProtocol.h"

namespace ThatDoIt {

struct OperationBatch
{
    QVector<Operation> operations;
    OperationRanges excludedRanges;
};

struct ApplyBatchResult
{
    bool acknowledged = false;
    int accepted = 0;
    int duplicates = 0;
    OperationRanges missingOperations;
    SyncAckMessage acknowledgement;
    QString errorMessage;
};

// Transport-independent pairwise synchronization used by the LAN session transport.
class SyncEngine
{
public:
    SyncEngine(IOperationLog &operationLog, Id deviceId, QList<Id> availableSpaces = {});

    [[nodiscard]] SyncStateMessage state() const;
    [[nodiscard]] OperationRanges requestFor(const SyncStateMessage &peerState) const;
    [[nodiscard]] BidirectionalMissing missingFor(const SyncStateMessage &peerState) const;

    // Returns a bounded packet whose causal dependencies are already known to the
    // recipient or occur earlier in this packet. Device/sequence sorting is only
    // deterministic traversal, never a conflict-winner rule.
    [[nodiscard]] QVector<Operation> operationsFor(
        const SyncStateMessage &peerState, int maximumOperations = 100) const;
    [[nodiscard]] OperationBatch operationsBatchFor(
        const SyncStateMessage &peerState, int maximumOperations = 100) const;

    // Causally ready operations and exclusions commit even if another operation
    // must wait. acknowledgement follows the successful commit and reports the
    // new continuous state; missingOperations describes only the deferred part.
    [[nodiscard]] ApplyBatchResult applyBatch(
        const QVector<Operation> &operations, const OperationRanges &excludedRanges = {});

private:
    IOperationLog &m_operationLog;
    Id m_deviceId;
    QList<Id> m_availableSpaces;
};

} // namespace ThatDoIt
