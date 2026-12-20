import QtQuick
import QtQuick.Controls

Button {
    id: control

    property string variant: "secondary"
    property bool selected: false
    property bool alignLeft: false
    // Пиктограмма вместо текста (путь к ресурсу, например "icons/x.png").
    property string iconSource: ""
    property real iconSize: 18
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

    // На сенсорном экране кнопка ведёт себя как обычный контрол Qt:
    // нажатие идёт на уровне элемента, поэтому прокрутка под кнопкой
    // (Flickable) может увести жест у кнопки — иначе эксклюзивный захват
    // при нажатии блокировал бы прокрутку меню и списков. Активация при
    // уводе пальца всё равно не происходит: свайп/прокрутка забирают
    // захват, а кнопка получает отмену. Подсветка по зажатию на таче
    // отключена (pressedLook ниже), липкого фокуса нет (focusPolicy).
    HoverHandler {
        id: pointerHover
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
    }

    contentItem: Item {
        implicitWidth: control.iconSource.length > 0 ? control.iconSize : label.implicitWidth
        implicitHeight: control.iconSource.length > 0 ? control.iconSize : label.implicitHeight

        Image {
            anchors.centerIn: parent
            visible: control.iconSource.length > 0
            source: control.iconSource
            width: control.iconSize
            height: control.iconSize
            sourceSize: Qt.size(control.iconSize * 2, control.iconSize * 2)
            fillMode: Image.PreserveAspectFit
        }

        Text {
            id: label
            visible: control.iconSource.length === 0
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
