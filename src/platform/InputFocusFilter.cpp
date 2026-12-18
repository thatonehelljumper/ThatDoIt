#include "platform/InputFocusFilter.h"

#include <QEvent>
#include <QGuiApplication>
#include <QInputMethod>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTouchEvent>

namespace ThatDoIt {

bool InputFocusFilter::eventFilter(QObject *watched, QEvent *event)
{
    auto *window = qobject_cast<QQuickWindow *>(watched);
    if (!window)
        return false;

    QPointF scenePosition;
    if (event->type() == QEvent::MouseButtonPress) {
        const auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() != Qt::LeftButton)
            return false;
        scenePosition = mouseEvent->position();
    } else if (event->type() == QEvent::TouchBegin) {
        const auto *touchEvent = static_cast<QTouchEvent *>(event);
        if (touchEvent->points().isEmpty())
            return false;
        scenePosition = touchEvent->points().constFirst().position();
    } else {
        return false;
    }

    QQuickItem *focusedItem = window->activeFocusItem();
    if (!focusedItem)
        return false;

    const QPointF localPosition = focusedItem->mapFromScene(scenePosition);
    if (QRectF(QPointF(0, 0), focusedItem->size()).contains(localPosition))
        return false;

    focusedItem->setFocus(false);
    QGuiApplication::inputMethod()->hide();
    return false;
}

} // namespace ThatDoIt
