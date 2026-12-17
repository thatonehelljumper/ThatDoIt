import QtQuick
import QtQuick.Controls

Button {
    id: control

    property string variant: "secondary"
    property bool selected: false
    property bool alignLeft: false

    leftPadding: 14
    rightPadding: 14
    topPadding: 9
    bottomPadding: 9
    implicitHeight: 40
    hoverEnabled: true
    font.pixelSize: 14
    Accessible.name: text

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
        color: {
            if (!control.enabled)
                return Theme.surfaceMuted
            if (control.variant === "primary")
                return control.down || control.hovered ? Theme.accentHover : Theme.accent
            if (control.variant === "danger")
                return control.down || control.hovered
                    ? (Theme.dark ? Qt.lighter(Theme.danger, 1.15) : Qt.darker(Theme.danger, 1.12))
                    : Theme.danger
            if (control.variant === "ghost")
                return control.selected ? Theme.accentSoft : (control.hovered ? Theme.surfaceMuted : "transparent")
            if (control.selected)
                return Theme.accentSoft
            return control.hovered ? Theme.surfaceMuted : Theme.surface
        }
        border.width: control.activeFocus ? 2 : (control.variant === "secondary" ? 1 : 0)
        border.color: control.activeFocus ? Theme.accent : Theme.border
    }
}
