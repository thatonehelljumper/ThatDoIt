#include "sync/SyncEngine.h"

#include "core/Validation.h"

#include <QSet>
#include <algorithm>
#include <limits>

namespace ThatDoIt {
namespace {

bool dependenciesKnown(const Operation &operation, const Operation::CausalState &known)
{
    if (known.value(operation.deviceId, 0) + 1 != operation.sequence)
        return false;
    for (auto it = operation.causalState.cbegin(); it != operation.causalState.cend(); ++it) {
        if (known.value(it.key(), 0) < it.value())
            return false;
    }
    return true;
}

void addDependencyGap(ApplyBatchResult &result, const Operation &operation, const Operation::CausalState &known)
{
    const Operation::Sequence continuous = known.value(operation.deviceId, 0);
    if (operation.sequence > continuous + 1)
        addMissingRange(result.missingOperations, operation.deviceId, {continuous + 1, operation.sequence - 1});
    for (auto it = operation.causalState.cbegin(); it != operation.causalState.cend(); ++it) {
        const Operation::Sequence received = known.value(it.key(), 0);
        if (received < it.value())
            addMissingRange(result.missingOperations, it.key(), {received + 1, it.value()});
    }
}

bool sameOperation(const Operation &left, const Operation &right)
{
    return SyncCodec::toJson(left) == SyncCodec::toJson(right);
}

} // namespace

SyncEngine::SyncEngine(IOperationLog &operationLog, Id deviceId, QList<Id> availableSpaces)
    : m_operationLog(operationLog)
    , m_deviceId(std::move(deviceId))
    , m_availableSpaces(std::move(availableSpaces))
{
}

SyncStateMessage SyncEngine::state() const
{
    SyncStateMessage result;
    result.deviceId = m_deviceId;
    result.receivedSequences = m_operationLog.receivedSequences();
    result.availableSpaces = m_availableSpaces;
    return result;
}

OperationRanges SyncEngine::requestFor(const SyncStateMessage &peerState) const
{
    return missingRanges(m_operationLog.receivedSequences(), peerState.receivedSequences);
}

BidirectionalMissing SyncEngine::missingFor(const SyncStateMessage &peerState) const
{
    return missingInBothDirections(m_operationLog.receivedSequences(), peerState.receivedSequences);
}

QVector<Operation> SyncEngine::operationsFor(const SyncStateMessage &peerState, int maximumOperations) const
{
    return operationsBatchFor(peerState, maximumOperations).operations;
}

OperationBatch SyncEngine::operationsBatchFor(const SyncStateMessage &peerState, int maximumOperations) const
{
    OperationBatch result;
    if (maximumOperations <= 0 || peerState.protocolVersion != SyncStateMessage::CurrentProtocolVersion)
        return result;

    struct Candidate
    {
        Operation operation;
        bool excluded = false;
    };

    const OperationRanges ranges = missingRanges(
        peerState.receivedSequences, m_operationLog.receivedSequences());
    QVector<Candidate> remaining;
    for (auto device = ranges.cbegin(); device != ranges.cend(); ++device) {
        for (const SequenceRange &range : device.value()) {
            const QVector<Operation> stored = m_operationLog.operations(device.key(), range.first, range.last);
            qsizetype storedIndex = 0;
            for (Operation::Sequence sequence = range.first; sequence <= range.last; ++sequence) {
                Candidate candidate;
                if (storedIndex < stored.size() && stored.at(storedIndex).sequence == sequence) {
                    candidate.operation = stored.at(storedIndex++);
                    candidate.excluded = m_operationLog.isSequenceExcluded(device.key(), sequence)
                        || (!m_availableSpaces.isEmpty()
                            && !m_availableSpaces.contains(candidate.operation.spaceId));
                } else if (m_operationLog.isSequenceExcluded(device.key(), sequence)) {
                    candidate.operation.deviceId = device.key();
                    candidate.operation.sequence = sequence;
                    candidate.excluded = true;
                } else {
                    continue;
                }
                remaining.push_back(candidate);
                if (sequence == std::numeric_limits<Operation::Sequence>::max())
                    break;
            }
        }
    }
    std::sort(remaining.begin(), remaining.end(), [](const Candidate &left, const Candidate &right) {
        return left.operation.deviceId < right.operation.deviceId
            || (left.operation.deviceId == right.operation.deviceId
                && left.operation.sequence < right.operation.sequence);
    });

    Operation::CausalState known = peerState.receivedSequences;
    int emitted = 0;
    while (!remaining.isEmpty() && emitted < maximumOperations) {
        bool progressed = false;
        for (qsizetype index = 0; index < remaining.size() && emitted < maximumOperations;) {
            const Candidate &candidate = remaining.at(index);
            const Operation &operation = candidate.operation;
            const bool dependenciesReady = operation.opId.isEmpty()
                ? known.value(operation.deviceId, 0) + 1 == operation.sequence
                : dependenciesKnown(operation, known);
            if (!dependenciesReady) {
                ++index;
                continue;
            }
            if (candidate.excluded) {
                addMissingRange(result.excludedRanges, operation.deviceId,
                    {operation.sequence, operation.sequence});
            } else {
                result.operations.push_back(operation);
            }
            known.insert(operation.deviceId, operation.sequence);
            remaining.removeAt(index);
            ++emitted;
            progressed = true;
        }
        if (!progressed)
            break;
    }
    return result;
}

ApplyBatchResult SyncEngine::applyBatch(
    const QVector<Operation> &operations, const OperationRanges &excludedRanges)
{
    ApplyBatchResult result;
    result.acknowledgement.deviceId = m_deviceId;

    Operation::CausalState known = m_operationLog.receivedSequences();
    for (auto device = excludedRanges.cbegin(); device != excludedRanges.cend(); ++device) {
        if (!isValidId(device.key())) {
            result.errorMessage = QStringLiteral("Excluded ranges contain an invalid device identifier.");
            return result;
        }
        for (const SequenceRange &range : device.value()) {
            if (range.isEmpty() || range.first == 0) {
                result.errorMessage = QStringLiteral("Excluded ranges must contain positive non-empty sequences.");
                return result;
            }
        }
    }
    QVector<Operation> accepted;
    QSet<Id> seenIds;
    for (const Operation &operation : operations) {
        if (seenIds.contains(operation.opId))
            continue;
        seenIds.insert(operation.opId);
        if (operation.schemaVersion != Operation::CurrentSchemaVersion || !validate(operation, &result.errorMessage)) {
            if (result.errorMessage.isEmpty())
                result.errorMessage = QStringLiteral("Unsupported operation schema version.");
            return result;
        }
        if (const auto existing = m_operationLog.operation(operation.opId)) {
            if (!sameOperation(*existing, operation)) {
                result.errorMessage = QStringLiteral("The same operation identifier has different contents.");
                return result;
            }
            ++result.duplicates;
            continue;
        }
        for (auto device = excludedRanges.cbegin(); device != excludedRanges.cend(); ++device) {
            const Operation::Sequence needed = device.key() == operation.deviceId
                ? operation.sequence - 1
                : operation.causalState.value(device.key(), 0);
            for (const SequenceRange &range : device.value()) {
                if (range.last <= needed && range.first <= known.value(device.key(), 0) + 1)
                    known.insert(device.key(), range.last);
            }
        }
        if (!dependenciesKnown(operation, known)) {
            addDependencyGap(result, operation, known);
            continue;
        }
        accepted.push_back(operation);
        known.insert(operation.deviceId, operation.sequence);
    }

    if ((!accepted.isEmpty() || !excludedRanges.isEmpty())
        && !m_operationLog.applyRemoteBatch(accepted, excludedRanges, &result.errorMessage)) {
        return result;
    }
    if (accepted.isEmpty() && excludedRanges.isEmpty() && !result.missingOperations.isEmpty()) {
        result.errorMessage = QStringLiteral("The batch is missing causal dependencies; request them and retry.");
        return result;
    }

    result.accepted = accepted.size();
    result.acknowledged = true;
    result.acknowledgement.receivedSequences = m_operationLog.receivedSequences();
    if (!result.missingOperations.isEmpty())
        result.errorMessage = QStringLiteral("Part of the batch is waiting for causal dependencies.");
    return result;
}

} // namespace ThatDoIt
