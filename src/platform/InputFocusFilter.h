#pragma once

#include <QObject>

namespace ThatDoIt {

class InputFocusFilter final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

} // namespace ThatDoIt
