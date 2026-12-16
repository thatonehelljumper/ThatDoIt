#include "sync/IOperationLog.h"

namespace ThatDoIt {

IOperationLog::~IOperationLog() = default;

bool IOperationLog::applyRemoteBatch(
    const QVector<Operation> &operations, const OperationRanges &excludedRanges, QString *errorMessage)
{
    if (!excludedRanges.isEmpty()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("This operation log cannot acknowledge excluded sequences.");
        return false;
    }
    return applyRemote(operations, errorMessage);
}

bool IOperationLog::isSequenceExcluded(const Id &, Operation::Sequence) const
{
    return false;
}

} // namespace ThatDoIt
