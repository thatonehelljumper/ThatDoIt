import QtQuick
import QtQuick.Controls

TextField {
    id: control

    color: Theme.text
    placeholderTextColor: Theme.textFaint
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentForeground
    selectByMouse: true
    font.pixelSize: 14
    leftPadding: 12
    rightPadding: 12
    implicitHeight: 42
    Accessible.name: placeholderText
    // На сенсорном экране поле не фокусируется по нажатию (иначе клавиатура
    // открывается в начале свайпа/прокрутки): фокус и курсор ставит только
    // чистый тап. Обработчик забирает эксклюзивный захват, чтобы сам TextField
    // не перехватывал касание раньше; при уводе пальца жест отменяется
    // (прокрутка уводит захват), а фокус не ставится.
    focusPolicy: Theme.isTouch ? Qt.TabFocus : Qt.StrongFocus

    AppTapHandler {
        id: touchTap
        enabled: Theme.isTouch && control.enabled
        gesturePolicy: TapHandler.WithinBounds
        onTapped: function(eventPoint, button) {
            if (slopExceeded) return
            control.cursorPosition = control.positionAt(
                eventPoint.position.x, control.height / 2)
            control.forceActiveFocus(Qt.MouseFocusReason)
        }
    }

    background: Rectangle {
        radius: Theme.radiusSmall
        color: control.enabled ? Theme.surface : Theme.surfaceMuted
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.accent : (control.hovered ? Theme.textMuted : Theme.border)
    }
}
