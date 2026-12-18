import QtQuick
import QtQuick.Controls

CheckBox {
    id: control

    spacing: 8
    padding: 2
    // Зона касания не меньше 44×44 (удобно попадать пальцем),
    // визуальный квадрат остаётся компактным (20×20, по центру высоты).
    implicitHeight: 44
    implicitWidth: control.text.length > 0 ? implicitContentWidth + leftPadding + rightPadding : 44
    font.pixelSize: 14
    hoverEnabled: true
    Accessible.name: text

    // Активация только чистым тапом: зажатие с уводом пальца
    // (свайп/прокрутка) не переключает чекбокс и не оставляет
    // подсветки по зажатию.
    AppTapHandler {
        enabled: Theme.isTouch && control.enabled
        gesturePolicy: TapHandler.DragWithinBounds
        onTapped: {
            if (slopExceeded) return
            control.click()
        }
    }

    indicator: Rectangle {
        x: control.text.length > 0 ? control.leftPadding : (control.width - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        width: 20
        height: 20
        radius: 6
        color: !control.enabled ? Theme.surfaceMuted
            : control.checked ? (control.down ? Theme.accentHover : Theme.accent)
            : (control.hovered ? Theme.surfaceMuted : Theme.surface)
        border.width: control.activeFocus ? 2 : (control.checked ? 0 : 1)
        border.color: control.activeFocus ? Theme.accent : (control.hovered ? Theme.textMuted : Theme.border)

        Text {
            anchors.centerIn: parent
            text: "✓"
            visible: control.checked
            color: Theme.accentForeground
            font.pixelSize: 14
            font.bold: true
        }
    }

    contentItem: Text {
        leftPadding: control.text.length > 0 ? control.indicator.width + control.spacing : 0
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
