#pragma once

#include "core/Id.h"

#include <QDate>
#include <QDateTime>
#include <QObject>
#include <QTime>

namespace ThatDoIt {

struct Entry
{
    Q_GADGET
    Q_PROPERTY(Id id MEMBER id)
    Q_PROPERTY(Id spaceId MEMBER spaceId)
    Q_PROPERTY(Id parentId MEMBER parentId)
    Q_PROPERTY(Kind kind MEMBER kind)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(QString description MEMBER description)
    Q_PROPERTY(QDate date MEMBER date)
    Q_PROPERTY(QTime time MEMBER time)
    Q_PROPERTY(qint64 position MEMBER position)
    Q_PROPERTY(QDateTime completedAt MEMBER completedAt)
    Q_PROPERTY(QDateTime createdAt MEMBER createdAt)
    Q_PROPERTY(bool topLevel READ isTopLevel)
    Q_PROPERTY(bool completed READ isCompleted)

public:
    enum class Kind {
        Point,
        Task,
    };
    Q_ENUM(Kind)

    Id id;
    Id spaceId;
    // Null for a top-level entry. A non-null value must be a valid parent UUID.
    // Repositories enforce the single nesting level using the parent entry.
    Id parentId;
    Kind kind = Kind::Point;
    QString text;
    // Null when absent. Points and child entries must keep it null.
    QString description;
    // The only scheduling date of the entry; moving an entry changes this value.
    QDate date;
    // Null when no time is set. Points and child entries must keep it null.
    QTime time;
    qint64 position = 0;
    // Null means not completed; completion never implies physical deletion.
    QDateTime completedAt;
    QDateTime createdAt;

    [[nodiscard]] bool isTopLevel() const { return parentId.isNull(); }
    [[nodiscard]] bool isCompleted() const { return completedAt.isValid(); }
};

} // namespace ThatDoIt
