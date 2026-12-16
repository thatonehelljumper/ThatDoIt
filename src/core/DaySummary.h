#pragma once

#include <QDate>
#include <QObject>

namespace ThatDoIt {

struct DaySummary
{
    Q_GADGET
    Q_PROPERTY(QDate date MEMBER date)
    Q_PROPERTY(int total MEMBER total)
    Q_PROPERTY(int completed MEMBER completed)

public:
    QDate date;
    // Counts only top-level entries and includes hidden completed entries.
    int total = 0;
    int completed = 0;
};

} // namespace ThatDoIt
