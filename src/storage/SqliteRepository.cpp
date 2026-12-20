#include "storage/SqliteRepository.h"

#include "core/AttachmentPolicy.h"
#include "core/Validation.h"
#include "storage/AttachmentStore.h"
#include "sync/SyncProtocol.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#include <cmath>
#include <limits>

namespace ThatDoIt {
namespace {

constexpr int CurrentDatabaseVersion = 7;
const auto SpaceColumns = QStringLiteral("id, name, kind, sync_scope, created_at, deleted_at");
const auto EntryColumns = QStringLiteral(
    "id, space_id, parent_id, kind, text, description, date, time, "
    "position, completed_at, created_at, deleted_at");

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

QString queryError(const QSqlQuery &query, const QString &fallback)
{
    const QString detail = query.lastError().text();
    return detail.isEmpty() ? fallback : QStringLiteral("%1: %2").arg(fallback, detail);
}

bool executeSql(
    const QSqlDatabase &db,
    const QString &statement,
    const QVariantList &arguments,
    QString *errorMessage)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.prepare(statement))
        return reject(errorMessage, queryError(query, QStringLiteral("Cannot prepare SQLite statement.")));
    for (const QVariant &argument : arguments)
        query.addBindValue(argument);
    if (!query.exec())
        return reject(errorMessage, queryError(query, QStringLiteral("Cannot execute SQLite statement.")));
    return true;
}

bool executeSql(const QSqlDatabase &db, const QString &statement, QString *errorMessage)
{
    return executeSql(db, statement, {}, errorMessage);
}

class Transaction
{
public:
    explicit Transaction(const QSqlDatabase &db)
        : m_db(db)
    {
    }

    ~Transaction()
    {
        if (m_active)
            m_db.rollback();
    }

    bool start(QString *errorMessage)
    {
        if (m_db.transaction()) {
            m_active = true;
            return true;
        }
        return reject(errorMessage, QStringLiteral("Cannot start SQLite transaction: %1").arg(m_db.lastError().text()));
    }

    bool commit(QString *errorMessage)
    {
        if (!m_active)
            return reject(errorMessage, QStringLiteral("SQLite transaction is not active."));
        if (!m_db.commit())
            return reject(errorMessage, QStringLiteral("Cannot commit SQLite transaction: %1").arg(m_db.lastError().text()));
        m_active = false;
        return true;
    }

private:
    QSqlDatabase m_db;
    bool m_active = false;
};

QString dateTimeToDb(const QDateTime &value)
{
    if (value.isNull())
        return {};
    return value.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime dateTimeFromDb(const QString &value)
{
    if (value.isEmpty())
        return {};
    QDateTime result = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!result.isValid())
        result = QDateTime::fromString(value, Qt::ISODate);
    return result;
}

QString timeToDb(const QTime &value)
{
    return value.isNull() ? QString() : value.toString(Qt::ISODateWithMs);
}

QTime timeFromDb(const QString &value)
{
    if (value.isEmpty())
        return {};
    QTime result = QTime::fromString(value, Qt::ISODateWithMs);
    if (!result.isValid())
        result = QTime::fromString(value, Qt::ISODate);
    return result;
}

QVariant nullableString(const QString &value)
{
    return value.isNull() ? QVariant() : QVariant(value);
}

QVariant nullableDateTime(const QDateTime &value)
{
    return value.isNull() ? QVariant() : QVariant(dateTimeToDb(value));
}

QVariant nullableTime(const QTime &value)
{
    return value.isNull() ? QVariant() : QVariant(timeToDb(value));
}

QString spaceKindToDb(Space::Kind kind)
{
    return kind == Space::Kind::Diary ? QStringLiteral("diary") : QStringLiteral("category");
}

Space::Kind spaceKindFromDb(const QString &kind)
{
    return kind == QStringLiteral("diary") ? Space::Kind::Diary : Space::Kind::Category;
}

QString syncScopeToDb(Space::SyncScope scope)
{
    return scope == Space::SyncScope::LocalOnly ? QStringLiteral("local_only") : QStringLiteral("user_devices");
}

Space::SyncScope syncScopeFromDb(const QString &scope)
{
    return scope == QStringLiteral("local_only") ? Space::SyncScope::LocalOnly : Space::SyncScope::UserDevices;
}

QString entryKindToDb(Entry::Kind kind)
{
    return kind == Entry::Kind::Task ? QStringLiteral("task") : QStringLiteral("point");
}

Entry::Kind entryKindFromDb(const QString &kind)
{
    return kind == QStringLiteral("task") ? Entry::Kind::Task : Entry::Kind::Point;
}

Space readSpace(const QSqlQuery &query)
{
    Space space;
    space.id = query.value(0).toString();
    space.name = query.value(1).toString();
    space.kind = spaceKindFromDb(query.value(2).toString());
    space.syncScope = syncScopeFromDb(query.value(3).toString());
    space.createdAt = dateTimeFromDb(query.value(4).toString());
    space.deletedAt = query.value(5).isNull() ? QDateTime() : dateTimeFromDb(query.value(5).toString());
    return space;
}

Entry readEntry(const QSqlQuery &query)
{
    Entry entry;
    entry.id = query.value(0).toString();
    entry.spaceId = query.value(1).toString();
    entry.parentId = query.value(2).isNull() ? QString() : query.value(2).toString();
    entry.kind = entryKindFromDb(query.value(3).toString());
    entry.text = query.value(4).toString();
    entry.description = query.value(5).isNull() ? QString() : query.value(5).toString();
    entry.date = QDate::fromString(query.value(6).toString(), Qt::ISODate);
    entry.time = query.value(7).isNull() ? QTime() : timeFromDb(query.value(7).toString());
    entry.position = query.value(8).toLongLong();
    entry.completedAt = query.value(9).isNull() ? QDateTime() : dateTimeFromDb(query.value(9).toString());
    entry.createdAt = dateTimeFromDb(query.value(10).toString());
    return entry;
}

QJsonObject causalStateToJson(const Operation::CausalState &state)
{
    QJsonObject result;
    for (auto it = state.cbegin(); it != state.cend(); ++it)
        result.insert(it.key(), QString::number(it.value()));
    return result;
}

Operation::CausalState causalStateFromJson(const QJsonObject &json)
{
    Operation::CausalState result;
    for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
        bool ok = false;
        quint64 sequence = 0;
        if (it.value().isString()) {
            sequence = it.value().toString().toULongLong(&ok);
        } else if (it.value().isDouble()) {
            sequence = static_cast<quint64>(it.value().toDouble());
            ok = true;
        }
        if (ok && sequence > 0)
            result.insert(it.key(), sequence);
    }
    return result;
}

QJsonObject jsonFromDb(const QString &value)
{
    return QJsonDocument::fromJson(value.toUtf8()).object();
}

QString jsonToDb(const QJsonObject &value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}

Operation readOperation(const QSqlQuery &query)
{
    Operation operation;
    operation.opId = query.value(0).toString();
    operation.schemaVersion = query.value(1).toUInt();
    operation.deviceId = query.value(2).toString();
    operation.sequence = query.value(3).toULongLong();
    operation.authorId = query.value(4).toString();
    operation.spaceId = query.value(5).toString();
    operation.entityId = query.value(6).toString();
    operation.type = query.value(7).toString();
    operation.payload = jsonFromDb(query.value(8).toString());
    operation.causalState = causalStateFromJson(jsonFromDb(query.value(9).toString()));
    operation.createdAt = dateTimeFromDb(query.value(10).toString());
    return operation;
}

bool operationsEqual(const Operation &left, const Operation &right)
{
    return left.opId == right.opId
        && left.schemaVersion == right.schemaVersion
        && left.deviceId == right.deviceId
        && left.sequence == right.sequence
        && left.authorId == right.authorId
        && left.spaceId == right.spaceId
        && left.entityId == right.entityId
        && left.type == right.type
        && left.payload == right.payload
        && left.causalState == right.causalState
        && left.createdAt == right.createdAt;
}

QDateTime utcNow()
{
    return QDateTime::currentDateTimeUtc();
}

} // namespace

SqliteRepository::SqliteRepository(QObject *parent)
    : SqliteRepository(std::make_unique<StandardStoragePaths>(), {}, parent)
{
}

SqliteRepository::SqliteRepository(
    std::unique_ptr<IStoragePaths> paths,
    StorageIdentity identity,
    QObject *parent)
    : IAppRepository(parent)
    , m_paths(std::move(paths))
    , m_requestedIdentity(std::move(identity))
{
    if (!m_paths)
        m_paths = std::make_unique<StandardStoragePaths>();
}

SqliteRepository::~SqliteRepository()
{
    if (m_db.isValid()) {
        m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

const Id &SqliteRepository::builtInDiaryId()
{
    static const Id id = QStringLiteral("00000000-0000-4000-8000-000000000001");
    return id;
}

bool SqliteRepository::open(QString *errorMessage)
{
    if (m_open && m_db.isOpen())
        return accept(errorMessage);

    const QString directory = m_paths->dataDirectory();
    if (directory.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("The storage data directory is empty."));
    if (!QDir().mkpath(directory))
        return reject(errorMessage, QStringLiteral("Cannot create storage directory: %1").arg(directory));

    m_databasePath = QDir(directory).filePath(QStringLiteral("thatdoit.sqlite3"));
    m_connectionName = QStringLiteral("thatdoit_%1").arg(createId());
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(m_databasePath);
    m_db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));

    auto failOpen = [this](QString *message, const QString &text) {
        m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
        return reject(message, text);
    };

    if (!m_db.open())
        return failOpen(errorMessage, QStringLiteral("Cannot open SQLite database: %1").arg(m_db.lastError().text()));
    if (!executeSql(m_db, QStringLiteral("PRAGMA foreign_keys = ON"), errorMessage)) {
        const QString error = errorMessage ? *errorMessage : QStringLiteral("Cannot enable foreign keys.");
        return failOpen(errorMessage, error);
    }
    if (!executeSql(m_db, QStringLiteral("PRAGMA journal_mode = WAL"), errorMessage)) {
        const QString error = errorMessage ? *errorMessage : QStringLiteral("Cannot enable SQLite WAL.");
        return failOpen(errorMessage, error);
    }
    if (!executeSql(m_db, QStringLiteral("PRAGMA synchronous = NORMAL"), errorMessage)) {
        const QString error = errorMessage ? *errorMessage : QStringLiteral("Cannot configure SQLite synchronization.");
        return failOpen(errorMessage, error);
    }
    if (!migrate(errorMessage) || !ensureIdentity(errorMessage) || !ensureBuiltInDiary(errorMessage)) {
        const QString error = errorMessage ? *errorMessage : QStringLiteral("Cannot initialize SQLite database.");
        return failOpen(errorMessage, error);
    }
    m_attachmentStore = std::make_unique<AttachmentStore>(directory);
    if (!m_attachmentStore->open(errorMessage)) {
        const QString error = errorMessage ? *errorMessage : QStringLiteral("Cannot initialize attachment storage.");
        return failOpen(errorMessage, error);
    }

    m_open = true;
    return accept(errorMessage);
}

bool SqliteRepository::isOpen() const
{
    return m_open && m_db.isOpen();
}

QString SqliteRepository::databasePath() const
{
    return m_databasePath;
}

int SqliteRepository::schemaVersion() const
{
    return m_schemaVersion;
}

Id SqliteRepository::deviceId() const
{
    return m_deviceId;
}

Id SqliteRepository::authorId() const
{
    return m_authorId;
}

bool SqliteRepository::migrate(QString *errorMessage)
{
    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;

    if (!executeSql(m_db, QStringLiteral(
            "CREATE TABLE IF NOT EXISTS schema_migrations ("
            "version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)"), errorMessage)) {
        return false;
    }

    int currentVersion = 0;
    {
        QSqlQuery query(m_db);
        if (!query.exec(QStringLiteral("SELECT COALESCE(MAX(version), 0) FROM schema_migrations")))
            return reject(errorMessage, queryError(query, QStringLiteral("Cannot read schema version.")));
        if (query.next())
            currentVersion = query.value(0).toInt();
    }
    if (currentVersion > CurrentDatabaseVersion)
        return reject(errorMessage, QStringLiteral("Database schema is newer than this application."));

    if (currentVersion < 1) {
        const QStringList statements = {
            QStringLiteral(
                "CREATE TABLE metadata ("
                "key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
            QStringLiteral(
                "CREATE TABLE spaces ("
                "id TEXT PRIMARY KEY, "
                "name TEXT NOT NULL, "
                "kind TEXT NOT NULL CHECK(kind IN ('diary', 'category')), "
                "sync_scope TEXT NOT NULL CHECK(sync_scope IN ('local_only', 'user_devices')), "
                "created_at TEXT NOT NULL)"),
            QStringLiteral(
                "CREATE TABLE entries ("
                "id TEXT PRIMARY KEY, "
                "space_id TEXT NOT NULL REFERENCES spaces(id), "
                "parent_id TEXT REFERENCES entries(id), "
                "kind TEXT NOT NULL CHECK(kind IN ('point', 'task')), "
                "text TEXT NOT NULL, "
                "description TEXT, "
                "date TEXT NOT NULL, "
                "time TEXT, "
                "position INTEGER NOT NULL CHECK(position >= 0), "
                "completed_at TEXT, "
                "created_at TEXT NOT NULL, "
                "deleted_at TEXT)"),
            QStringLiteral("CREATE INDEX entries_day ON entries(space_id, date, deleted_at)"),
            QStringLiteral("CREATE INDEX entries_parent ON entries(parent_id)"),
            QStringLiteral(
                "CREATE TABLE operations ("
                "op_id TEXT PRIMARY KEY, "
                "schema_version INTEGER NOT NULL, "
                "device_id TEXT NOT NULL, "
                "sequence INTEGER NOT NULL, "
                "author_id TEXT NOT NULL, "
                "space_id TEXT NOT NULL, "
                "entity_id TEXT NOT NULL, "
                "type TEXT NOT NULL, "
                "payload TEXT NOT NULL, "
                "causal_state TEXT NOT NULL, "
                "created_at TEXT NOT NULL, "
                "UNIQUE(device_id, sequence))"),
            QStringLiteral(
                "CREATE TABLE received_sequences ("
                "device_id TEXT PRIMARY KEY, "
                "sequence INTEGER NOT NULL)"),
            QStringLiteral(
                "CREATE TRIGGER operations_never_update "
                "BEFORE UPDATE ON operations "
                "BEGIN SELECT RAISE(ABORT, 'operations are immutable'); END"),
            QStringLiteral(
                "CREATE TRIGGER operations_never_delete "
                "BEFORE DELETE ON operations "
                "BEGIN SELECT RAISE(ABORT, 'operations are immutable'); END"),
        };
        for (const QString &statement : statements) {
            if (!executeSql(m_db, statement, errorMessage))
                return false;
        }
        if (!executeSql(m_db,
                QStringLiteral("INSERT INTO schema_migrations(version, applied_at) VALUES(1, ?)"),
                {dateTimeToDb(utcNow())}, errorMessage)) {
            return false;
        }
        currentVersion = 1;
    }

    if (currentVersion < 2) {
        const QStringList statements = {
            QStringLiteral(
                "CREATE TABLE attachments ("
                "entry_id TEXT NOT NULL REFERENCES entries(id), "
                "sha256 TEXT NOT NULL, "
                "size INTEGER NOT NULL CHECK(size > 0), "
                "mime_type TEXT NOT NULL, "
                "display_name TEXT NOT NULL, "
                "created_at TEXT NOT NULL, "
                "PRIMARY KEY(entry_id, sha256))"),
            QStringLiteral("CREATE INDEX attachments_hash ON attachments(sha256)"),
        };
        for (const QString &statement : statements) {
            if (!executeSql(m_db, statement, errorMessage))
                return false;
        }
        if (!executeSql(m_db,
                QStringLiteral("INSERT INTO schema_migrations(version, applied_at) VALUES(2, ?)"),
                {dateTimeToDb(utcNow())}, errorMessage)) {
            return false;
        }
        currentVersion = 2;
    }

    if (currentVersion < 3) {
        if (!executeSql(m_db, QStringLiteral(
                "CREATE TABLE sync_conflicts ("
                "id TEXT PRIMARY KEY, "
                "space_id TEXT NOT NULL, "
                "entity_id TEXT NOT NULL, "
                "field TEXT NOT NULL, "
                "operation_ids TEXT NOT NULL, "
                "created_at TEXT NOT NULL, "
                "resolution_operation_id TEXT)"), errorMessage)) {
            return false;
        }
        if (!executeSql(m_db, QStringLiteral(
                "CREATE INDEX sync_conflicts_entity ON sync_conflicts(entity_id, field)"), errorMessage)
            || !executeSql(m_db,
                QStringLiteral("INSERT INTO schema_migrations(version, applied_at) VALUES(3, ?)"),
                {dateTimeToDb(utcNow())}, errorMessage)) {
            return false;
        }
        currentVersion = 3;
    }

    if (currentVersion < 4) {
        const QStringList statements = {
            QStringLiteral(
                "CREATE TABLE sync_devices ("
                "device_id TEXT PRIMARY KEY, "
                "owner_id TEXT NOT NULL, "
                "name TEXT NOT NULL, "
                "platform TEXT NOT NULL, "
                "device_key BLOB NOT NULL, "
                "revoked INTEGER NOT NULL DEFAULT 0, "
                "last_seen_at TEXT, "
                "last_synced_at TEXT)"),
            QStringLiteral(
                "CREATE TABLE sync_excluded_ranges ("
                "device_id TEXT NOT NULL, "
                "first_sequence INTEGER NOT NULL CHECK(first_sequence > 0), "
                "last_sequence INTEGER NOT NULL CHECK(last_sequence >= first_sequence), "
                "PRIMARY KEY(device_id, first_sequence, last_sequence))"),
            QStringLiteral(
                "CREATE INDEX sync_excluded_sequence "
                "ON sync_excluded_ranges(device_id, first_sequence, last_sequence)"),
        };
        for (const QString &statement : statements) {
            if (!executeSql(m_db, statement, errorMessage))
                return false;
        }
        if (!executeSql(m_db,
                QStringLiteral("INSERT INTO schema_migrations(version, applied_at) VALUES(4, ?)"),
                {dateTimeToDb(utcNow())}, errorMessage)) {
            return false;
        }
        currentVersion = 4;
    }

    if (currentVersion < 5) {
        if (!executeSql(m_db, QStringLiteral(
                "ALTER TABLE sync_devices ADD COLUMN synchronized_state TEXT NOT NULL DEFAULT '{}'"), errorMessage)
            || !executeSql(m_db,
                QStringLiteral("INSERT INTO schema_migrations(version, applied_at) VALUES(5, ?)"),
                {dateTimeToDb(utcNow())}, errorMessage)) {
            return false;
        }
        currentVersion = 5;
    }

    if (currentVersion < 6) {
        if (!executeSql(m_db, QStringLiteral(
                "CREATE TABLE sync_pairing_baselines ("
                "device_id TEXT PRIMARY KEY, "
                "sequence INTEGER NOT NULL CHECK(sequence > 0))"), errorMessage)
            || !executeSql(m_db,
                QStringLiteral("INSERT INTO schema_migrations(version, applied_at) VALUES(6, ?)"),
                {dateTimeToDb(utcNow())}, errorMessage)) {
            return false;
        }
        currentVersion = 6;
    }

    if (currentVersion < 7) {
        if (!executeSql(m_db, QStringLiteral("ALTER TABLE spaces ADD COLUMN deleted_at TEXT"), errorMessage)
            || !executeSql(m_db, QStringLiteral(
                "CREATE INDEX spaces_active ON spaces(deleted_at, sync_scope)"), errorMessage)
            || !executeSql(m_db,
                QStringLiteral("INSERT INTO schema_migrations(version, applied_at) VALUES(7, ?)"),
                {dateTimeToDb(utcNow())}, errorMessage)) {
            return false;
        }
        currentVersion = 7;
    }

    m_schemaVersion = currentVersion;
    return transaction.commit(errorMessage);
}

bool SqliteRepository::ensureIdentity(QString *errorMessage)
{
    QMap<QString, QString> values;
    {
        QSqlQuery query(m_db);
        if (!query.exec(QStringLiteral("SELECT key, value FROM metadata WHERE key IN ('device_id', 'author_id')")))
            return reject(errorMessage, queryError(query, QStringLiteral("Cannot read local identity.")));
        while (query.next())
            values.insert(query.value(0).toString(), query.value(1).toString());
    }

    const Id existingDevice = values.value(QStringLiteral("device_id"));
    const Id existingAuthor = values.value(QStringLiteral("author_id"));
    if ((!existingDevice.isEmpty() && !isValidId(existingDevice))
        || (!existingAuthor.isEmpty() && !isValidId(existingAuthor))) {
        return reject(errorMessage, QStringLiteral("Stored local identity is invalid."));
    }
    if ((!m_requestedIdentity.deviceId.isEmpty() && !isValidId(m_requestedIdentity.deviceId))
        || (!m_requestedIdentity.authorId.isEmpty() && !isValidId(m_requestedIdentity.authorId))) {
        return reject(errorMessage, QStringLiteral("Requested local identity must use non-nil UUIDs."));
    }
    if ((!existingDevice.isEmpty() && !m_requestedIdentity.deviceId.isEmpty()
            && existingDevice != m_requestedIdentity.deviceId)
        || (!existingAuthor.isEmpty() && !m_requestedIdentity.authorId.isEmpty()
            && existingAuthor != m_requestedIdentity.authorId)) {
        return reject(errorMessage, QStringLiteral("Requested identity does not match this database."));
    }

    m_deviceId = existingDevice.isEmpty()
        ? (m_requestedIdentity.deviceId.isEmpty() ? createId() : m_requestedIdentity.deviceId)
        : existingDevice;
    m_authorId = existingAuthor.isEmpty()
        ? (m_requestedIdentity.authorId.isEmpty() ? createId() : m_requestedIdentity.authorId)
        : existingAuthor;

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("INSERT OR IGNORE INTO metadata(key, value) VALUES('device_id', ?)"),
            {m_deviceId}, errorMessage)
        || !executeSql(m_db, QStringLiteral("INSERT OR IGNORE INTO metadata(key, value) VALUES('author_id', ?)"),
            {m_authorId}, errorMessage)) {
        return false;
    }
    return transaction.commit(errorMessage);
}

bool SqliteRepository::ensureBuiltInDiary(QString *errorMessage)
{
    {
        QSqlQuery query(m_db);
        query.prepare(QStringLiteral("SELECT kind FROM spaces WHERE id = ?"));
        query.addBindValue(builtInDiaryId());
        if (!query.exec())
            return reject(errorMessage, queryError(query, QStringLiteral("Cannot check the built-in diary.")));
        if (query.next()) {
            if (query.value(0).toString() != QStringLiteral("diary"))
                return reject(errorMessage, QStringLiteral("The reserved diary identifier belongs to a category."));
            return true;
        }
    }

    Space diary;
    diary.id = builtInDiaryId();
    diary.name = QStringLiteral("Ежедневник");
    diary.kind = Space::Kind::Diary;
    diary.syncScope = Space::SyncScope::UserDevices;
    diary.createdAt = utcNow();
    return insertSpaceRecord(diary, errorMessage);
}

QVector<Space> SqliteRepository::spaces() const
{
    QVector<Space> result;
    if (!isOpen())
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT %1 FROM spaces WHERE deleted_at IS NULL "
            "ORDER BY CASE kind WHEN 'diary' THEN 0 ELSE 1 END, name COLLATE NOCASE, id").arg(SpaceColumns))) {
        return result;
    }
    while (query.next())
        result.push_back(readSpace(query));
    return result;
}

std::optional<Space> SqliteRepository::space(const Id &spaceId) const
{
    return spaceRecord(spaceId, false);
}

std::optional<Space> SqliteRepository::spaceRecord(const Id &spaceId, bool includeDeleted) const
{
    if (!isOpen())
        return std::nullopt;
    QString statement = QStringLiteral("SELECT %1 FROM spaces WHERE id = ?").arg(SpaceColumns);
    if (!includeDeleted)
        statement += QStringLiteral(" AND deleted_at IS NULL");
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(statement);
    query.addBindValue(spaceId);
    if (!query.exec() || !query.next())
        return std::nullopt;
    return readSpace(query);
}

QVector<Entry> SqliteRepository::entries(
    const Id &spaceId, const QDate &date, bool includeCompleted) const
{
    QVector<Entry> result;
    if (!isOpen() || !date.isValid())
        return result;
    QString statement = QStringLiteral("SELECT %1 FROM entries WHERE space_id = ? AND date = ? AND deleted_at IS NULL").arg(EntryColumns);
    if (!includeCompleted)
        statement += QStringLiteral(" AND completed_at IS NULL");
    statement += QStringLiteral(
        " ORDER BY "
        "CASE WHEN parent_id IS NULL THEN position ELSE COALESCE((SELECT p.position FROM entries p WHERE p.id = entries.parent_id), position) END, "
        "CASE WHEN parent_id IS NULL THEN created_at ELSE COALESCE((SELECT p.created_at FROM entries p WHERE p.id = entries.parent_id), created_at) END, "
        "CASE WHEN parent_id IS NULL THEN id ELSE parent_id END, "
        "CASE WHEN parent_id IS NULL THEN 0 ELSE 1 END, position, created_at, id");
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(statement);
    query.addBindValue(spaceId);
    query.addBindValue(date.toString(Qt::ISODate));
    if (!query.exec())
        return result;
    while (query.next())
        result.push_back(readEntry(query));
    return result;
}

std::optional<Entry> SqliteRepository::entryRecord(
    const Id &entryId, bool includeDeleted, bool *deleted) const
{
    if (deleted)
        *deleted = false;
    if (!isOpen())
        return std::nullopt;
    QString statement = QStringLiteral("SELECT %1 FROM entries WHERE id = ?").arg(EntryColumns);
    if (!includeDeleted)
        statement += QStringLiteral(" AND deleted_at IS NULL");
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(statement);
    query.addBindValue(entryId);
    if (!query.exec() || !query.next())
        return std::nullopt;
    if (deleted)
        *deleted = !query.value(11).isNull();
    return readEntry(query);
}

std::optional<Entry> SqliteRepository::entry(const Id &entryId) const
{
    return entryRecord(entryId, false);
}

QVector<Entry> SqliteRepository::childEntries(const Id &parentId, bool includeDeleted) const
{
    QVector<Entry> result;
    if (!isOpen())
        return result;
    QString statement = QStringLiteral("SELECT %1 FROM entries WHERE parent_id = ?").arg(EntryColumns);
    if (!includeDeleted)
        statement += QStringLiteral(" AND deleted_at IS NULL");
    statement += QStringLiteral(" ORDER BY position, created_at, id");
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(statement);
    query.addBindValue(parentId);
    if (!query.exec())
        return result;
    while (query.next())
        result.push_back(readEntry(query));
    return result;
}

bool SqliteRepository::hasChildren(const Id &entryId) const
{
    if (!isOpen())
        return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT 1 FROM entries WHERE parent_id = ? LIMIT 1"));
    query.addBindValue(entryId);
    return query.exec() && query.next();
}

DaySummary SqliteRepository::daySummary(const Id &spaceId, const QDate &date) const
{
    DaySummary result;
    result.date = date;
    if (!isOpen() || !date.isValid())
        return result;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "SELECT COUNT(*), COALESCE(SUM(CASE WHEN completed_at IS NOT NULL THEN 1 ELSE 0 END), 0) "
        "FROM entries WHERE space_id = ? AND date = ? AND parent_id IS NULL AND deleted_at IS NULL"));
    query.addBindValue(spaceId);
    query.addBindValue(date.toString(Qt::ISODate));
    if (query.exec() && query.next()) {
        result.total = query.value(0).toInt();
        result.completed = query.value(1).toInt();
    }
    return result;
}

QVector<DaySummary> SqliteRepository::history(const Id &spaceId, int limit) const
{
    QVector<DaySummary> result;
    if (!isOpen() || limit <= 0)
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT date, COUNT(*), COALESCE(SUM(CASE WHEN completed_at IS NOT NULL THEN 1 ELSE 0 END), 0) "
        "FROM entries WHERE space_id = ? AND parent_id IS NULL AND deleted_at IS NULL "
        "GROUP BY date ORDER BY date DESC LIMIT ?"));
    query.addBindValue(spaceId);
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next()) {
        DaySummary summary;
        summary.date = QDate::fromString(query.value(0).toString(), Qt::ISODate);
        summary.total = query.value(1).toInt();
        summary.completed = query.value(2).toInt();
        result.push_back(summary);
    }
    return result;
}

QVector<Entry> SqliteRepository::upcomingEntries(const QDate &fromDate, int limit) const
{
    QVector<Entry> result;
    if (!isOpen() || !fromDate.isValid() || limit <= 0)
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT %1 FROM entries WHERE parent_id IS NULL AND deleted_at IS NULL "
        "AND completed_at IS NULL AND date >= ? "
        "ORDER BY date, CASE WHEN time IS NULL THEN 1 ELSE 0 END, time, position, created_at, id LIMIT ?").arg(EntryColumns));
    query.addBindValue(fromDate.toString(Qt::ISODate));
    query.addBindValue(limit);
    if (!query.exec())
        return result;
    while (query.next())
        result.push_back(readEntry(query));
    return result;
}

QVector<Entry> SqliteRepository::search(const QString &queryText) const
{
    QVector<Entry> result;
    const QString needle = queryText.trimmed();
    if (!isOpen() || needle.isEmpty())
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT %1 FROM entries WHERE deleted_at IS NULL "
            "ORDER BY date DESC, position, created_at, id").arg(EntryColumns))) {
        return result;
    }
    while (query.next()) {
        Entry candidate = readEntry(query);
        if (candidate.text.contains(needle, Qt::CaseInsensitive)
            || (!candidate.description.isNull()
                && candidate.description.contains(needle, Qt::CaseInsensitive))) {
            result.push_back(candidate);
        }
    }
    return result;
}

bool SqliteRepository::insertSpaceRecord(const Space &space, QString *errorMessage)
{
    return executeSql(m_db,
        QStringLiteral(
            "INSERT INTO spaces(id, name, kind, sync_scope, created_at, deleted_at) VALUES(?, ?, ?, ?, ?, ?)"),
        {space.id, space.name, spaceKindToDb(space.kind), syncScopeToDb(space.syncScope),
            dateTimeToDb(space.createdAt), nullableDateTime(space.deletedAt)}, errorMessage);
}

bool SqliteRepository::createSpace(const Space &space, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (!validate(space, errorMessage))
        return false;
    if (space.kind != Space::Kind::Category || space.id == builtInDiaryId()
        || !space.deletedAt.isNull())
        return reject(errorMessage, QStringLiteral("Only active flat category spaces can be created explicitly."));
    if (spaceRecord(space.id, true))
        return reject(errorMessage, QStringLiteral("A space with this identifier already exists."));

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!insertSpaceRecord(space, errorMessage))
        return false;
    const Operation operation = makeLocalOperation(space.id, space.id, QStringLiteral("space.create"),
        QJsonObject{
            {QStringLiteral("name"), space.name},
            {QStringLiteral("kind"), spaceKindToDb(space.kind)},
            {QStringLiteral("sync_scope"), syncScopeToDb(space.syncScope)},
            {QStringLiteral("created_at"), dateTimeToDb(space.createdAt)},
        }, space.createdAt);
    if (!appendLocalInTransaction(operation, errorMessage) || !transaction.commit(errorMessage))
        return false;
    emit spacesChanged();
    return accept(errorMessage);
}

bool SqliteRepository::renameSpace(const Id &spaceId, const QString &name, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (name.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Space name must not be empty."));
    const auto current = space(spaceId);
    if (!current)
        return reject(errorMessage, QStringLiteral("Space does not exist."));
    if (current->name == name)
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("UPDATE spaces SET name = ? WHERE id = ?"), {name, spaceId}, errorMessage))
        return false;
    if (!appendLocalInTransaction(makeLocalOperation(spaceId, spaceId, QStringLiteral("space.rename"),
            QJsonObject{{QStringLiteral("name"), name}}, utcNow()), errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    emit spacesChanged();
    return accept(errorMessage);
}

bool SqliteRepository::setSpaceSyncScope(
    const Id &spaceId, Space::SyncScope syncScope, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (syncScope != Space::SyncScope::LocalOnly && syncScope != Space::SyncScope::UserDevices)
        return reject(errorMessage, QStringLiteral("Space synchronization scope is unknown."));
    const auto current = space(spaceId);
    if (!current)
        return reject(errorMessage, QStringLiteral("Space does not exist."));
    if (current->syncScope == syncScope)
        return accept(errorMessage);
    {
        QSqlQuery paired(m_db);
        paired.setForwardOnly(true);
        if (!paired.exec(QStringLiteral("SELECT 1 FROM sync_devices WHERE revoked = 0 LIMIT 1")))
            return reject(errorMessage, queryError(paired, QStringLiteral("Cannot check paired devices.")));
        if (paired.next()) {
            return reject(errorMessage,
                QStringLiteral("The space scope is fixed after pairing. Create a new space with the desired scope; remote copies are never removed implicitly."));
        }
    }

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("UPDATE spaces SET sync_scope = ? WHERE id = ?"),
            {syncScopeToDb(syncScope), spaceId}, errorMessage)) {
        return false;
    }
    if (!appendLocalInTransaction(makeLocalOperation(spaceId, spaceId, QStringLiteral("space.set_sync_scope"),
            QJsonObject{{QStringLiteral("sync_scope"), syncScopeToDb(syncScope)}}, utcNow()), errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    emit spacesChanged();
    return accept(errorMessage);
}

bool SqliteRepository::deleteSpace(const Id &spaceId, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    const auto current = spaceRecord(spaceId, true);
    if (!current)
        return reject(errorMessage, QStringLiteral("Space does not exist."));
    if (current->kind != Space::Kind::Category || spaceId == builtInDiaryId())
        return reject(errorMessage, QStringLiteral("The built-in diary cannot be deleted."));
    if (!current->deletedAt.isNull())
        return accept(errorMessage);

    const QDateTime now = utcNow();
    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("UPDATE spaces SET deleted_at = ? WHERE id = ?"),
            {dateTimeToDb(now), spaceId}, errorMessage)
        || !executeSql(m_db, QStringLiteral(
            "UPDATE entries SET deleted_at = ? WHERE space_id = ? AND deleted_at IS NULL"),
            {dateTimeToDb(now), spaceId}, errorMessage)
        || !appendLocalInTransaction(makeLocalOperation(spaceId, spaceId, QStringLiteral("space.delete"),
            QJsonObject{{QStringLiteral("deleted_at"), dateTimeToDb(now)}}, now), errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    emit spacesChanged();
    emit entriesChanged(spaceId, QDate());
    return accept(errorMessage);
}

bool SqliteRepository::clearAllData(QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));

    m_open = false;
    m_attachmentStore.reset();
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
    m_connectionName.clear();
    m_deviceId.clear();
    m_authorId.clear();
    m_schemaVersion = 0;

    const QDir directory(m_paths->dataDirectory());
    const QStringList files = {
        m_databasePath,
        m_databasePath + QStringLiteral("-wal"),
        m_databasePath + QStringLiteral("-shm"),
        directory.filePath(QStringLiteral("device-sync.key")),
    };
    for (const QString &path : files) {
        if (!QFileInfo::exists(path) || QFile::remove(path))
            continue;
        open();
        return reject(errorMessage, QStringLiteral("Cannot delete application data file: %1").arg(path));
    }
    for (const QString &name : {QStringLiteral("blobs"), QStringLiteral("blob-tmp")}) {
        QDir dataDirectory(directory.filePath(name));
        if (!dataDirectory.exists() || dataDirectory.removeRecursively())
            continue;
        open();
        return reject(errorMessage, QStringLiteral("Cannot delete attachment directory: %1").arg(dataDirectory.path()));
    }

    if (!open(errorMessage))
        return false;
    emit spacesChanged();
    emit entriesChanged(builtInDiaryId(), QDate());
    return accept(errorMessage);
}

} // namespace ThatDoIt

namespace ThatDoIt {
namespace {

QJsonObject entryPayload(const Entry &entry)
{
    return QJsonObject{
        {QStringLiteral("parent_id"), entry.parentId.isNull() ? QJsonValue(QJsonValue::Null) : QJsonValue(entry.parentId)},
        {QStringLiteral("kind"), entryKindToDb(entry.kind)},
        {QStringLiteral("text"), entry.text},
        {QStringLiteral("description"), entry.description.isNull() ? QJsonValue(QJsonValue::Null) : QJsonValue(entry.description)},
        {QStringLiteral("date"), entry.date.toString(Qt::ISODate)},
        {QStringLiteral("time"), entry.time.isNull() ? QJsonValue(QJsonValue::Null) : QJsonValue(timeToDb(entry.time))},
        {QStringLiteral("position"), static_cast<double>(entry.position)},
        {QStringLiteral("completed_at"), entry.completedAt.isNull() ? QJsonValue(QJsonValue::Null) : QJsonValue(dateTimeToDb(entry.completedAt))},
        {QStringLiteral("created_at"), dateTimeToDb(entry.createdAt)},
    };
}

QJsonObject attachmentPayload(const AttachmentMetadata &metadata)
{
    return QJsonObject{
        {QStringLiteral("sha256"), metadata.sha256},
        {QStringLiteral("size"), static_cast<double>(metadata.size)},
        {QStringLiteral("mime_type"), metadata.mimeType},
        {QStringLiteral("display_name"), metadata.displayName},
    };
}

std::optional<AttachmentMetadata> attachmentFromPayload(const Operation &operation, QString *errorMessage)
{
    const QJsonObject &payload = operation.payload;
    const QStringList required = {
        QStringLiteral("sha256"), QStringLiteral("size"),
        QStringLiteral("mime_type"), QStringLiteral("display_name"),
    };
    for (const QString &field : required) {
        if (!payload.contains(field)) {
            reject(errorMessage, QStringLiteral("entry.attachment_add payload misses %1.").arg(field));
            return std::nullopt;
        }
    }
    const QJsonValue sizeValue = payload.value(QStringLiteral("size"));
    if (!sizeValue.isDouble() || sizeValue.toDouble() <= 0
        || sizeValue.toDouble() > AttachmentPolicy::MaximumImageBytes
        || sizeValue.toDouble() != std::floor(sizeValue.toDouble())) {
        reject(errorMessage, QStringLiteral("Attachment size must be an integer within the 20 MiB limit."));
        return std::nullopt;
    }

    AttachmentMetadata metadata;
    metadata.sha256 = payload.value(QStringLiteral("sha256")).toString();
    metadata.size = static_cast<qint64>(sizeValue.toDouble());
    metadata.mimeType = payload.value(QStringLiteral("mime_type")).toString();
    metadata.displayName = payload.value(QStringLiteral("display_name")).toString();
    if (!validate(metadata, errorMessage))
        return std::nullopt;
    return metadata;
}

std::optional<Entry> entryFromPayload(const Operation &operation, QString *errorMessage)
{
    const QJsonObject &payload = operation.payload;
    const QStringList required = {
        QStringLiteral("parent_id"), QStringLiteral("kind"), QStringLiteral("text"),
        QStringLiteral("description"), QStringLiteral("date"), QStringLiteral("time"),
        QStringLiteral("position"), QStringLiteral("completed_at"), QStringLiteral("created_at"),
    };
    for (const QString &field : required) {
        if (!payload.contains(field))
            return reject(errorMessage, QStringLiteral("entry.create payload misses %1.").arg(field)), std::nullopt;
    }

    const QString kind = payload.value(QStringLiteral("kind")).toString();
    if (kind != QStringLiteral("point") && kind != QStringLiteral("task")) {
        reject(errorMessage, QStringLiteral("entry.create payload has an unknown kind."));
        return std::nullopt;
    }
    const QJsonValue positionValue = payload.value(QStringLiteral("position"));
    if (!positionValue.isDouble() || positionValue.toDouble() < 0
        || positionValue.toDouble() > static_cast<double>(std::numeric_limits<qint64>::max())
        || positionValue.toDouble() != std::floor(positionValue.toDouble())) {
        reject(errorMessage, QStringLiteral("entry.create payload has an invalid position."));
        return std::nullopt;
    }

    Entry entry;
    entry.id = operation.entityId;
    entry.spaceId = operation.spaceId;
    entry.parentId = payload.value(QStringLiteral("parent_id")).isNull()
        ? QString()
        : payload.value(QStringLiteral("parent_id")).toString();
    entry.kind = entryKindFromDb(kind);
    entry.text = payload.value(QStringLiteral("text")).toString();
    entry.description = payload.value(QStringLiteral("description")).isNull()
        ? QString()
        : payload.value(QStringLiteral("description")).toString();
    entry.date = QDate::fromString(payload.value(QStringLiteral("date")).toString(), Qt::ISODate);
    entry.time = payload.value(QStringLiteral("time")).isNull()
        ? QTime()
        : timeFromDb(payload.value(QStringLiteral("time")).toString());
    entry.position = static_cast<qint64>(positionValue.toDouble());
    entry.completedAt = payload.value(QStringLiteral("completed_at")).isNull()
        ? QDateTime()
        : dateTimeFromDb(payload.value(QStringLiteral("completed_at")).toString());
    entry.createdAt = dateTimeFromDb(payload.value(QStringLiteral("created_at")).toString());
    if (!validate(entry, errorMessage))
        return std::nullopt;
    return entry;
}

std::optional<QVector<Entry>> diaryEntriesFromSnapshot(const QJsonObject &snapshot, QString *errorMessage)
{
    if (snapshot.value(QStringLiteral("space_id")).toString() != SqliteRepository::builtInDiaryId()
        || !snapshot.value(QStringLiteral("entries")).isArray()
        || !snapshot.value(QStringLiteral("source_state")).isObject()) {
        reject(errorMessage, QStringLiteral("The diary snapshot has an invalid structure."));
        return std::nullopt;
    }
    const QJsonObject sourceState = snapshot.value(QStringLiteral("source_state")).toObject();
    for (auto it = sourceState.constBegin(); it != sourceState.constEnd(); ++it) {
        bool ok = false;
        const quint64 sequence = it.value().toString().toULongLong(&ok);
        if (!isValidId(it.key()) || !ok || sequence == 0) {
            reject(errorMessage, QStringLiteral("The diary snapshot contains an invalid source state."));
            return std::nullopt;
        }
    }

    QVector<Entry> result;
    QSet<Id> identifiers;
    const QJsonArray values = snapshot.value(QStringLiteral("entries")).toArray();
    for (const QJsonValue &value : values) {
        if (!value.isObject()) {
            reject(errorMessage, QStringLiteral("The diary snapshot contains an invalid entry."));
            return std::nullopt;
        }
        const QJsonObject object = value.toObject();
        Operation wrapper;
        wrapper.type = QStringLiteral("entry.create");
        wrapper.spaceId = SqliteRepository::builtInDiaryId();
        wrapper.entityId = object.value(QStringLiteral("id")).toString();
        wrapper.payload = object;
        const auto entry = entryFromPayload(wrapper, errorMessage);
        if (!entry || identifiers.contains(entry->id)) {
            if (entry)
                reject(errorMessage, QStringLiteral("The diary snapshot contains duplicate entry identifiers."));
            return std::nullopt;
        }
        identifiers.insert(entry->id);
        result.push_back(*entry);
    }
    for (const Entry &entry : result) {
        if (entry.parentId.isNull())
            continue;
        const auto parent = std::find_if(result.cbegin(), result.cend(), [&entry](const Entry &candidate) {
            return candidate.id == entry.parentId;
        });
        if (parent == result.cend() || !parent->isTopLevel() || parent->kind != entry.kind
            || parent->date != entry.date) {
            reject(errorMessage, QStringLiteral("The diary snapshot violates the parent entry contract."));
            return std::nullopt;
        }
    }
    return result;
}

QVector<Entry> parentsBeforeChildren(const QVector<Entry> &entries)
{
    QVector<Entry> result;
    for (const Entry &entry : entries) {
        if (entry.isTopLevel())
            result.push_back(entry);
    }
    for (const Entry &entry : entries) {
        if (!entry.isTopLevel())
            result.push_back(entry);
    }
    return result;
}

struct SharedSnapshotEntry
{
    Entry entry;
    QDateTime deletedAt;
    QVector<AttachmentMetadata> attachments;
};

struct SharedSnapshotSpace
{
    Space space;
    QVector<SharedSnapshotEntry> entries;
};

std::optional<QVector<SharedSnapshotSpace>> sharedSpacesFromSnapshot(
    const QJsonObject &snapshot, QString *errorMessage)
{
    if (snapshot.value(QStringLiteral("snapshot_version")).toInt() != 1
        || !snapshot.value(QStringLiteral("source_state")).isObject()
        || !snapshot.value(QStringLiteral("spaces")).isArray()) {
        reject(errorMessage, QStringLiteral("The shared snapshot has an invalid structure."));
        return std::nullopt;
    }
    const QJsonObject sourceState = snapshot.value(QStringLiteral("source_state")).toObject();
    for (auto it = sourceState.constBegin(); it != sourceState.constEnd(); ++it) {
        bool ok = false;
        const quint64 sequence = it.value().toString().toULongLong(&ok);
        if (!isValidId(it.key()) || !ok || sequence == 0
            || sequence > static_cast<quint64>(std::numeric_limits<qint64>::max())) {
            reject(errorMessage, QStringLiteral("The shared snapshot contains an invalid source state."));
            return std::nullopt;
        }
    }

    QVector<SharedSnapshotSpace> result;
    QSet<Id> spaceIds;
    QSet<Id> entryIds;
    bool diaryFound = false;
    for (const QJsonValue &spaceValue : snapshot.value(QStringLiteral("spaces")).toArray()) {
        if (!spaceValue.isObject()) {
            reject(errorMessage, QStringLiteral("The shared snapshot contains an invalid space."));
            return std::nullopt;
        }
        const QJsonObject spaceObject = spaceValue.toObject();
        SharedSnapshotSpace snapshotSpace;
        snapshotSpace.space.id = spaceObject.value(QStringLiteral("id")).toString();
        snapshotSpace.space.name = spaceObject.value(QStringLiteral("name")).toString();
        snapshotSpace.space.kind = spaceKindFromDb(spaceObject.value(QStringLiteral("kind")).toString());
        snapshotSpace.space.syncScope = syncScopeFromDb(spaceObject.value(QStringLiteral("sync_scope")).toString());
        snapshotSpace.space.createdAt = dateTimeFromDb(spaceObject.value(QStringLiteral("created_at")).toString());
        const QJsonValue spaceDeleted = spaceObject.value(QStringLiteral("deleted_at"));
        if (!spaceDeleted.isNull())
            snapshotSpace.space.deletedAt = dateTimeFromDb(spaceDeleted.toString());
        const QString kind = spaceObject.value(QStringLiteral("kind")).toString();
        if (!validate(snapshotSpace.space, errorMessage)
            || snapshotSpace.space.syncScope != Space::SyncScope::UserDevices
            || (kind != QStringLiteral("diary") && kind != QStringLiteral("category"))
            || (!spaceDeleted.isNull() && !snapshotSpace.space.deletedAt.isValid())
            || spaceIds.contains(snapshotSpace.space.id)
            || !spaceObject.value(QStringLiteral("entries")).isArray()) {
            if (errorMessage && errorMessage->isEmpty())
                *errorMessage = QStringLiteral("The shared snapshot contains a duplicate or invalid space.");
            return std::nullopt;
        }
        if (snapshotSpace.space.kind == Space::Kind::Diary) {
            if (diaryFound || snapshotSpace.space.id != SqliteRepository::builtInDiaryId()
                || !snapshotSpace.space.deletedAt.isNull()) {
                reject(errorMessage, QStringLiteral("The shared snapshot must contain one built-in diary."));
                return std::nullopt;
            }
            diaryFound = true;
        } else if (snapshotSpace.space.id == SqliteRepository::builtInDiaryId()) {
            reject(errorMessage, QStringLiteral("The built-in diary identifier belongs to a category."));
            return std::nullopt;
        }
        spaceIds.insert(snapshotSpace.space.id);

        for (const QJsonValue &entryValue : spaceObject.value(QStringLiteral("entries")).toArray()) {
            if (!entryValue.isObject()) {
                reject(errorMessage, QStringLiteral("The shared snapshot contains an invalid entry."));
                return std::nullopt;
            }
            const QJsonObject entryObject = entryValue.toObject();
            Operation wrapper;
            wrapper.type = QStringLiteral("entry.create");
            wrapper.spaceId = snapshotSpace.space.id;
            wrapper.entityId = entryObject.value(QStringLiteral("id")).toString();
            wrapper.payload = entryObject;
            const auto parsedEntry = entryFromPayload(wrapper, errorMessage);
            if (!parsedEntry || entryIds.contains(parsedEntry->id)) {
                if (parsedEntry)
                    reject(errorMessage, QStringLiteral("The shared snapshot contains duplicate entry identifiers."));
                return std::nullopt;
            }
            entryIds.insert(parsedEntry->id);
            SharedSnapshotEntry snapshotEntry;
            snapshotEntry.entry = *parsedEntry;
            const QJsonValue deletedValue = entryObject.value(QStringLiteral("deleted_at"));
            if (!deletedValue.isNull()) {
                snapshotEntry.deletedAt = dateTimeFromDb(deletedValue.toString());
                if (!snapshotEntry.deletedAt.isValid()) {
                    reject(errorMessage, QStringLiteral("The shared snapshot contains an invalid tombstone."));
                    return std::nullopt;
                }
            }
            if (!entryObject.value(QStringLiteral("attachments")).isArray()) {
                reject(errorMessage, QStringLiteral("A shared snapshot entry misses its attachment list."));
                return std::nullopt;
            }
            QSet<QString> attachmentHashes;
            for (const QJsonValue &attachmentValue : entryObject.value(QStringLiteral("attachments")).toArray()) {
                if (!attachmentValue.isObject()) {
                    reject(errorMessage, QStringLiteral("The shared snapshot contains an invalid attachment."));
                    return std::nullopt;
                }
                Operation attachmentOperation;
                attachmentOperation.type = QStringLiteral("entry.attachment_add");
                attachmentOperation.spaceId = snapshotSpace.space.id;
                attachmentOperation.entityId = parsedEntry->id;
                attachmentOperation.payload = attachmentValue.toObject();
                const auto metadata = attachmentFromPayload(attachmentOperation, errorMessage);
                if (!metadata || attachmentHashes.contains(metadata->sha256)) {
                    if (metadata)
                        reject(errorMessage, QStringLiteral("The shared snapshot contains duplicate attachments."));
                    return std::nullopt;
                }
                attachmentHashes.insert(metadata->sha256);
                snapshotEntry.attachments.push_back(*metadata);
            }
            snapshotSpace.entries.push_back(snapshotEntry);
        }

        for (const SharedSnapshotEntry &entry : snapshotSpace.entries) {
            if (entry.entry.parentId.isNull())
                continue;
            const auto parent = std::find_if(snapshotSpace.entries.cbegin(), snapshotSpace.entries.cend(),
                [&entry](const SharedSnapshotEntry &candidate) {
                    return candidate.entry.id == entry.entry.parentId;
                });
            if (parent == snapshotSpace.entries.cend() || !parent->entry.isTopLevel()
                || parent->entry.kind != entry.entry.kind || parent->entry.date != entry.entry.date) {
                reject(errorMessage, QStringLiteral("The shared snapshot violates the parent entry contract."));
                return std::nullopt;
            }
        }
        result.push_back(snapshotSpace);
    }
    if (!diaryFound) {
        reject(errorMessage, QStringLiteral("The shared snapshot does not contain the built-in diary."));
        return std::nullopt;
    }
    return result;
}

} // namespace

bool SqliteRepository::insertEntryRecord(const Entry &entry, QString *errorMessage)
{
    return executeSql(m_db,
        QStringLiteral(
            "INSERT INTO entries(id, space_id, parent_id, kind, text, description, date, time, "
            "position, completed_at, created_at, deleted_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, NULL)"),
        {entry.id, entry.spaceId, nullableString(entry.parentId), entryKindToDb(entry.kind), entry.text,
            nullableString(entry.description), entry.date.toString(Qt::ISODate), nullableTime(entry.time),
            entry.position, nullableDateTime(entry.completedAt), dateTimeToDb(entry.createdAt)},
        errorMessage);
}

bool SqliteRepository::updateEntryText(
    const Entry &entry, const QString &text, const QDateTime &now, QString *errorMessage)
{
    if (entry.text == text)
        return true;
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET text = ? WHERE id = ?"), {text, entry.id}, errorMessage))
        return false;
    return appendLocalInTransaction(makeLocalOperation(entry.spaceId, entry.id, QStringLiteral("entry.set_text"),
        QJsonObject{{QStringLiteral("text"), text}}, now), errorMessage);
}

bool SqliteRepository::updateEntryDate(
    const Entry &entry, const QDate &date, const QDateTime &now, QString *errorMessage)
{
    if (entry.date == date)
        return true;
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET date = ? WHERE id = ?"),
            {date.toString(Qt::ISODate), entry.id}, errorMessage)) {
        return false;
    }
    return appendLocalInTransaction(makeLocalOperation(entry.spaceId, entry.id, QStringLiteral("entry.set_date"),
        QJsonObject{{QStringLiteral("date"), date.toString(Qt::ISODate)}}, now), errorMessage);
}

bool SqliteRepository::updateEntryPosition(
    const Entry &entry, qint64 position, const QDateTime &now, QString *errorMessage)
{
    if (entry.position == position)
        return true;
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET position = ? WHERE id = ?"),
            {position, entry.id}, errorMessage)) {
        return false;
    }
    return appendLocalInTransaction(makeLocalOperation(entry.spaceId, entry.id, QStringLiteral("entry.set_position"),
        QJsonObject{{QStringLiteral("position"), static_cast<double>(position)}}, now), errorMessage);
}

bool SqliteRepository::updateEntryCompletion(
    const Entry &entry, bool completed, const QDateTime &now, QString *errorMessage)
{
    if (entry.isCompleted() == completed)
        return true;
    const QDateTime completedAt = completed ? now : QDateTime();
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET completed_at = ? WHERE id = ?"),
            {nullableDateTime(completedAt), entry.id}, errorMessage)) {
        return false;
    }
    return appendLocalInTransaction(makeLocalOperation(entry.spaceId, entry.id, QStringLiteral("entry.set_completed"),
        QJsonObject{{QStringLiteral("completed_at"), completedAt.isNull()
                ? QJsonValue(QJsonValue::Null)
                : QJsonValue(dateTimeToDb(completedAt))}}, now), errorMessage);
}

bool SqliteRepository::updateEntryDeletion(
    const Entry &entry, bool deleted, const QDateTime &now, QString *errorMessage)
{
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE id = ?"),
            {deleted ? QVariant(dateTimeToDb(now)) : QVariant(), entry.id}, errorMessage)) {
        return false;
    }
    return appendLocalInTransaction(makeLocalOperation(entry.spaceId, entry.id,
        deleted ? QStringLiteral("entry.delete") : QStringLiteral("entry.restore"),
        QJsonObject{{QStringLiteral("deleted_at"), deleted
                ? QJsonValue(dateTimeToDb(now))
                : QJsonValue(QJsonValue::Null)}}, now), errorMessage);
}

bool SqliteRepository::shiftSiblingsForInsert(const Entry &entry, QString *errorMessage)
{
    const QVector<Entry> dayEntries = entries(entry.spaceId, entry.date, true);
    const QDateTime now = utcNow();
    for (const Entry &sibling : dayEntries) {
        if (sibling.id == entry.id || sibling.parentId != entry.parentId)
            continue;
        if (sibling.position == std::numeric_limits<qint64>::max())
            return reject(errorMessage, QStringLiteral("Cannot allocate a position for the new first entry."));
        if (!updateEntryPosition(sibling, sibling.position + 1, now, errorMessage))
            return false;
    }
    return true;
}

bool SqliteRepository::createEntry(const Entry &requestedEntry, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    Entry newEntry = requestedEntry;
    newEntry.position = 0;
    if (!validate(newEntry, errorMessage))
        return false;
    if (!space(newEntry.spaceId))
        return reject(errorMessage, QStringLiteral("Entry space does not exist."));
    if (entryRecord(newEntry.id, true))
        return reject(errorMessage, QStringLiteral("An entry with this identifier already exists."));

    std::optional<Entry> parent;
    if (!newEntry.parentId.isNull()) {
        parent = entryRecord(newEntry.parentId, false);
        if (!parent)
            return reject(errorMessage, QStringLiteral("Parent entry does not exist or is deleted."));
        if (!parent->isTopLevel())
            return reject(errorMessage, QStringLiteral("Only one nesting level is allowed."));
        if (parent->spaceId != newEntry.spaceId || parent->date != newEntry.date)
            return reject(errorMessage, QStringLiteral("A child must belong to its parent's space and day."));
        if (parent->kind != newEntry.kind)
            return reject(errorMessage, QStringLiteral("A child must have the same kind as its parent."));
    }

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!shiftSiblingsForInsert(newEntry, errorMessage) || !insertEntryRecord(newEntry, errorMessage))
        return false;
    if (!appendLocalInTransaction(makeLocalOperation(newEntry.spaceId, newEntry.id,
            QStringLiteral("entry.create"), entryPayload(newEntry), utcNow()), errorMessage)) {
        return false;
    }

    if (parent) {
        const QVector<Entry> children = childEntries(parent->id, false);
        const bool allCompleted = !children.isEmpty()
            && std::all_of(children.cbegin(), children.cend(), [](const Entry &child) { return child.isCompleted(); });
        if (allCompleted && !parent->isCompleted()) {
            if (!updateEntryCompletion(*parent, true, utcNow(), errorMessage))
                return false;
        } else if (!newEntry.isCompleted() && parent->isCompleted()) {
            if (!updateEntryCompletion(*parent, false, utcNow(), errorMessage))
                return false;
        }
    }

    if (!transaction.commit(errorMessage))
        return false;
    emit entriesChanged(newEntry.spaceId, newEntry.date);
    return accept(errorMessage);
}

bool SqliteRepository::setEntryText(const Id &entryId, const QString &text, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (text.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Entry text must not be empty."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));
    if (current->text == text)
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!updateEntryText(*current, text, utcNow(), errorMessage) || !transaction.commit(errorMessage))
        return false;
    emit entriesChanged(current->spaceId, current->date);
    return accept(errorMessage);
}

bool SqliteRepository::setEntryDescription(
    const Id &entryId, const QString &description, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));
    if (current->kind != Entry::Kind::Task || !current->isTopLevel())
        return reject(errorMessage, QStringLiteral("Only a top-level task has a description."));
    if (current->description == description && current->description.isNull() == description.isNull())
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET description = ? WHERE id = ?"),
            {nullableString(description), entryId}, errorMessage)) {
        return false;
    }
    if (!appendLocalInTransaction(makeLocalOperation(current->spaceId, entryId,
            QStringLiteral("entry.set_description"),
            QJsonObject{{QStringLiteral("description"), description.isNull()
                    ? QJsonValue(QJsonValue::Null)
                    : QJsonValue(description)}}, utcNow()), errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    emit entriesChanged(current->spaceId, current->date);
    return accept(errorMessage);
}

bool SqliteRepository::setEntryDate(const Id &entryId, const QDate &date, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (!date.isValid())
        return reject(errorMessage, QStringLiteral("Entry date must be valid."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));
    if (!current->isTopLevel())
        return reject(errorMessage, QStringLiteral("Move the top-level parent instead of its child."));
    if (current->date == date)
        return accept(errorMessage);

    const QDate oldDate = current->date;
    const QVector<Entry> children = childEntries(entryId, true);
    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    const QDateTime now = utcNow();
    if (!updateEntryDate(*current, date, now, errorMessage))
        return false;
    for (const Entry &child : children) {
        if (!updateEntryDate(child, date, now, errorMessage))
            return false;
    }
    if (!transaction.commit(errorMessage))
        return false;
    emit entriesChanged(current->spaceId, oldDate);
    emit entriesChanged(current->spaceId, date);
    return accept(errorMessage);
}

bool SqliteRepository::setEntryTime(const Id &entryId, const QTime &time, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));
    if (current->kind != Entry::Kind::Task || !current->isTopLevel())
        return reject(errorMessage, QStringLiteral("Only a top-level task has a time."));
    if ((!time.isNull() && !time.isValid())
            || (!time.isNull() && (time.second() != 0 || time.msec() != 0)))
        return reject(errorMessage, QStringLiteral("Entry time must use HH:mm."));
    if (current->time == time && current->time.isNull() == time.isNull())
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET time = ? WHERE id = ?"),
            {nullableTime(time), entryId}, errorMessage)
        || !appendLocalInTransaction(makeLocalOperation(current->spaceId, entryId,
            QStringLiteral("entry.set_time"),
            QJsonObject{{QStringLiteral("time"), time.isNull()
                    ? QJsonValue(QJsonValue::Null) : QJsonValue(timeToDb(time))}}, utcNow()), errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    emit entriesChanged(current->spaceId, current->date);
    return accept(errorMessage);
}

bool SqliteRepository::setEntryPosition(
    const Id &entryId, qint64 position, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (position < 0)
        return reject(errorMessage, QStringLiteral("Entry position must not be negative."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));
    if (current->position == position)
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!updateEntryPosition(*current, position, utcNow(), errorMessage) || !transaction.commit(errorMessage))
        return false;
    emit entriesChanged(current->spaceId, current->date);
    return accept(errorMessage);
}

bool SqliteRepository::setEntryParent(
    const Id &entryId, const Id &parentId, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));
    if (current->parentId == parentId)
        return accept(errorMessage);

    std::optional<Entry> parent;
    if (!parentId.isNull()) {
        if (parentId == entryId)
            return reject(errorMessage, QStringLiteral("Entry cannot be its own parent."));
        parent = entryRecord(parentId, false);
        if (!parent)
            return reject(errorMessage, QStringLiteral("Parent entry does not exist or is deleted."));
        if (!parent->isTopLevel() || hasChildren(entryId))
            return reject(errorMessage, QStringLiteral("Only one nesting level is allowed."));
        if (parent->spaceId != current->spaceId || parent->kind != current->kind)
            return reject(errorMessage, QStringLiteral("Parent and child must have the same space and kind."));
        if (!current->description.isNull() || !current->time.isNull())
            return reject(errorMessage, QStringLiteral("An entry with description or time cannot become a child."));
    }

    const QDate oldDate = current->date;
    const QDate newDate = parent ? parent->date : current->date;
    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("UPDATE entries SET parent_id = ? WHERE id = ?"),
            {nullableString(parentId), entryId}, errorMessage)) {
        return false;
    }
    if (!appendLocalInTransaction(makeLocalOperation(current->spaceId, entryId, QStringLiteral("entry.set_parent"),
            QJsonObject{{QStringLiteral("parent_id"), parentId.isNull()
                    ? QJsonValue(QJsonValue::Null)
                    : QJsonValue(parentId)}}, utcNow()), errorMessage)) {
        return false;
    }
    if (oldDate != newDate && !updateEntryDate(*current, newDate, utcNow(), errorMessage))
        return false;
    if (!transaction.commit(errorMessage))
        return false;
    emit entriesChanged(current->spaceId, oldDate);
    if (newDate != oldDate)
        emit entriesChanged(current->spaceId, newDate);
    return accept(errorMessage);
}

bool SqliteRepository::setEntryCompleted(const Id &entryId, bool completed, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    const QDateTime now = utcNow();
    if (current->isTopLevel()) {
        if (!updateEntryCompletion(*current, completed, now, errorMessage))
            return false;
        const QVector<Entry> children = childEntries(entryId, false);
        for (const Entry &child : children) {
            if (!updateEntryCompletion(child, completed, now, errorMessage))
                return false;
        }
    } else {
        if (!updateEntryCompletion(*current, completed, now, errorMessage))
            return false;
        const auto parent = entryRecord(current->parentId, false);
        if (!parent)
            return reject(errorMessage, QStringLiteral("Parent entry does not exist or is deleted."));
        if (!completed) {
            if (!updateEntryCompletion(*parent, false, now, errorMessage))
                return false;
        } else {
            const QVector<Entry> children = childEntries(parent->id, false);
            const bool allCompleted = !children.isEmpty()
                && std::all_of(children.cbegin(), children.cend(), [](const Entry &child) { return child.isCompleted(); });
            if (allCompleted && !updateEntryCompletion(*parent, true, now, errorMessage))
                return false;
        }
    }
    if (!transaction.commit(errorMessage))
        return false;
    emit entriesChanged(current->spaceId, current->date);
    return accept(errorMessage);
}

bool SqliteRepository::deleteEntry(const Id &entryId, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    bool deleted = false;
    const auto current = entryRecord(entryId, true, &deleted);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist."));
    if (deleted)
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    const QDateTime now = utcNow();
    if (!updateEntryDeletion(*current, true, now, errorMessage))
        return false;
    if (current->isTopLevel()) {
        const QVector<Entry> children = childEntries(entryId, false);
        for (const Entry &child : children) {
            if (!updateEntryDeletion(child, true, now, errorMessage))
                return false;
        }
    }
    if (!transaction.commit(errorMessage))
        return false;
    emit entriesChanged(current->spaceId, current->date);
    return accept(errorMessage);
}

bool SqliteRepository::restoreEntry(const Id &entryId, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    bool deleted = false;
    const auto current = entryRecord(entryId, true, &deleted);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist."));
    if (!deleted)
        return accept(errorMessage);
    const auto owningSpace = spaceRecord(current->spaceId, true);
    if (!owningSpace || !owningSpace->deletedAt.isNull())
        return reject(errorMessage, QStringLiteral("Entries in a deleted space cannot be restored."));
    if (!current->isTopLevel()) {
        bool parentDeleted = false;
        const auto parent = entryRecord(current->parentId, true, &parentDeleted);
        if (!parent || parentDeleted)
            return reject(errorMessage, QStringLiteral("Restore the deleted parent group instead."));
    }

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    const QDateTime now = utcNow();
    if (!updateEntryDeletion(*current, false, now, errorMessage))
        return false;
    if (current->isTopLevel()) {
        const QVector<Entry> children = childEntries(entryId, true);
        for (const Entry &child : children) {
            bool childDeleted = false;
            Q_UNUSED(entryRecord(child.id, true, &childDeleted));
            if (childDeleted && !updateEntryDeletion(child, false, now, errorMessage))
                return false;
        }
    }
    if (!transaction.commit(errorMessage))
        return false;
    emit entriesChanged(current->spaceId, current->date);
    return accept(errorMessage);
}

std::optional<AttachmentMetadata> SqliteRepository::attachmentRecord(
    const Id &entryId, const QString &sha256) const
{
    if (!isOpen())
        return std::nullopt;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT sha256, size, mime_type, display_name FROM attachments WHERE entry_id = ? AND sha256 = ?"));
    query.addBindValue(entryId);
    query.addBindValue(sha256);
    if (!query.exec() || !query.next())
        return std::nullopt;
    AttachmentMetadata metadata;
    metadata.sha256 = query.value(0).toString();
    metadata.size = query.value(1).toLongLong();
    metadata.mimeType = query.value(2).toString();
    metadata.displayName = query.value(3).toString();
    return metadata;
}

QVector<AttachmentMetadata> SqliteRepository::attachments(const Id &entryId) const
{
    QVector<AttachmentMetadata> result;
    if (!isOpen() || !entryRecord(entryId, false))
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT sha256, size, mime_type, display_name FROM attachments "
        "WHERE entry_id = ? ORDER BY created_at, sha256"));
    query.addBindValue(entryId);
    if (!query.exec())
        return result;
    while (query.next()) {
        AttachmentMetadata metadata;
        metadata.sha256 = query.value(0).toString();
        metadata.size = query.value(1).toLongLong();
        metadata.mimeType = query.value(2).toString();
        metadata.displayName = query.value(3).toString();
        result.push_back(metadata);
    }
    return result;
}

bool SqliteRepository::insertAttachmentRecord(
    const Id &entryId,
    const AttachmentMetadata &metadata,
    const QDateTime &createdAt,
    QString *errorMessage)
{
    return executeSql(m_db,
        QStringLiteral(
            "INSERT INTO attachments(entry_id, sha256, size, mime_type, display_name, created_at) "
            "VALUES(?, ?, ?, ?, ?, ?)"),
        {entryId, metadata.sha256, metadata.size, metadata.mimeType, metadata.displayName, dateTimeToDb(createdAt)},
        errorMessage);
}

std::optional<AttachmentMetadata> SqliteRepository::addImageAttachment(
    const Id &entryId, const QUrl &source, QString *errorMessage)
{
    if (!isOpen() || !m_attachmentStore)
        return reject(errorMessage, QStringLiteral("Repository is not open.")), std::nullopt;
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted.")), std::nullopt;

    // Import precedes the SQLite transaction, so a committed link never points
    // to a partially copied local file. A later rollback may leave an unreferenced
    // verified blob; automatic garbage collection is deliberately out of scope.
    const auto imported = m_attachmentStore->importImage(source, errorMessage);
    if (!imported)
        return std::nullopt;
    if (const auto existing = attachmentRecord(entryId, imported->sha256)) {
        accept(errorMessage);
        return existing;
    }

    const QDateTime now = utcNow();
    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return std::nullopt;
    if (!insertAttachmentRecord(entryId, *imported, now, errorMessage)
        || !appendLocalInTransaction(makeLocalOperation(current->spaceId, entryId,
               QStringLiteral("entry.attachment_add"), attachmentPayload(*imported), now), errorMessage)
        || !transaction.commit(errorMessage)) {
        return std::nullopt;
    }
    emit attachmentsChanged(entryId);
    accept(errorMessage);
    return imported;
}

bool SqliteRepository::removeAttachment(const Id &entryId, const QString &sha256, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (!AttachmentPolicy::isValidSha256(sha256))
        return reject(errorMessage, QStringLiteral("Attachment SHA-256 must be 64 lowercase hexadecimal characters."));
    const auto current = entryRecord(entryId, false);
    if (!current)
        return reject(errorMessage, QStringLiteral("Entry does not exist or is deleted."));
    if (!attachmentRecord(entryId, sha256))
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!executeSql(m_db, QStringLiteral("DELETE FROM attachments WHERE entry_id = ? AND sha256 = ?"),
            {entryId, sha256}, errorMessage)
        || !appendLocalInTransaction(makeLocalOperation(current->spaceId, entryId,
               QStringLiteral("entry.attachment_remove"), QJsonObject{{QStringLiteral("sha256"), sha256}}, utcNow()),
            errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    // The blob remains available for other links and for explicit future cleanup.
    emit attachmentsChanged(entryId);
    return accept(errorMessage);
}

bool SqliteRepository::hasAttachmentBlob(const QString &sha256) const
{
    return m_attachmentStore && m_attachmentStore->hasBlob(sha256);
}

QString SqliteRepository::attachmentBlobPath(const QString &sha256) const
{
    return m_attachmentStore ? m_attachmentStore->blobPath(sha256) : QString();
}

QVector<QString> SqliteRepository::missingBlobHashes() const
{
    QVector<QString> result;
    if (!isOpen() || !m_attachmentStore)
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT DISTINCT a.sha256 FROM attachments a "
            "JOIN entries e ON e.id = a.entry_id "
            "JOIN spaces s ON s.id = e.space_id "
            "WHERE s.sync_scope = 'user_devices' ORDER BY a.sha256")))
        return result;
    while (query.next()) {
        const QString sha256 = query.value(0).toString();
        if (!m_attachmentStore->hasBlob(sha256))
            result.push_back(sha256);
    }
    return result;
}

qint64 SqliteRepository::sharedAttachmentSize(const QString &sha256) const
{
    if (!isOpen() || !AttachmentPolicy::isValidSha256(sha256))
        return 0;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT MAX(a.size) FROM attachments a "
        "JOIN entries e ON e.id = a.entry_id "
        "JOIN spaces s ON s.id = e.space_id "
        "WHERE a.sha256 = ? AND s.sync_scope = 'user_devices'"));
    query.addBindValue(sha256);
    if (!query.exec() || !query.next() || query.value(0).isNull())
        return 0;
    return query.value(0).toLongLong();
}

qint64 SqliteRepository::incomingAttachmentBlobSize(const QString &sha256) const
{
    return m_attachmentStore ? m_attachmentStore->incomingBlobSize(sha256) : 0;
}

bool SqliteRepository::receiveAttachmentBlobChunk(
    const QString &sha256, qint64 totalSize, qint64 offset, const QByteArray &data, QString *errorMessage)
{
    if (!m_attachmentStore || sharedAttachmentSize(sha256) != totalSize)
        return reject(errorMessage, QStringLiteral("The attachment is absent from shared space metadata."));
    return m_attachmentStore->receiveBlobChunk(sha256, totalSize, offset, data, errorMessage);
}

QList<Id> SqliteRepository::sharedSpaceIds() const
{
    QList<Id> result;
    if (!isOpen())
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT id FROM spaces WHERE sync_scope = 'user_devices' ORDER BY id")))
        return result;
    while (query.next())
        result.push_back(query.value(0).toString());
    return result;
}

std::optional<QJsonObject> SqliteRepository::sharedSnapshot() const
{
    if (!isOpen())
        return std::nullopt;

    QJsonArray spaceValues;
    QSqlQuery spacesQuery(m_db);
    spacesQuery.setForwardOnly(true);
    if (!spacesQuery.exec(QStringLiteral(
            "SELECT %1 FROM spaces WHERE sync_scope = 'user_devices' "
            "ORDER BY CASE kind WHEN 'diary' THEN 0 ELSE 1 END, id").arg(SpaceColumns))) {
        return std::nullopt;
    }
    while (spacesQuery.next()) {
        const Space space = readSpace(spacesQuery);
        QJsonArray entryValues;
        QSqlQuery entriesQuery(m_db);
        entriesQuery.setForwardOnly(true);
        entriesQuery.prepare(QStringLiteral("SELECT %1 FROM entries WHERE space_id = ? ORDER BY id").arg(EntryColumns));
        entriesQuery.addBindValue(space.id);
        if (!entriesQuery.exec())
            return std::nullopt;
        while (entriesQuery.next()) {
            const Entry entry = readEntry(entriesQuery);
            QJsonObject object = entryPayload(entry);
            object.insert(QStringLiteral("id"), entry.id);
            object.insert(QStringLiteral("deleted_at"), entriesQuery.value(11).isNull()
                ? QJsonValue(QJsonValue::Null) : QJsonValue(entriesQuery.value(11).toString()));
            QJsonArray attachmentValues;
            for (const AttachmentMetadata &metadata : attachments(entry.id))
                attachmentValues.append(attachmentPayload(metadata));
            object.insert(QStringLiteral("attachments"), attachmentValues);
            entryValues.append(object);
        }
        spaceValues.append(QJsonObject{
            {QStringLiteral("id"), space.id},
            {QStringLiteral("name"), space.name},
            {QStringLiteral("kind"), spaceKindToDb(space.kind)},
            {QStringLiteral("sync_scope"), syncScopeToDb(space.syncScope)},
            {QStringLiteral("created_at"), dateTimeToDb(space.createdAt)},
            {QStringLiteral("deleted_at"), space.deletedAt.isNull()
                ? QJsonValue(QJsonValue::Null) : QJsonValue(dateTimeToDb(space.deletedAt))},
            {QStringLiteral("entries"), entryValues},
        });
    }
    Operation::CausalState sourceState = pairingBaseline();
    const Operation::CausalState received = receivedSequences();
    for (auto it = received.cbegin(); it != received.cend(); ++it) {
        sourceState.insert(it.key(), std::max(sourceState.value(it.key(), 0), it.value()));
    }
    return QJsonObject{
        {QStringLiteral("snapshot_version"), 1},
        {QStringLiteral("source_state"), causalStateToJson(sourceState)},
        {QStringLiteral("spaces"), spaceValues},
    };
}

bool SqliteRepository::hasSharedDataForPairing() const
{
    if (!isOpen())
        return false;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT 1 FROM spaces WHERE kind = 'category' AND sync_scope = 'user_devices' "
            "AND deleted_at IS NULL LIMIT 1"))
        || (query.next())) {
        return query.isValid();
    }
    query.clear();
    if (!query.exec(QStringLiteral(
            "SELECT 1 FROM entries e JOIN spaces s ON s.id = e.space_id "
            "WHERE s.sync_scope = 'user_devices' AND s.deleted_at IS NULL "
            "AND e.deleted_at IS NULL LIMIT 1"))) {
        return false;
    }
    return query.next();
}

std::optional<QJsonObject> SqliteRepository::diarySnapshot() const
{
    if (!isOpen())
        return std::nullopt;
    Operation::CausalState sourceState = pairingBaseline();
    const Operation::CausalState received = receivedSequences();
    for (auto it = received.cbegin(); it != received.cend(); ++it) {
        sourceState.insert(it.key(), std::max(sourceState.value(it.key(), 0), it.value()));
    }
    QJsonObject snapshot{
        {QStringLiteral("space_id"), builtInDiaryId()},
        {QStringLiteral("source_state"), causalStateToJson(sourceState)},
        {QStringLiteral("entries"), QJsonArray{}},
    };

    QVector<Entry> current;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT %1 FROM entries WHERE space_id = ? AND deleted_at IS NULL "
        "ORDER BY date, position, created_at, id").arg(EntryColumns));
    query.addBindValue(builtInDiaryId());
    if (!query.exec())
        return std::nullopt;
    while (query.next())
        current.push_back(readEntry(query));

    QJsonArray entries;
    for (const Entry &entry : current) {
        QJsonObject object = entryPayload(entry);
        object.insert(QStringLiteral("id"), entry.id);
        QJsonArray attachmentValues;
        for (const AttachmentMetadata &metadata : attachments(entry.id))
            attachmentValues.append(attachmentPayload(metadata));
        object.insert(QStringLiteral("attachments"), attachmentValues);
        entries.append(object);
    }
    snapshot.insert(QStringLiteral("entries"), entries);
    return snapshot;
}

bool SqliteRepository::createDiaryBackupInTransaction(QString *errorMessage)
{
    const auto snapshot = diarySnapshot();
    if (!snapshot)
        return reject(errorMessage, QStringLiteral("Cannot read the current diary for backup."));
    const auto current = diaryEntriesFromSnapshot(*snapshot, errorMessage);
    if (!current)
        return false;

    const QDateTime now = utcNow();
    QString name = QStringLiteral("Бэкап");
    const QVector<Space> existingSpaces = spaces();
    auto nameUsed = [&existingSpaces](const QString &candidate) {
        return std::any_of(existingSpaces.cbegin(), existingSpaces.cend(), [&candidate](const Space &space) {
            return space.name == candidate;
        });
    };
    if (nameUsed(name)) {
        const QString base = QStringLiteral("Бэкап %1")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("dd.MM HH:mm")));
        name = base;
        int suffix = 2;
        while (nameUsed(name))
            name = QStringLiteral("%1 (%2)").arg(base).arg(suffix++);
    }

    Space backup;
    backup.id = createId();
    backup.name = name;
    backup.kind = Space::Kind::Category;
    backup.syncScope = Space::SyncScope::LocalOnly;
    backup.createdAt = now;
    if (!insertSpaceRecord(backup, errorMessage)
        || !appendLocalInTransaction(makeLocalOperation(backup.id, backup.id, QStringLiteral("space.create"),
            QJsonObject{
                {QStringLiteral("name"), backup.name},
                {QStringLiteral("kind"), QStringLiteral("category")},
                {QStringLiteral("sync_scope"), QStringLiteral("local_only")},
                {QStringLiteral("created_at"), dateTimeToDb(backup.createdAt)},
            }, now), errorMessage)) {
        return false;
    }

    QHash<Id, Id> copiedIds;
    const QVector<Entry> ordered = parentsBeforeChildren(*current);
    for (const Entry &source : ordered) {
        Entry copy = source;
        copy.id = createId();
        copy.spaceId = backup.id;
        if (!source.parentId.isNull()) {
            copy.parentId = copiedIds.value(source.parentId);
            if (copy.parentId.isEmpty())
                return reject(errorMessage, QStringLiteral("Cannot copy a backup entry without its parent."));
        }
        copiedIds.insert(source.id, copy.id);
        if (!insertEntryRecord(copy, errorMessage)
            || !appendLocalInTransaction(makeLocalOperation(backup.id, copy.id,
                QStringLiteral("entry.create"), entryPayload(copy), now), errorMessage)) {
            return false;
        }
    }
    return true;
}

bool SqliteRepository::createSharedBackupInTransaction(QString *errorMessage)
{
    const auto snapshot = sharedSnapshot();
    if (!snapshot)
        return reject(errorMessage, QStringLiteral("Cannot read shared spaces for backup."));
    const auto sharedSpaces = sharedSpacesFromSnapshot(*snapshot, errorMessage);
    if (!sharedSpaces)
        return false;

    const QDateTime now = utcNow();
    QVector<Space> existingSpaces = spaces();
    auto nameUsed = [&existingSpaces](const QString &candidate) {
        return std::any_of(existingSpaces.cbegin(), existingSpaces.cend(), [&candidate](const Space &space) {
            return space.name == candidate;
        });
    };
    for (const SharedSnapshotSpace &sourceSpace : *sharedSpaces) {
        if (!sourceSpace.space.deletedAt.isNull())
            continue;
        const bool hasEntries = std::any_of(sourceSpace.entries.cbegin(), sourceSpace.entries.cend(),
            [](const SharedSnapshotEntry &entry) { return entry.deletedAt.isNull(); });
        if (!hasEntries)
            continue;

        QString name = sourceSpace.space.kind == Space::Kind::Diary
            ? QStringLiteral("Бэкап")
            : QStringLiteral("Бэкап — %1").arg(sourceSpace.space.name);
        if (nameUsed(name)) {
            const QString base = QStringLiteral("%1 %2").arg(
                name, QDateTime::currentDateTime().toString(QStringLiteral("dd.MM HH:mm")));
            name = base;
            int suffix = 2;
            while (nameUsed(name))
                name = QStringLiteral("%1 (%2)").arg(base).arg(suffix++);
        }

        Space backup;
        backup.id = createId();
        backup.name = name;
        backup.kind = Space::Kind::Category;
        backup.syncScope = Space::SyncScope::LocalOnly;
        backup.createdAt = now;
        if (!insertSpaceRecord(backup, errorMessage)
            || !appendLocalInTransaction(makeLocalOperation(backup.id, backup.id, QStringLiteral("space.create"),
                QJsonObject{
                    {QStringLiteral("name"), backup.name},
                    {QStringLiteral("kind"), QStringLiteral("category")},
                    {QStringLiteral("sync_scope"), QStringLiteral("local_only")},
                    {QStringLiteral("created_at"), dateTimeToDb(backup.createdAt)},
                }, now), errorMessage)) {
            return false;
        }
        existingSpaces.push_back(backup);

        QVector<SharedSnapshotEntry> ordered;
        for (const SharedSnapshotEntry &entry : sourceSpace.entries) {
            if (entry.entry.isTopLevel())
                ordered.push_back(entry);
        }
        for (const SharedSnapshotEntry &entry : sourceSpace.entries) {
            if (!entry.entry.isTopLevel())
                ordered.push_back(entry);
        }
        QHash<Id, Id> copiedIds;
        for (const SharedSnapshotEntry &source : ordered) {
            if (!source.deletedAt.isNull())
                continue;
            Entry copy = source.entry;
            copy.id = createId();
            copy.spaceId = backup.id;
            if (!source.entry.parentId.isNull())
                copy.parentId = copiedIds.value(source.entry.parentId);
            copiedIds.insert(source.entry.id, copy.id);
            if (!insertEntryRecord(copy, errorMessage)
                || !appendLocalInTransaction(makeLocalOperation(backup.id, copy.id,
                    QStringLiteral("entry.create"), entryPayload(copy), now), errorMessage)) {
                return false;
            }
            for (const AttachmentMetadata &metadata : source.attachments) {
                if (!insertAttachmentRecord(copy.id, metadata, now, errorMessage))
                    return false;
            }
        }
    }
    return true;
}

bool SqliteRepository::applySharedSnapshotInTransaction(const QJsonObject &snapshot, QString *errorMessage)
{
    const auto sharedSpaces = sharedSpacesFromSnapshot(snapshot, errorMessage);
    if (!sharedSpaces)
        return false;

    if (!executeSql(m_db, QStringLiteral(
            "DELETE FROM sync_conflicts WHERE space_id IN "
            "(SELECT id FROM spaces WHERE sync_scope = 'user_devices')"), errorMessage)
        || !executeSql(m_db, QStringLiteral(
            "DELETE FROM attachments WHERE entry_id IN "
            "(SELECT id FROM entries WHERE space_id IN "
            "(SELECT id FROM spaces WHERE sync_scope = 'user_devices'))"), errorMessage)
        || !executeSql(m_db, QStringLiteral(
            "DELETE FROM entries WHERE space_id IN "
            "(SELECT id FROM spaces WHERE sync_scope = 'user_devices')"), errorMessage)
        || !executeSql(m_db, QStringLiteral("DELETE FROM spaces WHERE sync_scope = 'user_devices'"), errorMessage)) {
        return false;
    }
    m_conflictsChanged = true;

    for (const SharedSnapshotSpace &snapshotSpace : *sharedSpaces) {
        if (!insertSpaceRecord(snapshotSpace.space, errorMessage))
            return false;
        QVector<SharedSnapshotEntry> ordered;
        for (const SharedSnapshotEntry &entry : snapshotSpace.entries) {
            if (entry.entry.isTopLevel())
                ordered.push_back(entry);
        }
        for (const SharedSnapshotEntry &entry : snapshotSpace.entries) {
            if (!entry.entry.isTopLevel())
                ordered.push_back(entry);
        }
        for (const SharedSnapshotEntry &snapshotEntry : ordered) {
            const Entry &entry = snapshotEntry.entry;
            if (!executeSql(m_db, QStringLiteral(
                    "INSERT INTO entries(id, space_id, parent_id, kind, text, description, date, time, "
                    "position, completed_at, created_at, deleted_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                    {entry.id, entry.spaceId, nullableString(entry.parentId), entryKindToDb(entry.kind), entry.text,
                        nullableString(entry.description), entry.date.toString(Qt::ISODate), nullableTime(entry.time),
                        entry.position, nullableDateTime(entry.completedAt), dateTimeToDb(entry.createdAt),
                        nullableDateTime(snapshotEntry.deletedAt)}, errorMessage)) {
                return false;
            }
            for (const AttachmentMetadata &metadata : snapshotEntry.attachments) {
                if (!insertAttachmentRecord(entry.id, metadata, entry.createdAt, errorMessage))
                    return false;
            }
        }
    }
    return true;
}

bool SqliteRepository::applyPairingSnapshot(
    const QJsonObject &snapshot, const Device &host, const QByteArray &hostKey,
    bool createBackup, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (!sharedSpacesFromSnapshot(snapshot, errorMessage))
        return false;
    if (host.id == m_deviceId || !isValidId(host.ownerId) || hostKey.isEmpty() || hostKey.size() > 16 * 1024
        || !validate(host, errorMessage)) {
        if (errorMessage && errorMessage->isEmpty())
            *errorMessage = QStringLiteral("The pairing host identity is invalid.");
        return false;
    }

    struct RetiredOperation
    {
        Id deviceId;
        Operation::Sequence sequence;
    };
    QVector<RetiredOperation> retiredOperations;
    QSqlQuery oldOperations(m_db);
    oldOperations.setForwardOnly(true);
    if (!oldOperations.exec(QStringLiteral("SELECT device_id, sequence FROM operations ORDER BY device_id, sequence")))
        return reject(errorMessage, queryError(oldOperations, QStringLiteral("Cannot read the pre-pairing journal.")));
    while (oldOperations.next()) {
        retiredOperations.push_back({oldOperations.value(0).toString(), oldOperations.value(1).toULongLong()});
    }
    QSet<Id> oldSharedSpaces;
    for (const Id &spaceId : sharedSpaceIds())
        oldSharedSpaces.insert(spaceId);

    const Operation::CausalState sourceState = causalStateFromJson(
        snapshot.value(QStringLiteral("source_state")).toObject());
    const QDateTime now = utcNow();
    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    m_conflictsChanged = false;
    if (createBackup && !createSharedBackupInTransaction(errorMessage))
        return false;
    if (!applySharedSnapshotInTransaction(snapshot, errorMessage))
        return false;

    for (auto it = sourceState.cbegin(); it != sourceState.cend(); ++it) {
        if (!executeSql(m_db, QStringLiteral(
                "INSERT INTO sync_pairing_baselines(device_id, sequence) VALUES(?, ?) "
                "ON CONFLICT(device_id) DO UPDATE SET sequence = MAX(sequence, excluded.sequence)"),
                {it.key(), QVariant::fromValue<qulonglong>(it.value())}, errorMessage)) {
            return false;
        }
    }
    QSet<Id> retiredDevices;
    for (const RetiredOperation &operation : retiredOperations) {
        if (operation.deviceId != m_deviceId && operation.sequence <= sourceState.value(operation.deviceId, 0))
            continue;
        if (!executeSql(m_db, QStringLiteral(
                "INSERT OR IGNORE INTO sync_excluded_ranges(device_id, first_sequence, last_sequence) VALUES(?, ?, ?)"),
                {operation.deviceId, QVariant::fromValue<qulonglong>(operation.sequence),
                    QVariant::fromValue<qulonglong>(operation.sequence)}, errorMessage)) {
            return false;
        }
        retiredDevices.insert(operation.deviceId);
    }
    for (const Id &deviceId : std::as_const(retiredDevices)) {
        if (!advanceReceivedSequence(deviceId, errorMessage))
            return false;
    }

    if (!executeSql(m_db, QStringLiteral("UPDATE metadata SET value = ? WHERE key = 'author_id'"),
            {host.ownerId}, errorMessage)) {
        return false;
    }
    const QString platform = host.platform == Device::Platform::Windows ? QStringLiteral("windows")
        : host.platform == Device::Platform::Android ? QStringLiteral("android")
        : host.platform == Device::Platform::Other ? QStringLiteral("other")
        : QStringLiteral("unknown");
    if (!executeSql(m_db, QStringLiteral(
            "INSERT INTO sync_devices("
            "device_id, owner_id, name, platform, device_key, revoked, last_seen_at, last_synced_at, synchronized_state) "
            "VALUES(?, ?, ?, ?, ?, 0, ?, ?, ?) "
            "ON CONFLICT(device_id) DO UPDATE SET "
            "owner_id = excluded.owner_id, name = excluded.name, platform = excluded.platform, "
            "device_key = excluded.device_key, revoked = 0, last_seen_at = excluded.last_seen_at, "
            "last_synced_at = excluded.last_synced_at, synchronized_state = excluded.synchronized_state"),
            {host.id, host.ownerId, host.name, platform, hostKey, dateTimeToDb(now), dateTimeToDb(now),
                jsonToDb(causalStateToJson(sourceState))}, errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }

    m_authorId = host.ownerId;
    m_requestedIdentity.authorId = host.ownerId;
    emit spacesChanged();
    QSet<Id> changedSpaces = oldSharedSpaces;
    const auto newSpaces = sharedSpacesFromSnapshot(snapshot, nullptr);
    if (newSpaces) {
        for (const SharedSnapshotSpace &space : *newSpaces) {
            changedSpaces.insert(space.space.id);
            for (const SharedSnapshotEntry &entry : space.entries)
                emit attachmentsChanged(entry.entry.id);
        }
    }
    for (const Id &spaceId : std::as_const(changedSpaces))
        emit entriesChanged(spaceId, QDate());
    if (m_conflictsChanged)
        emit conflictsChanged();
    return accept(errorMessage);
}

bool SqliteRepository::applyDiarySnapshot(
    const QJsonObject &snapshot, bool createBackup, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (!diaryEntriesFromSnapshot(snapshot, errorMessage))
        return false;

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    m_conflictsChanged = false;
    if (createBackup && !createDiaryBackupInTransaction(errorMessage))
        return false;

    const QDateTime now = utcNow();
    const Operation replacement = makeLocalOperation(builtInDiaryId(), builtInDiaryId(),
        QStringLiteral("space.replace"), snapshot, now);
    if (!appendLocalInTransaction(replacement, errorMessage)
        || !materializeRemote(replacement, errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    if (createBackup)
        emit spacesChanged();
    emit entriesChanged(builtInDiaryId(), QDate());
    if (m_conflictsChanged)
        emit conflictsChanged();
    return accept(errorMessage);
}

bool SqliteRepository::hasPendingSharedChanges(const Operation::CausalState &synchronizedSequences) const
{
    if (!isOpen())
        return false;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT o.device_id, o.sequence FROM operations o "
            "JOIN spaces s ON s.id = o.space_id "
            "WHERE s.sync_scope = 'user_devices' "
            "AND NOT EXISTS (SELECT 1 FROM sync_excluded_ranges x "
            "WHERE x.device_id = o.device_id AND x.first_sequence <= o.sequence "
            "AND x.last_sequence >= o.sequence) "
            "ORDER BY o.device_id, o.sequence"))) {
        return false;
    }
    while (query.next()) {
        const Id deviceId = query.value(0).toString();
        const Operation::Sequence sequence = query.value(1).toULongLong();
        if (sequence > synchronizedSequences.value(deviceId, 0))
            return true;
    }
    return false;
}

QVector<Device> SqliteRepository::synchronizationDevices() const
{
    QVector<Device> result;
    if (!isOpen())
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT device_id, owner_id, name, platform, revoked, last_seen_at, last_synced_at, synchronized_state "
            "FROM sync_devices WHERE revoked = 0 ORDER BY name COLLATE NOCASE, device_id"))) {
        return result;
    }
    while (query.next()) {
        Device device;
        device.id = query.value(0).toString();
        device.ownerId = query.value(1).toString();
        device.name = query.value(2).toString();
        const QString platform = query.value(3).toString();
        device.platform = platform == QStringLiteral("windows") ? Device::Platform::Windows
            : platform == QStringLiteral("android") ? Device::Platform::Android
            : platform == QStringLiteral("other") ? Device::Platform::Other
            : Device::Platform::Unknown;
        device.revoked = query.value(4).toInt() != 0;
        device.lastSeenAt = dateTimeFromDb(query.value(5).toString());
        device.lastSyncedAt = dateTimeFromDb(query.value(6).toString());
        const Operation::CausalState synchronizedSequences = causalStateFromJson(jsonFromDb(query.value(7).toString()));
        device.hasPendingChanges = !device.revoked && hasPendingSharedChanges(synchronizedSequences);
        result.push_back(device);
    }
    return result;
}

std::optional<Device> SqliteRepository::synchronizationDevice(const Id &deviceId) const
{
    const QVector<Device> devices = synchronizationDevices();
    for (const Device &device : devices) {
        if (device.id == deviceId)
            return device;
    }
    return std::nullopt;
}

QByteArray SqliteRepository::trustedDeviceCertificate(const Id &deviceId) const
{
    if (!isOpen())
        return {};
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral("SELECT device_key FROM sync_devices WHERE device_id = ? AND revoked = 0"));
    query.addBindValue(deviceId);
    if (!query.exec() || !query.next())
        return {};
    return query.value(0).toByteArray();
}

bool SqliteRepository::trustDevice(const Device &device, const QByteArray &key, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (device.id == m_deviceId || device.ownerId != m_authorId || key.isEmpty() || key.size() > 16 * 1024)
        return reject(errorMessage, QStringLiteral("The paired device identity is invalid."));
    if (!validate(device, errorMessage))
        return false;
    const QString platform = device.platform == Device::Platform::Windows ? QStringLiteral("windows")
        : device.platform == Device::Platform::Android ? QStringLiteral("android")
        : device.platform == Device::Platform::Other ? QStringLiteral("other")
        : QStringLiteral("unknown");
    return executeSql(m_db, QStringLiteral(
            "INSERT INTO sync_devices("
            "device_id, owner_id, name, platform, device_key, revoked, last_seen_at, last_synced_at) "
            "VALUES(?, ?, ?, ?, ?, 0, ?, NULL) "
            "ON CONFLICT(device_id) DO UPDATE SET "
            "owner_id = excluded.owner_id, name = excluded.name, platform = excluded.platform, "
            "device_key = excluded.device_key, revoked = 0, last_seen_at = excluded.last_seen_at"),
        {device.id, device.ownerId, device.name, platform, key, dateTimeToDb(utcNow())}, errorMessage);
}

bool SqliteRepository::renameSynchronizationDevice(
    const Id &deviceId, const QString &name, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    const QString cleaned = name.trimmed();
    if (cleaned.isEmpty())
        return reject(errorMessage, QStringLiteral("Device name must not be empty."));
    if (deviceId != m_deviceId)
        return reject(errorMessage, QStringLiteral("A device name can only be changed on that device."));
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE sync_devices SET name = ? WHERE device_id = ?"));
    query.addBindValue(cleaned.left(120));
    query.addBindValue(deviceId);
    if (!query.exec())
        return reject(errorMessage, queryError(query, QStringLiteral("Cannot rename the paired device.")));
    if (query.numRowsAffected() == 0)
        return reject(errorMessage, QStringLiteral("The device is not paired."));
    return accept(errorMessage);
}

bool SqliteRepository::updateSynchronizationDevicePresence(const Device &device, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (device.name.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Device name must not be empty."));
    const QString platform = device.platform == Device::Platform::Windows ? QStringLiteral("windows")
        : device.platform == Device::Platform::Android ? QStringLiteral("android")
        : device.platform == Device::Platform::Other ? QStringLiteral("other")
        : QStringLiteral("unknown");
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE sync_devices SET name = ?, platform = ?, last_seen_at = ? "
        "WHERE device_id = ? AND owner_id = ? AND revoked = 0"));
    query.addBindValue(device.name.trimmed().left(120));
    query.addBindValue(platform);
    query.addBindValue(dateTimeToDb(utcNow()));
    query.addBindValue(device.id);
    query.addBindValue(device.ownerId);
    if (!query.exec())
        return reject(errorMessage, queryError(query, QStringLiteral("Cannot update the paired device presence.")));
    if (query.numRowsAffected() == 0)
        return reject(errorMessage, QStringLiteral("The device is not an active paired device."));
    return accept(errorMessage);
}

bool SqliteRepository::removeDevice(const Id &deviceId, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM sync_devices WHERE device_id = ?"));
    query.addBindValue(deviceId);
    if (!query.exec())
        return reject(errorMessage, queryError(query, QStringLiteral("Cannot remove the device.")));
    if (query.numRowsAffected() == 0)
        return reject(errorMessage, QStringLiteral("The device is not paired."));
    return accept(errorMessage);
}

bool SqliteRepository::markDeviceSynchronized(const Id &deviceId, QString *errorMessage)
{
    return markDeviceSynchronized(deviceId, receivedSequences(), errorMessage);
}

bool SqliteRepository::markDeviceSynchronized(
    const Id &deviceId, const Operation::CausalState &synchronizedSequences, QString *errorMessage)
{
    const QString now = dateTimeToDb(utcNow());
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE sync_devices SET last_seen_at = ?, last_synced_at = ?, synchronized_state = ? "
        "WHERE device_id = ? AND revoked = 0"));
    query.addBindValue(now);
    query.addBindValue(now);
    query.addBindValue(jsonToDb(causalStateToJson(synchronizedSequences)));
    query.addBindValue(deviceId);
    if (!query.exec())
        return reject(errorMessage, queryError(query, QStringLiteral("Cannot save device synchronization progress.")));
    if (query.numRowsAffected() == 0)
        return reject(errorMessage, QStringLiteral("The device is not an active paired device."));
    return accept(errorMessage);
}

bool SqliteRepository::adoptAuthorForPairing(const Id &authorId, QString *errorMessage)
{
    if (!isOpen() || !isValidId(authorId))
        return reject(errorMessage, QStringLiteral("The pairing user identity is invalid."));
    if (authorId == m_authorId)
        return accept(errorMessage);
    if (!receivedSequences().isEmpty()) {
        return reject(errorMessage,
            QStringLiteral("A new user identity can only be adopted by an empty device before its first operation."));
    }
    if (!executeSql(m_db, QStringLiteral("UPDATE metadata SET value = ? WHERE key = 'author_id'"),
            {authorId}, errorMessage)) {
        return false;
    }
    m_authorId = authorId;
    m_requestedIdentity.authorId = authorId;
    return accept(errorMessage);
}

} // namespace ThatDoIt

namespace ThatDoIt {
namespace {

const auto OperationColumns = QStringLiteral(
    "op_id, schema_version, device_id, sequence, author_id, space_id, "
    "entity_id, type, payload, causal_state, created_at");

std::optional<double> numericPosition(const QJsonObject &payload, QString *errorMessage)
{
    const QJsonValue value = payload.value(QStringLiteral("position"));
    if (!value.isDouble() || value.toDouble() < 0
        || value.toDouble() > static_cast<double>(std::numeric_limits<qint64>::max())) {
        reject(errorMessage, QStringLiteral("Operation position must be a non-negative integer."));
        return std::nullopt;
    }
    const double position = value.toDouble();
    if (position != std::floor(position)) {
        reject(errorMessage, QStringLiteral("Operation position must be an integer."));
        return std::nullopt;
    }
    return position;
}

} // namespace

Operation SqliteRepository::makeLocalOperation(
    const Id &spaceId,
    const Id &entityId,
    const QString &type,
    const QJsonObject &payload,
    const QDateTime &createdAt) const
{
    Operation operation;
    operation.opId = createId();
    operation.schemaVersion = Operation::CurrentSchemaVersion;
    operation.deviceId = m_deviceId;
    operation.sequence = lastSequence(m_deviceId) + 1;
    operation.authorId = m_authorId;
    operation.spaceId = spaceId;
    operation.entityId = entityId;
    operation.type = type;
    operation.payload = payload;
    operation.causalState = receivedSequences();
    operation.createdAt = createdAt;
    return operation;
}

bool SqliteRepository::appendLocalInTransaction(Operation operation, QString *errorMessage)
{
    if (operation.deviceId != m_deviceId)
        return reject(errorMessage, QStringLiteral("A local operation must belong to the current device."));
    const Operation::Sequence expected = lastSequence(m_deviceId) + 1;
    if (operation.sequence == 0)
        operation.sequence = expected;
    if (operation.sequence != expected) {
        return reject(errorMessage, QStringLiteral("Local operation sequence must be %1.").arg(expected));
    }
    if (operation.schemaVersion != Operation::CurrentSchemaVersion)
        return reject(errorMessage, QStringLiteral("Unsupported local operation schema version."));
    if (!validate(operation, errorMessage))
        return false;
    return appendJournal(operation, errorMessage);
}

bool SqliteRepository::appendLocal(const Operation &operation, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    if (!appendLocalInTransaction(operation, errorMessage) || !transaction.commit(errorMessage))
        return false;
    return accept(errorMessage);
}

bool SqliteRepository::appendJournal(const Operation &operation, QString *errorMessage)
{
    if (operation.sequence > static_cast<Operation::Sequence>(std::numeric_limits<qint64>::max()))
        return reject(errorMessage, QStringLiteral("Operation sequence exceeds SQLite integer capacity."));
    for (auto it = operation.causalState.cbegin(); it != operation.causalState.cend(); ++it) {
        if (it.value() > static_cast<Operation::Sequence>(std::numeric_limits<qint64>::max()))
            return reject(errorMessage, QStringLiteral("Causal sequence exceeds SQLite integer capacity."));
    }
    if (!executeSql(m_db,
            QStringLiteral(
                "INSERT INTO operations(op_id, schema_version, device_id, sequence, author_id, space_id, "
                "entity_id, type, payload, causal_state, created_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
            {operation.opId, operation.schemaVersion, operation.deviceId,
                QVariant::fromValue<qulonglong>(operation.sequence), operation.authorId, operation.spaceId,
                operation.entityId, operation.type, jsonToDb(operation.payload),
                jsonToDb(causalStateToJson(operation.causalState)), dateTimeToDb(operation.createdAt)},
            errorMessage)) {
        return false;
    }
    return advanceReceivedSequence(operation.deviceId, errorMessage);
}

bool SqliteRepository::advanceReceivedSequence(const Id &deviceId, QString *errorMessage)
{
    Operation::Sequence continuous = 0;
    {
        QSqlQuery query(m_db);
        query.prepare(QStringLiteral("SELECT sequence FROM received_sequences WHERE device_id = ?"));
        query.addBindValue(deviceId);
        if (!query.exec())
            return reject(errorMessage, queryError(query, QStringLiteral("Cannot read received sequence.")));
        if (query.next())
            continuous = query.value(0).toULongLong();
    }

    while (continuous < static_cast<Operation::Sequence>(std::numeric_limits<qint64>::max())) {
        const Operation::Sequence expected = continuous + 1;
        QSqlQuery operation(m_db);
        operation.setForwardOnly(true);
        operation.prepare(QStringLiteral("SELECT 1 FROM operations WHERE device_id = ? AND sequence = ?"));
        operation.addBindValue(deviceId);
        operation.addBindValue(QVariant::fromValue<qulonglong>(expected));
        if (!operation.exec())
            return reject(errorMessage, queryError(operation, QStringLiteral("Cannot inspect operation sequence.")));
        if (operation.next()) {
            continuous = expected;
            continue;
        }

        QSqlQuery excluded(m_db);
        excluded.setForwardOnly(true);
        excluded.prepare(QStringLiteral(
            "SELECT last_sequence FROM sync_excluded_ranges "
            "WHERE device_id = ? AND first_sequence <= ? AND last_sequence >= ? "
            "ORDER BY last_sequence DESC LIMIT 1"));
        excluded.addBindValue(deviceId);
        excluded.addBindValue(QVariant::fromValue<qulonglong>(expected));
        excluded.addBindValue(QVariant::fromValue<qulonglong>(expected));
        if (!excluded.exec())
            return reject(errorMessage, queryError(excluded, QStringLiteral("Cannot inspect excluded sequences.")));
        if (!excluded.next())
            break;
        continuous = excluded.value(0).toULongLong();
    }
    if (continuous == 0)
        return true;
    return executeSql(m_db,
        QStringLiteral(
            "INSERT INTO received_sequences(device_id, sequence) VALUES(?, ?) "
            "ON CONFLICT(device_id) DO UPDATE SET sequence = excluded.sequence"),
        {deviceId, QVariant::fromValue<qulonglong>(continuous)}, errorMessage);
}

std::optional<Operation> SqliteRepository::operation(const Id &opId) const
{
    if (!isOpen())
        return std::nullopt;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral("SELECT %1 FROM operations WHERE op_id = ?").arg(OperationColumns));
    query.addBindValue(opId);
    if (!query.exec() || !query.next())
        return std::nullopt;
    return readOperation(query);
}

QVector<Operation> SqliteRepository::operations(
    const Id &deviceId,
    Operation::Sequence firstSequence,
    Operation::Sequence lastSequence) const
{
    QVector<Operation> result;
    if (!isOpen() || lastSequence < firstSequence)
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT %1 FROM operations WHERE device_id = ? AND sequence >= ? AND sequence <= ? ORDER BY sequence").arg(OperationColumns));
    query.addBindValue(deviceId);
    query.addBindValue(QVariant::fromValue<qulonglong>(firstSequence));
    query.addBindValue(QVariant::fromValue<qulonglong>(lastSequence));
    if (!query.exec())
        return result;
    while (query.next())
        result.push_back(readOperation(query));
    return result;
}

Operation::Sequence SqliteRepository::lastSequence(const Id &deviceId) const
{
    if (!isOpen())
        return 0;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT MAX(sequence) FROM operations WHERE device_id = ?"));
    query.addBindValue(deviceId);
    if (!query.exec() || !query.next() || query.value(0).isNull())
        return 0;
    return query.value(0).toULongLong();
}

Operation::CausalState SqliteRepository::receivedSequences() const
{
    Operation::CausalState result;
    if (!isOpen())
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT device_id, sequence FROM received_sequences ORDER BY device_id")))
        return result;
    while (query.next()) {
        const Operation::Sequence sequence = query.value(1).toULongLong();
        if (sequence > 0)
            result.insert(query.value(0).toString(), sequence);
    }
    return result;
}

QVector<Conflict> SqliteRepository::conflicts(bool includeResolved) const
{
    QVector<Conflict> result;
    if (!isOpen())
        return result;
    QString statement = QStringLiteral(
        "SELECT id, space_id, entity_id, field, operation_ids, created_at, resolution_operation_id "
        "FROM sync_conflicts");
    if (!includeResolved)
        statement += QStringLiteral(" WHERE resolution_operation_id IS NULL");
    statement += QStringLiteral(" ORDER BY resolution_operation_id IS NOT NULL, created_at, id");
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(statement))
        return result;
    while (query.next()) {
        const auto current = conflictRecord(query.value(0).toString());
        if (current)
            result.push_back(*current);
    }
    return result;
}

std::optional<Conflict> SqliteRepository::conflict(const Id &conflictId) const
{
    return conflictRecord(conflictId);
}

std::optional<Conflict> SqliteRepository::conflictRecord(const Id &conflictId) const
{
    if (!isOpen())
        return std::nullopt;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT id, space_id, entity_id, field, operation_ids, created_at, resolution_operation_id "
        "FROM sync_conflicts WHERE id = ?"));
    query.addBindValue(conflictId);
    if (!query.exec() || !query.next())
        return std::nullopt;

    Conflict result;
    result.id = query.value(0).toString();
    result.spaceId = query.value(1).toString();
    result.entityId = query.value(2).toString();
    result.field = query.value(3).toString();
    const QJsonDocument operationIds = QJsonDocument::fromJson(query.value(4).toString().toUtf8());
    if (!operationIds.isArray())
        return std::nullopt;
    for (const QJsonValue &id : operationIds.array())
        result.operationIds.push_back(id.toString());
    result.createdAt = dateTimeFromDb(query.value(5).toString());
    result.resolutionOperationId = query.value(6).isNull() ? QString() : query.value(6).toString();
    return result;
}

bool SqliteRepository::storeConflict(const Conflict &conflict, QString *errorMessage)
{
    if (!validate(conflict, errorMessage))
        return false;
    QJsonArray operationIds;
    QStringList sortedIds = conflict.operationIds;
    sortedIds.sort(Qt::CaseSensitive);
    for (const QString &id : sortedIds)
        operationIds.append(id);
    Conflict stored = conflict;
    stored.operationIds = sortedIds;
    const QString jsonIds = QString::fromUtf8(QJsonDocument(operationIds).toJson(QJsonDocument::Compact));
    if (!executeSql(m_db, QStringLiteral(
            "INSERT OR IGNORE INTO sync_conflicts("
            "id, space_id, entity_id, field, operation_ids, created_at, resolution_operation_id) "
            "VALUES(?, ?, ?, ?, ?, ?, NULL)"),
            {stored.id, stored.spaceId, stored.entityId, stored.field, jsonIds, dateTimeToDb(stored.createdAt)},
            errorMessage)) {
        return false;
    }
    m_conflictsChanged = true;
    return true;
}

bool SqliteRepository::resolveConflict(
    const Id &conflictId, const Id &selectedOperationId, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    const auto current = conflictRecord(conflictId);
    if (!current || current->isResolved())
        return reject(errorMessage, QStringLiteral("Conflict does not exist or is already resolved."));
    if (!current->operationIds.contains(selectedOperationId) || !operation(selectedOperationId))
        return reject(errorMessage, QStringLiteral("Conflict resolution must select one of its logged versions."));

    QJsonArray operationIds;
    for (const QString &id : current->operationIds)
        operationIds.append(id);
    Operation resolution = makeLocalOperation(current->spaceId, current->entityId, QStringLiteral("conflict.resolve"),
        QJsonObject{
            {QStringLiteral("conflict_id"), current->id},
            {QStringLiteral("field"), current->field},
            {QStringLiteral("operation_ids"), operationIds},
            {QStringLiteral("selected_op_id"), selectedOperationId},
        }, utcNow());

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    m_conflictsChanged = false;
    if (!appendLocalInTransaction(resolution, errorMessage)
        || !materializeRemote(resolution, errorMessage)
        || !transaction.commit(errorMessage)) {
        return false;
    }
    emit conflictsChanged();
    emit entriesChanged(current->spaceId, QDate());
    return accept(errorMessage);
}

QVector<Operation> SqliteRepository::entityOperations(const Id &entityId) const
{
    QVector<Operation> result;
    if (!isOpen())
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT %1 FROM operations WHERE entity_id = ? "
        "AND NOT EXISTS (SELECT 1 FROM sync_excluded_ranges x "
        "WHERE x.device_id = operations.device_id AND x.first_sequence <= operations.sequence "
        "AND x.last_sequence >= operations.sequence) "
        "ORDER BY device_id, sequence").arg(OperationColumns));
    query.addBindValue(entityId);
    if (!query.exec())
        return result;
    while (query.next())
        result.push_back(readOperation(query));
    return result;
}

Operation::CausalState SqliteRepository::pairingBaseline() const
{
    Operation::CausalState result;
    if (!isOpen())
        return result;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT device_id, sequence FROM sync_pairing_baselines ORDER BY device_id")))
        return result;
    while (query.next())
        result.insert(query.value(0).toString(), query.value(1).toULongLong());
    return result;
}

SqliteRepository::MergeAction SqliteRepository::prepareMutation(
    const Operation &operation, QString *errorMessage)
{
    if (operation.spaceId == builtInDiaryId()
        && (operation.type.startsWith(QStringLiteral("entry."))
            || operation.type == QStringLiteral("conflict.resolve"))) {
        const QVector<Operation> diaryHistory = entityOperations(builtInDiaryId());
        for (const Operation &candidate : diaryHistory) {
            if (candidate.type != QStringLiteral("space.replace"))
                continue;
            const Operation::CausalState snapshotState = causalStateFromJson(
                candidate.payload.value(QStringLiteral("source_state")).toObject());
            if (snapshotState.value(operation.deviceId, 0) >= operation.sequence)
                return MergeAction::Skip;
        }
    }

    const QString field = CausalMerge::mutationField(operation);
    if (field.isEmpty() || field == QStringLiteral("create"))
        return MergeAction::Apply;

    QVector<Operation> relevant;
    const QVector<Operation> history = entityOperations(operation.entityId);
    for (const Operation &candidate : history) {
        if (candidate.opId == operation.opId)
            continue;
        const QString candidateField = CausalMerge::mutationField(candidate);
        if (candidateField.isEmpty() || candidateField == QStringLiteral("create"))
            continue;
        const bool deleteEditPair = operation.type.startsWith(QStringLiteral("entry."))
            && candidate.type.startsWith(QStringLiteral("entry."))
            && (field == QStringLiteral("deleted_at") || candidateField == QStringLiteral("deleted_at"));
        if (candidateField == field || deleteEditPair)
            relevant.push_back(candidate);
    }

    QVector<Operation> heads;
    for (const Operation &candidate : relevant) {
        bool superseded = false;
        for (const Operation &other : relevant) {
            if (CausalMerge::precedes(candidate, other)) {
                superseded = true;
                break;
            }
        }
        if (!superseded)
            heads.push_back(candidate);
    }
    if (heads.isEmpty())
        return MergeAction::Apply;

    bool allPrecedeIncoming = true;
    bool incomingPrecedesAll = true;
    QStringList conflictingOperationIds{operation.opId};
    bool deletionConflict = field == QStringLiteral("deleted_at");
    for (const Operation &head : heads) {
        if (!CausalMerge::precedes(head, operation))
            allPrecedeIncoming = false;
        if (!CausalMerge::precedes(operation, head))
            incomingPrecedesAll = false;
        if (CausalMerge::areConcurrent(head, operation) && !CausalMerge::sameMutationValue(head, operation)) {
            conflictingOperationIds.push_back(head.opId);
            deletionConflict = deletionConflict || CausalMerge::mutationField(head) == QStringLiteral("deleted_at");
        }
    }
    if (allPrecedeIncoming)
        return MergeAction::Apply;
    if (incomingPrecedesAll)
        return MergeAction::Skip;
    if (conflictingOperationIds.size() == 1)
        return MergeAction::Apply;

    const QString conflictField = deletionConflict ? QStringLiteral("deleted_at") : field;
    Conflict conflict;
    conflict.id = CausalMerge::conflictId(
        operation.spaceId, operation.entityId, conflictField, conflictingOperationIds);
    conflict.spaceId = operation.spaceId;
    conflict.entityId = operation.entityId;
    conflict.field = conflictField;
    conflict.operationIds = conflictingOperationIds;
    conflict.createdAt = operation.createdAt;
    return storeConflict(conflict, errorMessage) ? MergeAction::Skip : MergeAction::Failed;
}

bool SqliteRepository::applyRemote(const QVector<Operation> &remoteOperations, QString *errorMessage)
{
    return applyRemoteInternal(remoteOperations, {}, errorMessage);
}

bool SqliteRepository::applyRemoteBatch(
    const QVector<Operation> &operations, const OperationRanges &excludedRanges, QString *errorMessage)
{
    return applyRemoteInternal(operations, excludedRanges, errorMessage);
}

bool SqliteRepository::isSequenceExcluded(const Id &deviceId, Operation::Sequence sequence) const
{
    if (!isOpen() || sequence == 0)
        return false;
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT 1 FROM sync_excluded_ranges "
        "WHERE device_id = ? AND first_sequence <= ? AND last_sequence >= ? LIMIT 1"));
    query.addBindValue(deviceId);
    query.addBindValue(QVariant::fromValue<qulonglong>(sequence));
    query.addBindValue(QVariant::fromValue<qulonglong>(sequence));
    return query.exec() && query.next();
}

bool SqliteRepository::applyRemoteInternal(
    const QVector<Operation> &remoteOperations, const OperationRanges &excludedRanges, QString *errorMessage)
{
    if (!isOpen())
        return reject(errorMessage, QStringLiteral("Repository is not open."));
    if (remoteOperations.isEmpty() && excludedRanges.isEmpty())
        return accept(errorMessage);

    Transaction transaction(m_db);
    if (!transaction.start(errorMessage))
        return false;
    m_conflictsChanged = false;
    QSet<Id> changedSpaces;
    QSet<Id> changedAttachments;
    bool spaceListChanged = false;
    for (const Operation &operation : remoteOperations) {
        if (operation.schemaVersion != Operation::CurrentSchemaVersion)
            return reject(errorMessage, QStringLiteral("Unsupported remote operation schema version."));
        if (!validate(operation, errorMessage))
            return false;

        const auto existing = this->operation(operation.opId);
        if (existing) {
            if (!operationsEqual(*existing, operation))
                return reject(errorMessage, QStringLiteral("The same operation identifier has different contents."));
            continue;
        }
        {
            QSqlQuery pairQuery(m_db);
            pairQuery.prepare(QStringLiteral("SELECT op_id FROM operations WHERE device_id = ? AND sequence = ?"));
            pairQuery.addBindValue(operation.deviceId);
            pairQuery.addBindValue(QVariant::fromValue<qulonglong>(operation.sequence));
            if (!pairQuery.exec())
                return reject(errorMessage, queryError(pairQuery, QStringLiteral("Cannot check operation uniqueness.")));
            if (pairQuery.next())
                return reject(errorMessage, QStringLiteral("Device sequence already belongs to another operation."));
        }
        if (!appendJournal(operation, errorMessage) || !materializeRemote(operation, errorMessage))
            return false;
        if (operation.type.startsWith(QStringLiteral("entry."))
            || operation.type == QStringLiteral("conflict.resolve")
            || operation.type == QStringLiteral("space.replace")
            || operation.type == QStringLiteral("space.delete")) {
            changedSpaces.insert(operation.spaceId);
        }
        if (operation.type.startsWith(QStringLiteral("entry.attachment_"))
            || operation.type == QStringLiteral("space.replace")) {
            changedAttachments.insert(operation.entityId);
        }
        if (operation.type == QStringLiteral("space.create")
            || operation.type == QStringLiteral("space.rename")
            || operation.type == QStringLiteral("space.set_sync_scope")
            || operation.type == QStringLiteral("space.delete")) {
            spaceListChanged = true;
        }
    }
    for (auto device = excludedRanges.cbegin(); device != excludedRanges.cend(); ++device) {
        if (!isValidId(device.key()))
            return reject(errorMessage, QStringLiteral("Excluded ranges contain an invalid device identifier."));
        for (const SequenceRange &range : device.value()) {
            if (range.isEmpty() || range.first == 0
                || range.last > static_cast<Operation::Sequence>(std::numeric_limits<qint64>::max())) {
                return reject(errorMessage, QStringLiteral("Excluded ranges contain an invalid sequence."));
            }
            if (!executeSql(m_db, QStringLiteral(
                    "INSERT OR IGNORE INTO sync_excluded_ranges(device_id, first_sequence, last_sequence) "
                    "VALUES(?, ?, ?)"),
                    {device.key(), QVariant::fromValue<qulonglong>(range.first),
                        QVariant::fromValue<qulonglong>(range.last)}, errorMessage)) {
                return false;
            }
        }
        if (!device.value().isEmpty() && !advanceReceivedSequence(device.key(), errorMessage))
            return false;
    }
    if (!transaction.commit(errorMessage))
        return false;
    if (spaceListChanged)
        emit spacesChanged();
    for (const Id &spaceId : std::as_const(changedSpaces))
        emit entriesChanged(spaceId, QDate());
    for (const Id &entryId : std::as_const(changedAttachments))
        emit attachmentsChanged(entryId);
    if (m_conflictsChanged)
        emit conflictsChanged();
    return accept(errorMessage);
}

bool SqliteRepository::materializeSelection(
    const Operation &resolution, QSet<Id> &visiting, QString *errorMessage)
{
    const Id selectedId = resolution.payload.value(QStringLiteral("selected_op_id")).toString();
    if (visiting.contains(resolution.opId))
        return reject(errorMessage, QStringLiteral("Cyclic conflict resolution reference."));
    visiting.insert(resolution.opId);
    const auto selected = operation(selectedId);
    if (!selected)
        return reject(errorMessage, QStringLiteral("Selected conflict version is absent from the journal."));
    if (selected->type == QStringLiteral("conflict.resolve"))
        return materializeSelection(*selected, visiting, errorMessage);

    if (selected->type.startsWith(QStringLiteral("entry."))
        && selected->type != QStringLiteral("entry.delete")
        && selected->type != QStringLiteral("entry.restore")
        && selected->type != QStringLiteral("entry.create")) {
        bool deleted = false;
        const auto current = entryRecord(selected->entityId, true, &deleted);
        if (current && deleted) {
            const auto owningSpace = spaceRecord(selected->spaceId, true);
            if (!owningSpace)
                return reject(errorMessage, QStringLiteral("Selected entry space does not exist."));
            const QVariant restoredDeletion = owningSpace->deletedAt.isNull()
                ? QVariant() : QVariant(dateTimeToDb(owningSpace->deletedAt));
            if (!executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE id = ?"),
                    {restoredDeletion, selected->entityId}, errorMessage)) {
                return false;
            }
        }
    }
    return materializeOperation(*selected, errorMessage);
}

bool SqliteRepository::materializeResolution(const Operation &operation, QString *errorMessage)
{
    const Id conflictId = operation.payload.value(QStringLiteral("conflict_id")).toString();
    const Id selectedId = operation.payload.value(QStringLiteral("selected_op_id")).toString();
    const auto current = conflictRecord(conflictId);
    if (!current || current->spaceId != operation.spaceId || current->entityId != operation.entityId
        || !current->operationIds.contains(selectedId)) {
        return reject(errorMessage, QStringLiteral("Conflict resolution references an unknown conflict or version."));
    }

    QStringList payloadIds;
    const QJsonValue idsValue = operation.payload.value(QStringLiteral("operation_ids"));
    if (!idsValue.isArray())
        return reject(errorMessage, QStringLiteral("Conflict resolution must reference its conflicting operations."));
    for (const QJsonValue &id : idsValue.toArray())
        payloadIds.push_back(id.toString());
    QStringList expectedIds = current->operationIds;
    payloadIds.sort(Qt::CaseSensitive);
    expectedIds.sort(Qt::CaseSensitive);
    if (payloadIds != expectedIds)
        return reject(errorMessage, QStringLiteral("Conflict resolution references a different operation set."));

    QVector<Operation> resolutions;
    for (const Operation &candidate : entityOperations(operation.entityId)) {
        if (candidate.opId != operation.opId && candidate.type == QStringLiteral("conflict.resolve")
            && candidate.payload.value(QStringLiteral("conflict_id")).toString() == conflictId) {
            resolutions.push_back(candidate);
        }
    }
    QVector<Operation> heads;
    for (const Operation &candidate : resolutions) {
        bool superseded = false;
        for (const Operation &other : resolutions) {
            if (CausalMerge::precedes(candidate, other)) {
                superseded = true;
                break;
            }
        }
        if (!superseded)
            heads.push_back(candidate);
    }

    bool incomingPrecedesAll = !heads.isEmpty();
    QStringList parallelIds{operation.opId};
    for (const Operation &head : heads) {
        if (!CausalMerge::precedes(operation, head))
            incomingPrecedesAll = false;
        if (CausalMerge::areConcurrent(head, operation)
            && head.payload.value(QStringLiteral("selected_op_id")) != operation.payload.value(QStringLiteral("selected_op_id"))) {
            parallelIds.push_back(head.opId);
        }
    }
    if (parallelIds.size() > 1) {
        Conflict parallel;
        parallel.id = CausalMerge::conflictId(
            operation.spaceId, operation.entityId, current->field, parallelIds);
        parallel.spaceId = operation.spaceId;
        parallel.entityId = operation.entityId;
        parallel.field = current->field;
        parallel.operationIds = parallelIds;
        parallel.createdAt = operation.createdAt;
        return storeConflict(parallel, errorMessage);
    }
    if (!incomingPrecedesAll) {
        QSet<Id> visiting;
        if (!materializeSelection(operation, visiting, errorMessage))
            return false;
    }
    if (!executeSql(m_db, QStringLiteral(
            "UPDATE sync_conflicts SET resolution_operation_id = ? WHERE id = ?"),
            {operation.opId, conflictId}, errorMessage)) {
        return false;
    }
    m_conflictsChanged = true;
    return true;
}

bool SqliteRepository::materializeRemote(const Operation &operation, QString *errorMessage)
{
    if (pairingBaseline().value(operation.deviceId, 0) >= operation.sequence)
        return true;
    if (operation.type == QStringLiteral("conflict.resolve"))
        return materializeResolution(operation, errorMessage);
    const MergeAction action = prepareMutation(operation, errorMessage);
    if (action == MergeAction::Failed)
        return false;
    if (action == MergeAction::Skip)
        return true;
    return materializeOperation(operation, errorMessage);
}

bool SqliteRepository::materializeDiaryReplacement(const Operation &operation, QString *errorMessage)
{
    if (operation.spaceId != builtInDiaryId() || operation.entityId != builtInDiaryId())
        return reject(errorMessage, QStringLiteral("Diary replacement must target the built-in diary."));
    const auto parsed = diaryEntriesFromSnapshot(operation.payload, errorMessage);
    if (!parsed)
        return false;

    QHash<Id, QJsonObject> objects;
    const QJsonArray values = operation.payload.value(QStringLiteral("entries")).toArray();
    for (const QJsonValue &value : values)
        objects.insert(value.toObject().value(QStringLiteral("id")).toString(), value.toObject());
    for (const Entry &entry : *parsed) {
        const auto existing = entryRecord(entry.id, true);
        if (existing && existing->spaceId != builtInDiaryId())
            return reject(errorMessage, QStringLiteral("A diary snapshot entry belongs to another space."));
    }

    if (!executeSql(m_db, QStringLiteral(
            "DELETE FROM attachments WHERE entry_id IN (SELECT id FROM entries WHERE space_id = ?)"),
            {builtInDiaryId()}, errorMessage)
        || !executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE space_id = ?"),
            {dateTimeToDb(operation.createdAt), builtInDiaryId()}, errorMessage)) {
        return false;
    }

    QSqlQuery resolvedConflicts(m_db);
    resolvedConflicts.prepare(QStringLiteral(
        "UPDATE sync_conflicts SET resolution_operation_id = ? "
        "WHERE space_id = ? AND resolution_operation_id IS NULL"));
    resolvedConflicts.addBindValue(operation.opId);
    resolvedConflicts.addBindValue(builtInDiaryId());
    if (!resolvedConflicts.exec())
        return reject(errorMessage, queryError(resolvedConflicts, QStringLiteral("Cannot resolve replaced diary conflicts.")));
    if (resolvedConflicts.numRowsAffected() > 0)
        m_conflictsChanged = true;

    for (const Entry &entry : parentsBeforeChildren(*parsed)) {
        if (!executeSql(m_db, QStringLiteral(
                "INSERT INTO entries(id, space_id, parent_id, kind, text, description, date, time, "
                "position, completed_at, created_at, deleted_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, NULL) "
                "ON CONFLICT(id) DO UPDATE SET "
                "space_id = excluded.space_id, parent_id = excluded.parent_id, kind = excluded.kind, "
                "text = excluded.text, description = excluded.description, date = excluded.date, "
                "time = excluded.time, position = excluded.position, completed_at = excluded.completed_at, "
                "created_at = excluded.created_at, deleted_at = NULL"),
                {entry.id, entry.spaceId, nullableString(entry.parentId), entryKindToDb(entry.kind), entry.text,
                    nullableString(entry.description), entry.date.toString(Qt::ISODate), nullableTime(entry.time),
                    entry.position, nullableDateTime(entry.completedAt), dateTimeToDb(entry.createdAt)},
                errorMessage)) {
            return false;
        }

        const QJsonValue attachmentsValue = objects.value(entry.id).value(QStringLiteral("attachments"));
        if (!attachmentsValue.isArray())
            return reject(errorMessage, QStringLiteral("A diary snapshot entry misses its attachment list."));
        Operation attachmentOperation;
        attachmentOperation.type = QStringLiteral("entry.attachment_add");
        attachmentOperation.spaceId = entry.spaceId;
        attachmentOperation.entityId = entry.id;
        for (const QJsonValue &value : attachmentsValue.toArray()) {
            if (!value.isObject())
                return reject(errorMessage, QStringLiteral("A diary snapshot contains an invalid attachment."));
            attachmentOperation.payload = value.toObject();
            const auto metadata = attachmentFromPayload(attachmentOperation, errorMessage);
            if (!metadata || !insertAttachmentRecord(entry.id, *metadata, operation.createdAt, errorMessage))
                return false;
        }
    }
    return true;
}

bool SqliteRepository::materializeOperation(const Operation &operation, QString *errorMessage)
{
    if (operation.type == QStringLiteral("space.replace"))
        return materializeDiaryReplacement(operation, errorMessage);
    if (operation.type == QStringLiteral("space.create")) {
        if (operation.entityId != operation.spaceId)
            return reject(errorMessage, QStringLiteral("space.create must target its own space."));
        if (spaceRecord(operation.spaceId, true))
            return reject(errorMessage, QStringLiteral("Remote space already exists."));
        const QString kind = operation.payload.value(QStringLiteral("kind")).toString();
        const QString scope = operation.payload.value(QStringLiteral("sync_scope")).toString();
        if ((kind != QStringLiteral("diary") && kind != QStringLiteral("category"))
            || (scope != QStringLiteral("local_only") && scope != QStringLiteral("user_devices"))) {
            return reject(errorMessage, QStringLiteral("Remote space has an unknown kind or synchronization scope."));
        }
        Space remoteSpace;
        remoteSpace.id = operation.spaceId;
        remoteSpace.name = operation.payload.value(QStringLiteral("name")).toString();
        remoteSpace.kind = spaceKindFromDb(kind);
        remoteSpace.syncScope = syncScopeFromDb(scope);
        remoteSpace.createdAt = dateTimeFromDb(operation.payload.value(QStringLiteral("created_at")).toString());
        if (!validate(remoteSpace, errorMessage))
            return false;
        return insertSpaceRecord(remoteSpace, errorMessage);
    }
    if (operation.type == QStringLiteral("space.rename")) {
        const QString name = operation.payload.value(QStringLiteral("name")).toString();
        if (name.trimmed().isEmpty() || !spaceRecord(operation.spaceId, true))
            return reject(errorMessage, QStringLiteral("Remote space rename is invalid."));
        return executeSql(m_db, QStringLiteral("UPDATE spaces SET name = ? WHERE id = ?"),
            {name, operation.spaceId}, errorMessage);
    }
    if (operation.type == QStringLiteral("space.set_sync_scope")) {
        const QString scope = operation.payload.value(QStringLiteral("sync_scope")).toString();
        if ((scope != QStringLiteral("local_only") && scope != QStringLiteral("user_devices"))
            || !spaceRecord(operation.spaceId, true)) {
            return reject(errorMessage, QStringLiteral("Remote space synchronization scope is invalid."));
        }
        return executeSql(m_db, QStringLiteral("UPDATE spaces SET sync_scope = ? WHERE id = ?"),
            {scope, operation.spaceId}, errorMessage);
    }

    if (operation.type == QStringLiteral("space.delete")) {
        if (operation.entityId != operation.spaceId)
            return reject(errorMessage, QStringLiteral("space.delete must target its own space."));
        const auto remoteSpace = spaceRecord(operation.spaceId, true);
        const QDateTime deletedAt = dateTimeFromDb(operation.payload.value(QStringLiteral("deleted_at")).toString());
        if (!remoteSpace || remoteSpace->kind != Space::Kind::Category || !deletedAt.isValid())
            return reject(errorMessage, QStringLiteral("Remote space deletion is invalid."));
        if (!executeSql(m_db, QStringLiteral("UPDATE spaces SET deleted_at = ? WHERE id = ?"),
                {dateTimeToDb(deletedAt), operation.spaceId}, errorMessage)
            || !executeSql(m_db, QStringLiteral(
                "UPDATE entries SET deleted_at = ? WHERE space_id = ? AND deleted_at IS NULL"),
                {dateTimeToDb(deletedAt), operation.spaceId}, errorMessage)) {
            return false;
        }
        return true;
    }

    if (operation.type == QStringLiteral("entry.create")) {
        const auto remoteSpace = spaceRecord(operation.spaceId, true);
        if (!remoteSpace)
            return reject(errorMessage, QStringLiteral("Remote entry space does not exist."));
        if (entryRecord(operation.entityId, true))
            return reject(errorMessage, QStringLiteral("Remote entry already exists."));
        auto remoteEntry = entryFromPayload(operation, errorMessage);
        if (!remoteEntry)
            return false;
        bool parentDeleted = false;
        if (!remoteEntry->parentId.isNull()) {
            const auto parent = entryRecord(remoteEntry->parentId, true, &parentDeleted);
            if (!parent || !parent->isTopLevel() || parent->spaceId != remoteEntry->spaceId
                || parent->kind != remoteEntry->kind) {
                return reject(errorMessage, QStringLiteral("Remote child violates the single-level parent contract."));
            }
            remoteEntry->date = parent->date;
        }
        if (!insertEntryRecord(*remoteEntry, errorMessage))
            return false;
        QDateTime deletedAt = remoteSpace->deletedAt;
        if (deletedAt.isNull() && parentDeleted) {
            QSqlQuery parent(m_db);
            parent.prepare(QStringLiteral("SELECT deleted_at FROM entries WHERE id = ?"));
            parent.addBindValue(remoteEntry->parentId);
            if (!parent.exec() || !parent.next())
                return reject(errorMessage, queryError(parent, QStringLiteral("Cannot read the deleted parent tombstone.")));
            deletedAt = dateTimeFromDb(parent.value(0).toString());
        }
        if (!deletedAt.isNull()) {
            return executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE id = ?"),
                {dateTimeToDb(deletedAt), remoteEntry->id}, errorMessage);
        }
        return true;
    }

    if (operation.type == QStringLiteral("entry.delete") || operation.type == QStringLiteral("entry.restore")) {
        const auto current = entryRecord(operation.entityId, true);
        if (!current || current->spaceId != operation.spaceId)
            return reject(errorMessage, QStringLiteral("Remote deletion target does not exist."));
        bool deleted = operation.type == QStringLiteral("entry.delete");
        QDateTime deletedAt;
        if (deleted) {
            deletedAt = dateTimeFromDb(operation.payload.value(QStringLiteral("deleted_at")).toString());
            if (!deletedAt.isValid())
                return reject(errorMessage, QStringLiteral("Remote tombstone has an invalid timestamp."));
        } else {
            const auto remoteSpace = spaceRecord(current->spaceId, true);
            if (!remoteSpace)
                return reject(errorMessage, QStringLiteral("Remote entry space does not exist."));
            if (!remoteSpace->deletedAt.isNull()) {
                deleted = true;
                deletedAt = remoteSpace->deletedAt;
            }
        }
        if (!executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE id = ?"),
                {deleted ? QVariant(dateTimeToDb(deletedAt)) : QVariant(), operation.entityId}, errorMessage)) {
            return false;
        }
        if (current->isTopLevel()) {
            return executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE parent_id = ?"),
                {deleted ? QVariant(dateTimeToDb(deletedAt)) : QVariant(), operation.entityId}, errorMessage);
        }
        return true;
    }

    const auto current = entryRecord(operation.entityId, true);
    if (!current || current->spaceId != operation.spaceId)
        return reject(errorMessage, QStringLiteral("Remote entry target does not exist."));

    if (operation.type == QStringLiteral("entry.attachment_add")) {
        const auto metadata = attachmentFromPayload(operation, errorMessage);
        if (!metadata)
            return false;
        if (const auto existing = attachmentRecord(operation.entityId, metadata->sha256)) {
            if (existing->size != metadata->size || existing->mimeType != metadata->mimeType
                || existing->displayName != metadata->displayName) {
                return reject(errorMessage, QStringLiteral("Remote attachment link has conflicting metadata."));
            }
            return accept(errorMessage);
        }
        // A remote operation is materialized before its blob arrives. Sync can
        // request the hash through missingBlobHashes() without hiding the entry.
        return insertAttachmentRecord(operation.entityId, *metadata, operation.createdAt, errorMessage);
    }
    if (operation.type == QStringLiteral("entry.attachment_remove")) {
        const QString sha256 = operation.payload.value(QStringLiteral("sha256")).toString();
        if (!AttachmentPolicy::isValidSha256(sha256))
            return reject(errorMessage, QStringLiteral("Remote attachment removal has an invalid hash."));
        return executeSql(m_db, QStringLiteral("DELETE FROM attachments WHERE entry_id = ? AND sha256 = ?"),
            {operation.entityId, sha256}, errorMessage);
    }

    if (operation.type == QStringLiteral("entry.set_text")) {
        const QString text = operation.payload.value(QStringLiteral("text")).toString();
        if (text.trimmed().isEmpty())
            return reject(errorMessage, QStringLiteral("Remote entry text must not be empty."));
        return executeSql(m_db, QStringLiteral("UPDATE entries SET text = ? WHERE id = ?"),
            {text, operation.entityId}, errorMessage);
    }
    if (operation.type == QStringLiteral("entry.set_description")) {
        if (current->kind != Entry::Kind::Task || !current->isTopLevel())
            return reject(errorMessage, QStringLiteral("Remote description target is not a top-level task."));
        const QJsonValue value = operation.payload.value(QStringLiteral("description"));
        const QString description = value.isNull() ? QString() : value.toString();
        return executeSql(m_db, QStringLiteral("UPDATE entries SET description = ? WHERE id = ?"),
            {nullableString(description), operation.entityId}, errorMessage);
    }
    if (operation.type == QStringLiteral("entry.set_date")) {
        const QDate date = QDate::fromString(operation.payload.value(QStringLiteral("date")).toString(), Qt::ISODate);
        if (!date.isValid())
            return reject(errorMessage, QStringLiteral("Remote entry date is invalid."));
        if (!executeSql(m_db, QStringLiteral("UPDATE entries SET date = ? WHERE id = ?"),
                {date.toString(Qt::ISODate), operation.entityId}, errorMessage)) {
            return false;
        }
        if (current->isTopLevel()) {
            return executeSql(m_db, QStringLiteral("UPDATE entries SET date = ? WHERE parent_id = ?"),
                {date.toString(Qt::ISODate), operation.entityId}, errorMessage);
        }
        return true;
    }
    if (operation.type == QStringLiteral("entry.set_time")) {
        if (current->kind != Entry::Kind::Task || !current->isTopLevel())
            return reject(errorMessage, QStringLiteral("Remote time target is not a top-level task."));
        const QJsonValue value = operation.payload.value(QStringLiteral("time"));
        if (!value.isNull() && !value.isString())
            return reject(errorMessage, QStringLiteral("Remote entry time is invalid."));
        const QTime time = value.isNull() ? QTime() : timeFromDb(value.toString());
        if ((!value.isNull() && !time.isValid())
                || (!time.isNull() && (time.second() != 0 || time.msec() != 0)))
            return reject(errorMessage, QStringLiteral("Remote entry time must use HH:mm."));
        return executeSql(m_db, QStringLiteral("UPDATE entries SET time = ? WHERE id = ?"),
            {nullableTime(time), operation.entityId}, errorMessage);
    }
    if (operation.type == QStringLiteral("entry.set_position")) {
        const auto position = numericPosition(operation.payload, errorMessage);
        if (!position)
            return false;
        return executeSql(m_db, QStringLiteral("UPDATE entries SET position = ? WHERE id = ?"),
            {static_cast<qint64>(*position), operation.entityId}, errorMessage);
    }
    if (operation.type == QStringLiteral("entry.set_parent")) {
        const QJsonValue value = operation.payload.value(QStringLiteral("parent_id"));
        const Id parentId = value.isNull() ? QString() : value.toString();
        bool parentDeleted = false;
        QDate parentDate = current->date;
        if (!parentId.isNull()) {
            const auto parent = entryRecord(parentId, true, &parentDeleted);
            if (parentId == operation.entityId || !parent || !parent->isTopLevel() || hasChildren(operation.entityId)
                || parent->spaceId != current->spaceId || parent->kind != current->kind
                || !current->description.isNull() || !current->time.isNull()) {
                return reject(errorMessage, QStringLiteral("Remote parent change violates the single-level contract."));
            }
            parentDate = parent->date;
        }
        if (!executeSql(m_db, QStringLiteral("UPDATE entries SET parent_id = ?, date = ? WHERE id = ?"),
                {nullableString(parentId), parentDate.toString(Qt::ISODate), operation.entityId}, errorMessage)) {
            return false;
        }
        const auto remoteSpace = spaceRecord(current->spaceId, true);
        if (remoteSpace && !remoteSpace->deletedAt.isNull()) {
            return executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE id = ?"),
                {dateTimeToDb(remoteSpace->deletedAt), operation.entityId}, errorMessage);
        }
        if (parentDeleted) {
            QSqlQuery parent(m_db);
            parent.prepare(QStringLiteral("SELECT deleted_at FROM entries WHERE id = ?"));
            parent.addBindValue(parentId);
            if (!parent.exec() || !parent.next())
                return reject(errorMessage, queryError(parent, QStringLiteral("Cannot read the deleted parent tombstone.")));
            return executeSql(m_db, QStringLiteral("UPDATE entries SET deleted_at = ? WHERE id = ?"),
                {parent.value(0), operation.entityId}, errorMessage);
        }
        return true;
    }
    if (operation.type == QStringLiteral("entry.set_completed")) {
        const QJsonValue value = operation.payload.value(QStringLiteral("completed_at"));
        QDateTime completedAt;
        if (!value.isNull()) {
            completedAt = dateTimeFromDb(value.toString());
            if (!completedAt.isValid())
                return reject(errorMessage, QStringLiteral("Remote completion timestamp is invalid."));
        }
        return executeSql(m_db, QStringLiteral("UPDATE entries SET completed_at = ? WHERE id = ?"),
            {nullableDateTime(completedAt), operation.entityId}, errorMessage);
    }

    return reject(errorMessage, QStringLiteral("Unsupported operation type: %1").arg(operation.type));
}

} // namespace ThatDoIt
