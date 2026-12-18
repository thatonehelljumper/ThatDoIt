#pragma once

#include <QObject>

namespace ThatDoIt {

// Системные жесты Android: резервирование краевых полос под свайпы панелей
// (API 29+) и передача кнопки/жеста «назад» в иерархию навигации Main.qml.
// Вне Android методы — безопасный no-op.
class AndroidGestures : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool backEnabled READ backEnabled WRITE setBackEnabled NOTIFY backEnabledChanged)

public:
    using QObject::QObject;

    bool backEnabled() const { return m_backEnabled; }
    void setBackEnabled(bool enabled);

    // leftEnabled / rightEnabled — резервировать ли левую и правую полосы
    // шириной edgeWidthDp под жесты открытия панелей вместо системного «назад».
    Q_INVOKABLE void setEdgeSwipeZones(bool leftEnabled, bool rightEnabled, int edgeWidthDp);
    Q_INVOKABLE void moveToBackground();

signals:
    void backEnabledChanged();
    void backPressed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool m_backEnabled = false;
    bool m_consumeBackRelease = false;
};

} // namespace ThatDoIt
