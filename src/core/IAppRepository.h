#pragma once

#include "core/DaySummary.h"
#include "core/Entry.h"
#include "core/Space.h"

#include <QObject>
#include <QVector>
#include <optional>

namespace ThatDoIt {

// Synchronous UI boundary over the local domain/storage implementation.
// UI adapters can expose this QObject to QML without depending on SQLite.
class IAppRepository : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(IAppRepository)

public:
    using QObject::QObject;
    ~IAppRepository() override;

    [[nodiscard]] virtual QVector<Space> spaces() const = 0;
    [[nodiscard]] virtual std::optional<Space> space(const Id &spaceId) const = 0;
    [[nodiscard]] virtual QVector<Entry> entries(
        const Id &spaceId, const QDate &date, bool includeCompleted) const = 0;
    [[nodiscard]] virtual std::optional<Entry> entry(const Id &entryId) const = 0;
    [[nodiscard]] virtual DaySummary daySummary(const Id &spaceId, const QDate &date) const = 0;
    // All days with entries, newest first; children never affect counters.
    [[nodiscard]] virtual QVector<DaySummary> history(const Id &spaceId, int limit) const = 0;
    [[nodiscard]] virtual QVector<Entry> upcomingEntries(const QDate &fromDate, int limit) const = 0;
    [[nodiscard]] virtual QVector<Entry> search(const QString &query) const = 0;

    virtual bool createSpace(const Space &space, QString *errorMessage = nullptr) = 0;
    virtual bool renameSpace(const Id &spaceId, const QString &name, QString *errorMessage = nullptr) = 0;
    virtual bool setSpaceSyncScope(
        const Id &spaceId, Space::SyncScope syncScope, QString *errorMessage = nullptr) = 0;
    // Explicit category deletion writes a tombstone; the built-in diary cannot be deleted.
    virtual bool deleteSpace(const Id &spaceId, QString *errorMessage = nullptr) = 0;
    virtual bool clearAllData(QString *errorMessage = nullptr) = 0;

    virtual bool createEntry(const Entry &entry, QString *errorMessage = nullptr) = 0;
    virtual bool setEntryText(const Id &entryId, const QString &text, QString *errorMessage = nullptr) = 0;
    virtual bool setEntryDescription(
        const Id &entryId, const QString &description, QString *errorMessage = nullptr) = 0;
    virtual bool setEntryDate(const Id &entryId, const QDate &date, QString *errorMessage = nullptr) = 0;
    virtual bool setEntryTime(const Id &entryId, const QTime &time, QString *errorMessage = nullptr) = 0;
    virtual bool setEntryPosition(const Id &entryId, qint64 position, QString *errorMessage = nullptr) = 0;
    // A null parentId moves the entry to the top level; implementations reject depth > 1.
    virtual bool setEntryParent(const Id &entryId, const Id &parentId, QString *errorMessage = nullptr) = 0;
    // Completion changes the parent/child group atomically and emits operations per entity.
    virtual bool setEntryCompleted(const Id &entryId, bool completed, QString *errorMessage = nullptr) = 0;
    // Explicit deletion writes a tombstone; completion must never call this method.
    virtual bool deleteEntry(const Id &entryId, QString *errorMessage = nullptr) = 0;
    virtual bool restoreEntry(const Id &entryId, QString *errorMessage = nullptr) = 0;

signals:
    void spacesChanged();
    void entriesChanged(const QString &spaceId, const QDate &date);
};

} // namespace ThatDoIt
