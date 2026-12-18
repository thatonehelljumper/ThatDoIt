import QtQuick
import QtQuick.Controls

Button {
    id: control

    property string variant: "secondary"
    property bool selected: false
    property bool alignLeft: false
    readonly property bool pointerHovered: pointerHover.hovered
    // Акцентная обводка: выбранный пункт и явный фокус с клавиатуры.
    // На десктопе также наведение мыши; на сенсорном экране касание
    // фокус не ставит и подсветки не оставляет.
    readonly property bool accentFrame: control.selected
        || (control.activeFocus && (!Theme.isTouch || isKeyboardFocusReason(control.focusReason)))
        || (control.pointerHovered && !Theme.isTouch)

    function isKeyboardFocusReason(reason) {
        return reason === Qt.TabFocusReason || reason === Qt.BacktabFocusReason
            || reason === Qt.ShortcutFocusReason
    }

    leftPadding: 14
    rightPadding: 14
    topPadding: 9
    bottomPadding: 9
    implicitHeight: 40
    hoverEnabled: false
    focusPolicy: Qt.TabFocus
    font.pixelSize: 14
    Accessible.name: text

    HoverHandler {
        id: pointerHover
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
    }

    // На сенсорном экране кнопка активируется только чистым тапом:
    // зажатие с уводом пальца (свайп меню, прокрутка) отменяет нажатие,
    // а сама кнопка событий указателя не получает — липкой подсветки
    // по зажатию (down) не возникает. Клавиатура и программный click()
    // работают как раньше.
    AppTapHandler {
        id: touchTap
        enabled: Theme.isTouch && control.enabled
        gesturePolicy: TapHandler.DragWithinBounds
        onTapped: {
            if (slopExceeded) return
            control.click()
        }
    }

    contentItem: Text {
        text: control.text
        color: !control.enabled ? Theme.textFaint
            : control.variant === "primary" ? Theme.accentForeground
            : control.variant === "danger" ? Theme.dangerForeground : Theme.text
        font.family: control.font.family
        font.pixelSize: control.font.pixelSize
        font.weight: control.variant === "primary" ? Font.DemiBold : Font.Medium
        font.italic: control.font.italic
        font.underline: control.font.underline
        font.strikeout: control.font.strikeout
        horizontalAlignment: control.alignLeft ? Text.AlignLeft : Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: Theme.radiusSmall
        // Подсветка по down/hover показывается только на десктопе.
        readonly property bool pressedLook: !Theme.isTouch && (control.down || control.pointerHovered)
        color: {
            if (!control.enabled)
                return Theme.surfaceMuted
            if (control.variant === "primary")
                return pressedLook ? Theme.accentHover : Theme.accent
            if (control.variant === "danger")
                return pressedLook
                    ? (Theme.dark ? Qt.lighter(Theme.danger, 1.15) : Qt.darker(Theme.danger, 1.12))
                    : Theme.danger
            if (control.variant === "ghost")
                return control.selected ? Theme.accentSoft
                    : (pressedLook ? Theme.surfaceMuted : "transparent")
            if (control.selected)
                return Theme.accentSoft
            return pressedLook ? Theme.surfaceMuted : Theme.surface
        }
        border.width: control.accentFrame ? 2 : (control.variant === "secondary" ? 1 : 0)
        border.color: control.accentFrame ? Theme.accent : Theme.border
    }
}
