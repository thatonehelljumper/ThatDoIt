#pragma once

#include "core/IAppRepository.h"

#include <QSet>

namespace ThatDoIt {

// In-memory repository for UI development. It implements the same contract as
// the future persistent repository and intentionally owns the only mock entry set.
class MockAppRepository final : public IAppRepository
{
    Q_OBJECT
    Q_DISABLE_COPY(MockAppRepository)

public:
    explicit MockAppRepository(QObject *parent = nullptr);

    [[nodiscard]] static const Id &builtInDiaryId();

    [[nodiscard]] QVector<Space> spaces() const override;
    [[nodiscard]] std::optional<Space> space(const Id &spaceId) const override;
    [[nodiscard]] QVector<Entry> entries(
        const Id &spaceId, const QDate &date, bool includeCompleted) const override;
    [[nodiscard]] std::optional<Entry> entry(const Id &entryId) const override;
    [[nodiscard]] DaySummary daySummary(const Id &spaceId, const QDate &date) const override;
    [[nodiscard]] QVector<DaySummary> history(const Id &spaceId, int limit) const override;
    [[nodiscard]] QVector<Entry> upcomingEntries(const QDate &fromDate, int limit) const override;
    [[nodiscard]] QVector<Entry> search(const QString &query) const override;

    bool createSpace(const Space &space, QString *errorMessage = nullptr) override;
    bool renameSpace(const Id &spaceId, const QString &name, QString *errorMessage = nullptr) override;
    bool setSpaceSyncScope(
        const Id &spaceId, Space::SyncScope syncScope, QString *errorMessage = nullptr) override;
    bool deleteSpace(const Id &spaceId, QString *errorMessage = nullptr) override;
    bool clearAllData(QString *errorMessage = nullptr) override;

    bool createEntry(const Entry &entry, QString *errorMessage = nullptr) override;
    bool setEntryText(const Id &entryId, const QString &text, QString *errorMessage = nullptr) override;
    bool setEntryDescription(
        const Id &entryId, const QString &description, QString *errorMessage = nullptr) override;
    bool setEntryDate(const Id &entryId, const QDate &date, QString *errorMessage = nullptr) override;
    bool setEntryTime(const Id &entryId, const QTime &time, QString *errorMessage = nullptr) override;
    bool setEntryPosition(const Id &entryId, qint64 position, QString *errorMessage = nullptr) override;
    bool setEntryParent(const Id &entryId, const Id &parentId, QString *errorMessage = nullptr) override;
    bool setEntryCompleted(const Id &entryId, bool completed, QString *errorMessage = nullptr) override;
    bool deleteEntry(const Id &entryId, QString *errorMessage = nullptr) override;
    bool restoreEntry(const Id &entryId, QString *errorMessage = nullptr) override;

private:
    int indexOfEntry(const Id &entryId, bool includeDeleted = false) const;
    int indexOfSpace(const Id &spaceId) const;
    [[nodiscard]] QVector<Entry> children(const Id &parentId, bool includeDeleted = false) const;
    void seed();
    void setCompletion(int index, bool completed, const QDateTime &now);
    void emitChanged(const Entry &entry);

    QVector<Space> m_spaces;
    QVector<Entry> m_entries;
    QSet<Id> m_deleted;
};

} // namespace ThatDoIt
