import QtQuick
import QtQuick.Controls

CheckBox {
    id: control

    spacing: 10
    padding: 0
    // Зона касания 48×48 по центру визуального квадрата (22×22).
    implicitWidth: 48 + (control.text.length > 0 ? control.spacing + implicitContentWidth : 0)
    implicitHeight: 48
    font.pixelSize: 14
    hoverEnabled: true
    Accessible.name: text

    // Переключение только штатным обработчиком CheckBox (см. AppSwitch).
    indicator: Item {
        id: indicatorBox
        width: 48
        height: 48
        x: 0
        y: (control.height - height) / 2

        Rectangle {
            anchors.centerIn: parent
            width: 22
            height: 22
            radius: 6
            color: !control.enabled ? Theme.surfaceMuted
                : control.checked ? (control.down ? Theme.accentHover : Theme.accent)
                : (control.hovered && !Theme.isTouch ? Theme.surfaceMuted : Theme.surface)
            border.width: control.activeFocus ? 2 : (control.checked ? 0 : 1)
            border.color: control.activeFocus ? Theme.accent : (control.hovered ? Theme.textMuted : Theme.border)

            AppCheckMark {
                anchors.centerIn: parent
                visible: control.checked
                width: 14
                height: 14
                color: control.enabled ? Theme.accentForeground : Theme.textFaint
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
        wrapMode: Text.Wrap
        elide: Text.ElideRight
    }
}
