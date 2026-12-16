#include "sync/SyncEngine.h"

#include "core/Validation.h"

#include <QSet>
#include <algorithm>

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
    QVector<Operation> result;
    if (maximumOperations <= 0 || peerState.protocolVersion != SyncStateMessage::CurrentProtocolVersion)
        return result;

    const OperationRanges ranges = missingRanges(
        peerState.receivedSequences, m_operationLog.receivedSequences());
    QVector<Operation> remaining;
    for (auto device = ranges.cbegin(); device != ranges.cend(); ++device) {
        for (const SequenceRange &range : device.value())
            remaining += m_operationLog.operations(device.key(), range.first, range.last);
    }
    std::sort(remaining.begin(), remaining.end(), [](const Operation &left, const Operation &right) {
        return left.deviceId < right.deviceId
            || (left.deviceId == right.deviceId && left.sequence < right.sequence);
    });

    Operation::CausalState known = peerState.receivedSequences;
    while (!remaining.isEmpty() && result.size() < maximumOperations) {
        bool progressed = false;
        for (qsizetype index = 0; index < remaining.size() && result.size() < maximumOperations;) {
            const Operation &candidate = remaining.at(index);
            if (!dependenciesKnown(candidate, known)) {
                ++index;
                continue;
            }
            result.push_back(candidate);
            known.insert(candidate.deviceId, candidate.sequence);
            remaining.removeAt(index);
            progressed = true;
        }
        if (!progressed)
            break;
    }
    return result;
}

ApplyBatchResult SyncEngine::applyBatch(const QVector<Operation> &operations)
{
    ApplyBatchResult result;
    result.acknowledgement.deviceId = m_deviceId;

    Operation::CausalState known = m_operationLog.receivedSequences();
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
        if (!dependenciesKnown(operation, known)) {
            addDependencyGap(result, operation, known);
            continue;
        }
        accepted.push_back(operation);
        known.insert(operation.deviceId, operation.sequence);
    }

    if (!result.missingOperations.isEmpty()) {
        result.errorMessage = QStringLiteral("The batch is missing causal dependencies; request them and retry.");
        return result;
    }
    if (!accepted.isEmpty() && !m_operationLog.applyRemote(accepted, &result.errorMessage))
        return result;

    result.accepted = accepted.size();
    result.acknowledged = true;
    result.acknowledgement.receivedSequences = m_operationLog.receivedSequences();
    return result;
}

} // namespace ThatDoIt
