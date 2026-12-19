#include "sync/SyncProtocol.h"

#include "core/Validation.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <algorithm>

namespace ThatDoIt {
namespace {

bool accept(QString *errorMessage)
{
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool reject(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

QJsonObject causalStateToJson(const Operation::CausalState &state)
{
    QJsonObject json;
    for (auto it = state.cbegin(); it != state.cend(); ++it)
        json.insert(it.key(), QString::number(it.value()));
    return json;
}

std::optional<Operation::Sequence> sequenceFromJson(const QJsonValue &value)
{
    if (!value.isString())
        return std::nullopt;
    bool ok = false;
    const qulonglong sequence = value.toString().toULongLong(&ok);
    if (!ok || sequence == 0)
        return std::nullopt;
    return static_cast<Operation::Sequence>(sequence);
}

std::optional<Operation::CausalState> causalStateFromJson(
    const QJsonObject &json, QString *errorMessage)
{
    Operation::CausalState state;
    for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
        const auto sequence = sequenceFromJson(it.value());
        if (!isValidId(it.key()) || !sequence) {
            reject(errorMessage, QStringLiteral("Synchronization state contains an invalid device sequence."));
            return std::nullopt;
        }
        state.insert(it.key(), *sequence);
    }
    return state;
}

QString dateTimeToString(const QDateTime &value)
{
    return value.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime dateTimeFromString(const QString &value)
{
    QDateTime result = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!result.isValid())
        result = QDateTime::fromString(value, Qt::ISODate);
    return result;
}

std::optional<QJsonObject> objectFromBytes(const QByteArray &bytes, QString *errorMessage)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        reject(errorMessage, QStringLiteral("Invalid synchronization JSON: %1").arg(parseError.errorString()));
        return std::nullopt;
    }
    return document.object();
}

QVector<SequenceRange> mergedRanges(QVector<SequenceRange> ranges)
{
    std::sort(ranges.begin(), ranges.end(), [](const SequenceRange &left, const SequenceRange &right) {
        return left.first < right.first || (left.first == right.first && left.last < right.last);
    });
    QVector<SequenceRange> result;
    for (const SequenceRange &range : ranges) {
        if (range.isEmpty())
            continue;
        if (!result.isEmpty() && range.first <= result.last().last + 1) {
            result.last().last = std::max(result.last().last, range.last);
        } else {
            result.push_back(range);
        }
    }
    return result;
}

} // namespace

QJsonObject SyncCodec::toJson(const Operation &operation)
{
    return QJsonObject{
        {QStringLiteral("op_id"), operation.opId},
        {QStringLiteral("schema_version"), static_cast<qint64>(operation.schemaVersion)},
        {QStringLiteral("device_id"), operation.deviceId},
        {QStringLiteral("sequence"), QString::number(operation.sequence)},
        {QStringLiteral("author_id"), operation.authorId},
        {QStringLiteral("space_id"), operation.spaceId},
        {QStringLiteral("entity_id"), operation.entityId},
        {QStringLiteral("type"), operation.type},
        {QStringLiteral("payload"), operation.payload},
        {QStringLiteral("causal_state"), causalStateToJson(operation.causalState)},
        {QStringLiteral("created_at"), dateTimeToString(operation.createdAt)},
    };
}

std::optional<Operation> SyncCodec::operationFromJson(const QJsonObject &json, QString *errorMessage)
{
    const auto sequence = sequenceFromJson(json.value(QStringLiteral("sequence")));
    if (!sequence) {
        reject(errorMessage, QStringLiteral("Operation.sequence must be a positive integer encoded as a string."));
        return std::nullopt;
    }

    Operation operation;
    operation.opId = json.value(QStringLiteral("op_id")).toString();
    operation.schemaVersion = static_cast<quint32>(json.value(QStringLiteral("schema_version")).toInt());
    operation.deviceId = json.value(QStringLiteral("device_id")).toString();
    operation.sequence = *sequence;
    operation.authorId = json.value(QStringLiteral("author_id")).toString();
    operation.spaceId = json.value(QStringLiteral("space_id")).toString();
    operation.entityId = json.value(QStringLiteral("entity_id")).toString();
    operation.type = json.value(QStringLiteral("type")).toString();
    operation.payload = json.value(QStringLiteral("payload")).toObject();
    operation.createdAt = dateTimeFromString(json.value(QStringLiteral("created_at")).toString());

    const QJsonValue causalValue = json.value(QStringLiteral("causal_state"));
    if (!causalValue.isObject()) {
        reject(errorMessage, QStringLiteral("Operation.causal_state must be an object."));
        return std::nullopt;
    }
    const auto causalState = causalStateFromJson(causalValue.toObject(), errorMessage);
    if (!causalState)
        return std::nullopt;
    operation.causalState = *causalState;

    if (operation.schemaVersion != Operation::CurrentSchemaVersion) {
        reject(errorMessage, QStringLiteral("Unsupported operation schema version: %1").arg(operation.schemaVersion));
        return std::nullopt;
    }
    if (!validate(operation, errorMessage))
        return std::nullopt;
    accept(errorMessage);
    return operation;
}

QByteArray SyncCodec::toBytes(const Operation &operation)
{
    return QJsonDocument(toJson(operation)).toJson(QJsonDocument::Compact);
}

std::optional<Operation> SyncCodec::operationFromBytes(const QByteArray &bytes, QString *errorMessage)
{
    const auto json = objectFromBytes(bytes, errorMessage);
    return json ? operationFromJson(*json, errorMessage) : std::nullopt;
}

QJsonObject SyncCodec::toJson(const SyncStateMessage &state)
{
    QJsonArray spaces;
    for (const Id &spaceId : state.availableSpaces)
        spaces.append(spaceId);
    return QJsonObject{
        {QStringLiteral("protocol_version"), static_cast<qint64>(state.protocolVersion)},
        {QStringLiteral("device_id"), state.deviceId},
        {QStringLiteral("received_sequences"), causalStateToJson(state.receivedSequences)},
        {QStringLiteral("available_spaces"), spaces},
    };
}

std::optional<SyncStateMessage> SyncCodec::syncStateFromJson(
    const QJsonObject &json, QString *errorMessage)
{
    SyncStateMessage state;
    state.protocolVersion = static_cast<quint32>(json.value(QStringLiteral("protocol_version")).toInt());
    state.deviceId = json.value(QStringLiteral("device_id")).toString();
    if (state.protocolVersion != SyncStateMessage::CurrentProtocolVersion || !isValidId(state.deviceId)) {
        reject(errorMessage, QStringLiteral("Unsupported or invalid synchronization state message."));
        return std::nullopt;
    }
    const auto sequences = causalStateFromJson(
        json.value(QStringLiteral("received_sequences")).toObject(), errorMessage);
    if (!sequences)
        return std::nullopt;
    state.receivedSequences = *sequences;

    const QJsonValue spacesValue = json.value(QStringLiteral("available_spaces"));
    if (!spacesValue.isArray()) {
        reject(errorMessage, QStringLiteral("Synchronization state available_spaces must be an array."));
        return std::nullopt;
    }
    for (const QJsonValue &value : spacesValue.toArray()) {
        const Id spaceId = value.toString();
        if (!isValidId(spaceId)) {
            reject(errorMessage, QStringLiteral("Synchronization state contains an invalid space identifier."));
            return std::nullopt;
        }
        state.availableSpaces.push_back(spaceId);
    }
    accept(errorMessage);
    return state;
}

QByteArray SyncCodec::toBytes(const SyncStateMessage &state)
{
    return QJsonDocument(toJson(state)).toJson(QJsonDocument::Compact);
}

std::optional<SyncStateMessage> SyncCodec::syncStateFromBytes(
    const QByteArray &bytes, QString *errorMessage)
{
    const auto json = objectFromBytes(bytes, errorMessage);
    return json ? syncStateFromJson(*json, errorMessage) : std::nullopt;
}

QJsonObject SyncCodec::toJson(const SyncAckMessage &ack)
{
    return QJsonObject{
        {QStringLiteral("protocol_version"), static_cast<qint64>(ack.protocolVersion)},
        {QStringLiteral("device_id"), ack.deviceId},
        {QStringLiteral("received_sequences"), causalStateToJson(ack.receivedSequences)},
    };
}

std::optional<SyncAckMessage> SyncCodec::syncAckFromJson(
    const QJsonObject &json, QString *errorMessage)
{
    SyncAckMessage ack;
    ack.protocolVersion = static_cast<quint32>(json.value(QStringLiteral("protocol_version")).toInt());
    ack.deviceId = json.value(QStringLiteral("device_id")).toString();
    if (ack.protocolVersion != SyncStateMessage::CurrentProtocolVersion || !isValidId(ack.deviceId)) {
        reject(errorMessage, QStringLiteral("Unsupported or invalid synchronization acknowledgement."));
        return std::nullopt;
    }
    const auto sequences = causalStateFromJson(
        json.value(QStringLiteral("received_sequences")).toObject(), errorMessage);
    if (!sequences)
        return std::nullopt;
    ack.receivedSequences = *sequences;
    accept(errorMessage);
    return ack;
}

OperationRanges missingRanges(
    const Operation::CausalState &have, const Operation::CausalState &advertised)
{
    OperationRanges result;
    for (auto it = advertised.cbegin(); it != advertised.cend(); ++it) {
        const Operation::Sequence local = have.value(it.key(), 0);
        if (it.value() > local)
            result.insert(it.key(), {{local + 1, it.value()}});
    }
    return result;
}

BidirectionalMissing missingInBothDirections(
    const Operation::CausalState &local, const Operation::CausalState &peer)
{
    return {missingRanges(local, peer), missingRanges(peer, local)};
}

void addMissingRange(OperationRanges &ranges, const Id &deviceId, const SequenceRange &range)
{
    if (range.isEmpty())
        return;
    ranges[deviceId] = mergedRanges(ranges.value(deviceId) + QVector<SequenceRange>{range});
}

namespace CausalMerge {

bool precedes(const Operation &first, const Operation &second)
{
    if (first.opId == second.opId)
        return false;
    if (first.deviceId == second.deviceId)
        return first.sequence < second.sequence;
    return second.causalState.value(first.deviceId, 0) >= first.sequence;
}

bool areConcurrent(const Operation &first, const Operation &second)
{
    return first.opId != second.opId && !precedes(first, second) && !precedes(second, first);
}

QString mutationField(const Operation &operation)
{
    if (operation.type == QStringLiteral("conflict.resolve"))
        return operation.payload.value(QStringLiteral("field")).toString();
    if (operation.type == QStringLiteral("space.create") || operation.type == QStringLiteral("entry.create"))
        return QStringLiteral("create");
    if (operation.type == QStringLiteral("space.rename"))
        return QStringLiteral("name");
    if (operation.type == QStringLiteral("space.set_sync_scope"))
        return QStringLiteral("sync_scope");
    if (operation.type == QStringLiteral("space.delete"))
        return QStringLiteral("deleted_at");
    if (operation.type == QStringLiteral("space.replace"))
        return QStringLiteral("replace");
    if (operation.type == QStringLiteral("entry.set_text"))
        return QStringLiteral("text");
    if (operation.type == QStringLiteral("entry.set_description"))
        return QStringLiteral("description");
    if (operation.type == QStringLiteral("entry.set_date"))
        return QStringLiteral("date");
    if (operation.type == QStringLiteral("entry.set_time"))
        return QStringLiteral("time");
    if (operation.type == QStringLiteral("entry.set_position"))
        return QStringLiteral("position");
    if (operation.type == QStringLiteral("entry.set_parent"))
        return QStringLiteral("parent_id");
    if (operation.type == QStringLiteral("entry.set_completed"))
        return QStringLiteral("completed_at");
    if (operation.type == QStringLiteral("entry.delete") || operation.type == QStringLiteral("entry.restore"))
        return QStringLiteral("deleted_at");
    if (operation.type == QStringLiteral("entry.attachment_add")
        || operation.type == QStringLiteral("entry.attachment_remove")) {
        return QStringLiteral("attachment:%1").arg(
            operation.payload.value(QStringLiteral("sha256")).toString());
    }
    return {};
}

QJsonValue mutationValue(const Operation &operation)
{
    const QString field = mutationField(operation);
    if (operation.type == QStringLiteral("conflict.resolve"))
        return operation.payload.value(QStringLiteral("selected_op_id"));
    if (operation.type == QStringLiteral("entry.create")
        || operation.type == QStringLiteral("space.create")
        || operation.type == QStringLiteral("entry.attachment_add")
        || operation.type == QStringLiteral("entry.attachment_remove")
        || operation.type == QStringLiteral("space.replace")) {
        return operation.payload;
    }
    return operation.payload.value(field);
}

bool sameMutationValue(const Operation &first, const Operation &second)
{
    return mutationField(first) == mutationField(second) && mutationValue(first) == mutationValue(second);
}

Id conflictId(const Id &spaceId, const Id &entityId, const QString &field, QStringList operationIds)
{
    operationIds.sort(Qt::CaseSensitive);
    operationIds.erase(std::unique(operationIds.begin(), operationIds.end()), operationIds.end());
    QString input = spaceId + QLatin1Char('\n') + entityId + QLatin1Char('\n') + field;
    for (const QString &operationId : operationIds)
        input += QLatin1Char('\n') + operationId;

    QString hex = QString::fromLatin1(
        QCryptographicHash::hash(input.toUtf8(), QCryptographicHash::Sha256).toHex().left(32));
    hex[12] = QLatin1Char('4');
    hex[16] = QLatin1Char('8');
    return QStringLiteral("%1-%2-%3-%4-%5")
        .arg(hex.left(8), hex.mid(8, 4), hex.mid(12, 4), hex.mid(16, 4), hex.mid(20, 12));
}

} // namespace CausalMerge
} // namespace ThatDoIt
