#include "ui/MockAppRepository.h"

#include "core/Validation.h"

#include <QDateTime>
#include <QMap>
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

QDateTime nowUtc()
{
    return QDateTime::currentDateTimeUtc();
}

bool entryOrder(const Entry &left, const Entry &right)
{
    if (left.position != right.position)
        return left.position < right.position;
    if (left.createdAt != right.createdAt)
        return left.createdAt < right.createdAt;
    return left.id < right.id;
}

} // namespace

MockAppRepository::MockAppRepository(QObject *parent)
    : IAppRepository(parent)
{
    seed();
}

const Id &MockAppRepository::builtInDiaryId()
{
    static const Id id = QStringLiteral("00000000-0000-4000-8000-000000000001");
    return id;
}

QVector<Space> MockAppRepository::spaces() const
{
    QVector<Space> result;
    for (const Space &space : m_spaces) {
        if (space.deletedAt.isNull())
            result.push_back(space);
    }
    std::sort(result.begin(), result.end(), [](const Space &left, const Space &right) {
        if (left.kind != right.kind)
            return left.kind == Space::Kind::Diary;
        if (left.createdAt != right.createdAt)
            return left.createdAt < right.createdAt;
        return left.id < right.id;
    });
    return result;
}

std::optional<Space> MockAppRepository::space(const Id &spaceId) const
{
    const int index = indexOfSpace(spaceId);
    if (index < 0 || !m_spaces.at(index).deletedAt.isNull())
        return std::nullopt;
    return m_spaces.at(index);
}

QVector<Entry> MockAppRepository::entries(
    const Id &spaceId, const QDate &date, bool includeCompleted) const
{
    QVector<Entry> topLevel;
    QVector<Entry> all;
    for (const Entry &candidate : m_entries) {
        if (m_deleted.contains(candidate.id) || candidate.spaceId != spaceId || candidate.date != date)
            continue;
        if (!includeCompleted && candidate.isCompleted())
            continue;
        all.push_back(candidate);
        if (candidate.isTopLevel())
            topLevel.push_back(candidate);
    }
    std::sort(topLevel.begin(), topLevel.end(), entryOrder);

    QVector<Entry> result;
    for (const Entry &parent : topLevel) {
        result.push_back(parent);
        QVector<Entry> childEntries;
        for (const Entry &candidate : all) {
            if (candidate.parentId == parent.id)
                childEntries.push_back(candidate);
        }
        std::sort(childEntries.begin(), childEntries.end(), entryOrder);
        result.append(childEntries);
    }
    return result;
}

std::optional<Entry> MockAppRepository::entry(const Id &entryId) const
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return std::nullopt;
    return m_entries.at(index);
}

DaySummary MockAppRepository::daySummary(const Id &spaceId, const QDate &date) const
{
    DaySummary summary;
    summary.date = date;
    for (const Entry &candidate : m_entries) {
        if (m_deleted.contains(candidate.id) || candidate.spaceId != spaceId
            || candidate.date != date || !candidate.isTopLevel()) {
            continue;
        }
        ++summary.total;
        if (candidate.isCompleted())
            ++summary.completed;
    }
    return summary;
}

QVector<DaySummary> MockAppRepository::history(const Id &spaceId, int limit) const
{
    QVector<DaySummary> result;
    if (limit <= 0)
        return result;

    QMap<QDate, DaySummary> byDate;
    for (const Entry &candidate : m_entries) {
        if (m_deleted.contains(candidate.id) || candidate.spaceId != spaceId
            || !candidate.isTopLevel()) {
            continue;
        }
        DaySummary &summary = byDate[candidate.date];
        summary.date = candidate.date;
        ++summary.total;
        if (candidate.isCompleted())
            ++summary.completed;
    }
    for (auto it = byDate.cend(); it != byDate.cbegin() && result.size() < limit;) {
        --it;
        result.push_back(it.value());
    }
    return result;
}

QVector<Entry> MockAppRepository::upcomingEntries(const QDate &fromDate, int limit) const
{
    QVector<Entry> result;
    if (!fromDate.isValid() || limit <= 0)
        return result;
    for (const Entry &candidate : m_entries) {
        if (!m_deleted.contains(candidate.id) && candidate.isTopLevel()
            && !candidate.isCompleted() && candidate.date >= fromDate) {
            result.push_back(candidate);
        }
    }
    std::sort(result.begin(), result.end(), [](const Entry &left, const Entry &right) {
        if (left.date != right.date)
            return left.date < right.date;
        if (left.time.isNull() != right.time.isNull())
            return !left.time.isNull();
        if (left.time != right.time)
            return left.time < right.time;
        return entryOrder(left, right);
    });
    if (result.size() > limit)
        result.resize(limit);
    return result;
}

QVector<Entry> MockAppRepository::search(const QString &query) const
{
    QVector<Entry> result;
    const QString needle = query.trimmed();
    if (needle.isEmpty())
        return result;
    for (const Entry &candidate : m_entries) {
        if (m_deleted.contains(candidate.id))
            continue;
        if (candidate.text.contains(needle, Qt::CaseInsensitive)
            || (!candidate.description.isNull()
                && candidate.description.contains(needle, Qt::CaseInsensitive))) {
            result.push_back(candidate);
        }
    }
    std::sort(result.begin(), result.end(), [](const Entry &left, const Entry &right) {
        if (left.date != right.date)
            return left.date > right.date;
        return entryOrder(left, right);
    });
    return result;
}

bool MockAppRepository::createSpace(const Space &space, QString *errorMessage)
{
    if (!validate(space, errorMessage))
        return false;
    if (space.kind != Space::Kind::Category || space.id == builtInDiaryId()
        || !space.deletedAt.isNull())
        return reject(errorMessage, QStringLiteral("Можно создать только обычную категорию."));
    if (indexOfSpace(space.id) >= 0)
        return reject(errorMessage, QStringLiteral("Категория с таким идентификатором уже существует."));
    m_spaces.push_back(space);
    emit spacesChanged();
    return accept(errorMessage);
}

bool MockAppRepository::renameSpace(const Id &spaceId, const QString &name, QString *errorMessage)
{
    const int index = indexOfSpace(spaceId);
    if (index < 0 || !m_spaces.at(index).deletedAt.isNull())
        return reject(errorMessage, QStringLiteral("Категория не найдена."));
    if (name.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Введите название категории."));
    m_spaces[index].name = name.trimmed();
    emit spacesChanged();
    return accept(errorMessage);
}

bool MockAppRepository::setSpaceSyncScope(
    const Id &spaceId, Space::SyncScope syncScope, QString *errorMessage)
{
    const int index = indexOfSpace(spaceId);
    if (index < 0 || !m_spaces.at(index).deletedAt.isNull())
        return reject(errorMessage, QStringLiteral("Пространство не найдено."));
    if (syncScope != Space::SyncScope::LocalOnly && syncScope != Space::SyncScope::UserDevices) {
        return reject(errorMessage, QStringLiteral("Неизвестная область синхронизации."));
    }
    m_spaces[index].syncScope = syncScope;
    emit spacesChanged();
    return accept(errorMessage);
}

bool MockAppRepository::deleteSpace(const Id &spaceId, QString *errorMessage)
{
    const int index = indexOfSpace(spaceId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Категория не найдена."));
    if (m_spaces.at(index).kind != Space::Kind::Category || spaceId == builtInDiaryId())
        return reject(errorMessage, QStringLiteral("Встроенный ежедневник нельзя удалить."));
    if (!m_spaces.at(index).deletedAt.isNull())
        return accept(errorMessage);
    m_spaces[index].deletedAt = nowUtc();
    for (const Entry &entry : m_entries) {
        if (entry.spaceId == spaceId)
            m_deleted.insert(entry.id);
    }
    emit spacesChanged();
    emit entriesChanged(spaceId, QDate());
    return accept(errorMessage);
}

bool MockAppRepository::clearAllData(QString *errorMessage)
{
    m_entries.clear();
    m_deleted.clear();
    m_spaces.erase(std::remove_if(m_spaces.begin(), m_spaces.end(), [](const Space &space) {
        return space.kind != Space::Kind::Diary;
    }), m_spaces.end());
    emit spacesChanged();
    emit entriesChanged(builtInDiaryId(), QDate());
    return accept(errorMessage);
}

bool MockAppRepository::createEntry(const Entry &requestedEntry, QString *errorMessage)
{
    Entry newEntry = requestedEntry;
    newEntry.position = 0;
    if (!validate(newEntry, errorMessage))
        return false;
    const int spaceIndex = indexOfSpace(newEntry.spaceId);
    if (spaceIndex < 0 || !m_spaces.at(spaceIndex).deletedAt.isNull())
        return reject(errorMessage, QStringLiteral("Пространство не найдено."));
    if (indexOfEntry(newEntry.id, true) >= 0)
        return reject(errorMessage, QStringLiteral("Задача с таким идентификатором уже существует."));

    int parentIndex = -1;
    if (!newEntry.parentId.isNull()) {
        parentIndex = indexOfEntry(newEntry.parentId);
        if (parentIndex < 0)
            return reject(errorMessage, QStringLiteral("Родительская задача не найдена."));
        const Entry &parent = m_entries.at(parentIndex);
        if (!parent.isTopLevel())
            return reject(errorMessage, QStringLiteral("Допускается только один уровень вложенности."));
        if (parent.spaceId != newEntry.spaceId || parent.date != newEntry.date)
            return reject(errorMessage, QStringLiteral("Дочерняя задача должна быть в пространстве и дне родителя."));
        if (parent.kind != newEntry.kind)
            return reject(errorMessage, QStringLiteral("Тип дочерней задачи должен совпадать с родителем."));
    }

    for (Entry &candidate : m_entries) {
        if (!m_deleted.contains(candidate.id) && candidate.spaceId == newEntry.spaceId
            && candidate.date == newEntry.date && candidate.parentId == newEntry.parentId) {
            ++candidate.position;
        }
    }
    m_entries.push_back(newEntry);

    if (parentIndex >= 0) {
        const QVector<Entry> siblings = children(newEntry.parentId);
        const bool allCompleted = !siblings.isEmpty()
            && std::all_of(siblings.cbegin(), siblings.cend(), [](const Entry &child) { return child.isCompleted(); });
        if (allCompleted)
            setCompletion(parentIndex, true, nowUtc());
        else if (!newEntry.isCompleted())
            setCompletion(parentIndex, false, nowUtc());
    }
    emitChanged(newEntry);
    return accept(errorMessage);
}

bool MockAppRepository::setEntryText(const Id &entryId, const QString &text, QString *errorMessage)
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    if (text.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Текст задачи не должен быть пустым."));
    m_entries[index].text = text.trimmed();
    emitChanged(m_entries.at(index));
    return accept(errorMessage);
}

bool MockAppRepository::setEntryDescription(
    const Id &entryId, const QString &description, QString *errorMessage)
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    if (m_entries.at(index).kind != Entry::Kind::Task || !m_entries.at(index).isTopLevel())
        return reject(errorMessage, QStringLiteral("Описание доступно только полноценной задаче."));
    m_entries[index].description = description;
    emitChanged(m_entries.at(index));
    return accept(errorMessage);
}

bool MockAppRepository::setEntryDate(const Id &entryId, const QDate &date, QString *errorMessage)
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    if (!date.isValid())
        return reject(errorMessage, QStringLiteral("Укажите корректную дату."));
    if (!m_entries.at(index).isTopLevel())
        return reject(errorMessage, QStringLiteral("Переносится родительская задача, а не её дочерний элемент."));
    const Entry old = m_entries.at(index);
    if (old.date == date)
        return accept(errorMessage);

    for (Entry &candidate : m_entries) {
        if (!m_deleted.contains(candidate.id) && candidate.spaceId == old.spaceId
            && candidate.date == date && candidate.parentId.isNull()) {
            ++candidate.position;
        }
    }
    m_entries[index].date = date;
    m_entries[index].position = 0;
    for (Entry &candidate : m_entries) {
        if (candidate.parentId == old.id) {
            candidate.date = date;
            candidate.position = 0;
        }
    }
    emit entriesChanged(old.spaceId, old.date);
    emit entriesChanged(old.spaceId, date);
    return accept(errorMessage);
}

bool MockAppRepository::setEntryTime(const Id &entryId, const QTime &time, QString *errorMessage)
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    if (m_entries.at(index).kind != Entry::Kind::Task || !m_entries.at(index).isTopLevel())
        return reject(errorMessage, QStringLiteral("Время доступно только полноценной задаче."));
    if ((!time.isNull() && !time.isValid())
            || (!time.isNull() && (time.second() != 0 || time.msec() != 0)))
        return reject(errorMessage, QStringLiteral("Время указывается в формате ЧЧ:ММ."));
    if (m_entries.at(index).time == time && m_entries.at(index).time.isNull() == time.isNull())
        return accept(errorMessage);
    m_entries[index].time = time;
    emitChanged(m_entries.at(index));
    return accept(errorMessage);
}

bool MockAppRepository::setEntryPosition(const Id &entryId, qint64 position, QString *errorMessage)
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    if (position < 0)
        return reject(errorMessage, QStringLiteral("Позиция не может быть отрицательной."));
    m_entries[index].position = position;
    emitChanged(m_entries.at(index));
    return accept(errorMessage);
}

bool MockAppRepository::setEntryParent(const Id &entryId, const Id &parentId, QString *errorMessage)
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    if (entryId == parentId)
        return reject(errorMessage, QStringLiteral("Задача не может быть родителем самой себя."));
    if (!parentId.isNull()) {
        const int parentIndex = indexOfEntry(parentId);
        if (parentIndex < 0 || !m_entries.at(parentIndex).isTopLevel() || !children(entryId).isEmpty())
            return reject(errorMessage, QStringLiteral("Допускается только один уровень вложенности."));
        const Entry &parent = m_entries.at(parentIndex);
        Entry &child = m_entries[index];
        if (parent.spaceId != child.spaceId || parent.kind != child.kind || parent.date != child.date)
            return reject(errorMessage, QStringLiteral("Родитель и дочерняя задача должны иметь один день, тип и пространство."));
        if (!child.description.isNull() || !child.time.isNull())
            return reject(errorMessage, QStringLiteral("У дочернего элемента есть только текст и галочка."));
    }
    m_entries[index].parentId = parentId;
    emitChanged(m_entries.at(index));
    return accept(errorMessage);
}

bool MockAppRepository::setEntryCompleted(const Id &entryId, bool completed, QString *errorMessage)
{
    const int index = indexOfEntry(entryId);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    const QDateTime now = nowUtc();
    if (m_entries.at(index).isTopLevel()) {
        setCompletion(index, completed, now);
        for (Entry &candidate : m_entries) {
            if (candidate.parentId == entryId && !m_deleted.contains(candidate.id))
                candidate.completedAt = completed ? now : QDateTime();
        }
    } else {
        const Id parentId = m_entries.at(index).parentId;
        setCompletion(index, completed, now);
        const int parentIndex = indexOfEntry(parentId);
        if (parentIndex < 0)
            return reject(errorMessage, QStringLiteral("Родительская задача не найдена."));
        const QVector<Entry> siblings = children(parentId);
        const bool allCompleted = !siblings.isEmpty()
            && std::all_of(siblings.cbegin(), siblings.cend(), [](const Entry &child) { return child.isCompleted(); });
        if (!completed || allCompleted)
            setCompletion(parentIndex, completed, now);
    }
    emitChanged(m_entries.at(index));
    return accept(errorMessage);
}

bool MockAppRepository::deleteEntry(const Id &entryId, QString *errorMessage)
{
    const int index = indexOfEntry(entryId, true);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    const Entry current = m_entries.at(index);
    m_deleted.insert(entryId);
    if (current.isTopLevel()) {
        for (const Entry &candidate : m_entries) {
            if (candidate.parentId == entryId)
                m_deleted.insert(candidate.id);
        }
    }
    emitChanged(current);
    return accept(errorMessage);
}

bool MockAppRepository::restoreEntry(const Id &entryId, QString *errorMessage)
{
    const int index = indexOfEntry(entryId, true);
    if (index < 0)
        return reject(errorMessage, QStringLiteral("Задача не найдена."));
    m_deleted.remove(entryId);
    const Entry current = m_entries.at(index);
    if (current.isTopLevel()) {
        for (const Entry &candidate : m_entries) {
            if (candidate.parentId == entryId)
                m_deleted.remove(candidate.id);
        }
    }
    emitChanged(current);
    return accept(errorMessage);
}

int MockAppRepository::indexOfEntry(const Id &entryId, bool includeDeleted) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).id == entryId && (includeDeleted || !m_deleted.contains(entryId)))
            return i;
    }
    return -1;
}

int MockAppRepository::indexOfSpace(const Id &spaceId) const
{
    for (int i = 0; i < m_spaces.size(); ++i) {
        if (m_spaces.at(i).id == spaceId)
            return i;
    }
    return -1;
}

QVector<Entry> MockAppRepository::children(const Id &parentId, bool includeDeleted) const
{
    QVector<Entry> result;
    for (const Entry &candidate : m_entries) {
        if (candidate.parentId == parentId && (includeDeleted || !m_deleted.contains(candidate.id)))
            result.push_back(candidate);
    }
    std::sort(result.begin(), result.end(), entryOrder);
    return result;
}

void MockAppRepository::setCompletion(int index, bool completed, const QDateTime &now)
{
    m_entries[index].completedAt = completed ? now : QDateTime();
}

void MockAppRepository::emitChanged(const Entry &entry)
{
    emit entriesChanged(entry.spaceId, entry.date);
}

void MockAppRepository::seed()
{
    const QDate today = QDate::currentDate();
    const QDateTime created = nowUtc();

    Space diary;
    diary.id = builtInDiaryId();
    diary.name = QStringLiteral("Ежедневник");
    diary.kind = Space::Kind::Diary;
    diary.syncScope = Space::SyncScope::UserDevices;
    diary.createdAt = created.addDays(-30);
    m_spaces.push_back(diary);

    const QStringList categoryNames = {QStringLiteral("Работа"), QStringLiteral("Дом"), QStringLiteral("Учёба")};
    QVector<Id> categoryIds;
    for (int i = 0; i < categoryNames.size(); ++i) {
        Space category;
        category.id = createId();
        category.name = categoryNames.at(i);
        category.kind = Space::Kind::Category;
        category.syncScope = Space::SyncScope::UserDevices;
        category.createdAt = created.addDays(-20 + i);
        m_spaces.push_back(category);
        categoryIds.push_back(category.id);
    }

    auto add = [&](const Id &spaceId, const QDate &date, Entry::Kind kind, const QString &text,
                   const QString &description = QString(), const QString &time = QString(),
                   bool completed = false, const Id &parentId = Id()) -> Id {
        Entry item;
        item.id = createId();
        item.spaceId = spaceId;
        item.parentId = parentId;
        item.kind = kind;
        item.text = text;
        item.description = description;
        item.date = date;
        if (!time.isEmpty())
            item.time = QTime::fromString(time, QStringLiteral("HH:mm"));
        item.createdAt = created.addSecs(-static_cast<qint64>(m_entries.size()) * 60);
        if (completed)
            item.completedAt = created.addSecs(-3600);
        if (createEntry(item)) {
            return item.id;
        }
        return {};
    };

    add(diary.id, today, Entry::Kind::Point, QStringLiteral("Записать три мысли в ежедневник"));
    const Id planning = add(diary.id, today, Entry::Kind::Task, QStringLiteral("Спланировать неделю"),
        QStringLiteral("Выбрать главные дела и оставить время на отдых."), QStringLiteral("10:30"));
    add(diary.id, today, Entry::Kind::Task, QStringLiteral("Собрать список дел"), QString(), QString(), false, planning);
    add(diary.id, today, Entry::Kind::Task, QStringLiteral("Назначить время"), QString(), QString(), false, planning);
    add(diary.id, today, Entry::Kind::Point, QStringLiteral("Прогулка перед сном"), QString(), QString(), true);

    add(diary.id, today.addDays(-1), Entry::Kind::Point, QStringLiteral("Разобрать заметки"), QString(), QString(), true);
    add(diary.id, today.addDays(-1), Entry::Kind::Task, QStringLiteral("Оплатить интернет"),
        QStringLiteral("Сохранить квитанцию."), QString(), true);
    add(diary.id, today.addDays(-1), Entry::Kind::Point, QStringLiteral("Позвонить родителям"));
    add(diary.id, today.addDays(-2), Entry::Kind::Point, QStringLiteral("Записать итоги дня"), QString(), QString(), true);

    add(categoryIds.at(0), today, Entry::Kind::Task, QStringLiteral("Подготовить макет"),
        QStringLiteral("Проверить узкий и широкий экран."), QStringLiteral("14:00"));
    add(categoryIds.at(0), today.addDays(1), Entry::Kind::Point, QStringLiteral("Отправить коллегам обновление"));
    add(categoryIds.at(1), today.addDays(2), Entry::Kind::Point, QStringLiteral("Купить продукты"));
    add(categoryIds.at(2), today.addDays(-1), Entry::Kind::Task, QStringLiteral("Прочитать главу"),
        QStringLiteral("Сделать короткий конспект."), QString(), true);
}

} // namespace ThatDoIt
