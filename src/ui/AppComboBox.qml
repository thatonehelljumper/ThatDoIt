import QtQuick
import QtQuick.Window
import QtQuick.Controls

ComboBox {
    id: control

    implicitHeight: 42
    leftPadding: 12
    rightPadding: 36
    topPadding: 8
    bottomPadding: 8
    hoverEnabled: true

    // На сенсорном экране список открывается только чистым тапом:
    // зажатие с уводом пальца (прокрутка экрана) не открывает выпадающий
    // список и не оставляет подсветку.
    AppTapHandler {
        enabled: Theme.isTouch && control.enabled
        gesturePolicy: TapHandler.DragWithinBounds
        onTapped: {
            if (slopExceeded) return
            if (control.popup.visible) control.popup.close()
            else control.popup.open()
        }
    }

    delegate: ItemDelegate {
        // required-свойства: без объявления modelData DelegateModel не
        // подставляет элемент массива в делегат, и текст пунктов остаётся пустым.
        required property var model
        required property var modelData
        required property int index
        width: ListView.view.width
        height: 38
        padding: 10
        text: control.textRole ? model[control.textRole] : modelData
        highlighted: control.highlightedIndex === index
        hoverEnabled: control.hoverEnabled
        Accessible.name: text

        contentItem: Text {
            text: parent.text
            color: parent.enabled ? Theme.text : Theme.textFaint
            font.family: control.font.family
            font.pixelSize: control.font.pixelSize
            font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: Theme.radiusSmall - 2
            color: parent.highlighted ? Theme.accentSoft : (parent.hovered ? Theme.surfaceMuted : "transparent")
        }
    }

    indicator: Text {
        x: control.width - width - 12
        y: (control.height - height) / 2
        text: "▾"
        color: control.enabled ? Theme.textMuted : Theme.textFaint
        font.pixelSize: 12
    }

    contentItem: Text {
        text: control.displayText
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

    background: Rectangle {
        radius: Theme.radiusSmall
        color: control.enabled ? Theme.surface : Theme.surfaceMuted
        border.width: control.activeFocus || control.visualFocus ? 2 : 1
        border.color: control.activeFocus || control.visualFocus ? Theme.accent : Theme.border
    }

    popup: Popup {
        y: control.height + 4
        width: control.width
        height: Math.min(contentItem.implicitHeight + 8, control.Window.height - topMargin - bottomMargin)
        topMargin: 8
        bottomMargin: 8
        padding: 4
        focus: true

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightRangeMode: ListView.ApplyRange
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }
        }

        background: Rectangle {
            radius: Theme.radiusSmall
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
        }
    }
}
