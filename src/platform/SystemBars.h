#pragma once

#include <QObject>
#include <QString>

namespace ThatDoIt {

// Окраска системных полос Android (статус-бар и нижняя навигация) в цвета
// темы с контрастными иконками. На остальных платформах apply() — безопасный
// no-op, поэтому экземпляр регистрируется как context property "systemBars"
// везде, включая тесты.
class SystemBars : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // statusBarColor / navigationBarColor — "#rrggbb". Флаги задают светлые
    // (true) или тёмные (false) иконки соответствующей полосы.
    Q_INVOKABLE void apply(const QString &statusBarColor, const QString &navigationBarColor,
                           bool lightStatusBarIcons, bool lightNavigationBarIcons);
    // Лёгкий тактильный отклик (HapticFeedbackConstants.CLOCK_TICK) при
    // пересечении порога свайпа меню. Вне Android — no-op.
    Q_INVOKABLE void hapticTick();
};

} // namespace ThatDoIt
