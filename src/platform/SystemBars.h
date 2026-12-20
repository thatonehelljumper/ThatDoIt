#pragma once

#include <QObject>

namespace ThatDoIt {

// Окраска нижней навигационной полосы Android в цвет темы; цвет иконок
// выбирается по контрасту с фоном. На остальных платформах apply() — безопасный
// no-op, поэтому экземпляр регистрируется как context property "systemBars"
// везде, включая тесты.
class SystemBars : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // navigationBarColor — "#rrggbb".
    Q_INVOKABLE void apply(const QString &navigationBarColor);
    // Лёгкий тактильный отклик (HapticFeedbackConstants.CLOCK_TICK) при
    // пересечении порога свайпа меню. Вне Android — no-op.
    Q_INVOKABLE void hapticTick();
};

} // namespace ThatDoIt
