import QtQuick
import QtQuick.Controls

Switch {
    id: control

    spacing: 8
    padding: 4
    // Зона касания по высоте не меньше 44 px.
    implicitHeight: 44
    font.pixelSize: 14
    hoverEnabled: true
    Accessible.name: text

    // Активация только чистым тапом (см. AppCheckBox).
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
        width: 44
        height: 24
        radius: 12
        color: !control.enabled ? Theme.surfaceMuted
            : control.checked ? (control.down ? Theme.accentHover : Theme.accent)
            : (control.hovered ? Theme.surfaceMuted : Theme.surface)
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
        elide: Text.ElideRight
    }
}
