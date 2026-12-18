#pragma once

#include <QObject>
#include <QString>

namespace ThatDoIt {

class DatePicker : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;
    ~DatePicker() override;

    Q_INVOKABLE bool pickDate(const QString &dateIso);

signals:
    void dateSelected(const QString &dateIso);
};

} // namespace ThatDoIt
