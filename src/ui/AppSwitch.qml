import QtQuick
import QtQuick.Controls

Switch {
    id: control

    spacing: 10
    padding: 0
    // Зона касания не меньше 48×48 и полностью охватывает визуальный индикатор.
    implicitWidth: 48 + (control.text.length > 0 ? control.spacing + implicitContentWidth : 0)
    implicitHeight: 48
    font.pixelSize: 14
    hoverEnabled: true
    Accessible.name: text

    // Переключение выполняет только штатный обработчик Switch: AppTapHandler
    // вызывал click() поверх встроенного toggle() при отпускании пальца.
    indicator: Item {
        id: indicatorBox
        width: 48
        height: 48
        x: 0
        y: (control.height - height) / 2

        Rectangle {
            anchors.centerIn: parent
            width: 44
            height: 24
            radius: 12
            color: !control.enabled ? Theme.surfaceMuted
                : control.checked ? (control.down ? Theme.accentHover : Theme.accent)
                : (control.hovered && !Theme.isTouch ? Theme.surfaceMuted : Theme.surface)
            border.width: control.checked ? 0 : 1
            border.color: control.activeFocus ? Theme.accent : Theme.border

            Rectangle {
                x: control.checked ? parent.width - width - 3 : 3
                y: (parent.height - height) / 2
                width: 18
                height: 18
                radius: 9
                color: control.checked ? Theme.accentForeground : (control.enabled ? Theme.textMuted : Theme.textFaint)
                Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: -3
                radius: 15
                color: "transparent"
                border.width: 2
                border.color: Theme.accent
                visible: control.visualFocus
            }
        }
    }

    contentItem: Text {
        leftPadding: control.text.length > 0 ? indicatorBox.width + control.spacing : 0
        text: control.text
        color: control.enabled ? Theme.text : Theme.textFaint
        font.family: control.font.family
        font.pixelSize: control.font.pixelSize
        font.weight: control.font.weight
        font.italic: control.font.italic
        font.underline: control.font.underline
        font.strikeout: control.font.strikeout
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
