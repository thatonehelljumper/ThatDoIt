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

    background: Rectangle {
        radius: Theme.radiusSmall
        color: control.enabled ? Theme.surface : Theme.surfaceMuted
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.accent : (control.hovered ? Theme.textMuted : Theme.border)
    }
}
