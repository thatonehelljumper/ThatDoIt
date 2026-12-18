import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Единый диалог приложения: фон Theme.surface, скругление Theme.radiusLarge,
// затемнение фона, адаптивная ширина. Кнопки задаёт вызывающий код через
// AppButton с подписями qsTr() — стандартные Dialog.OK/Cancel/Close не
// используются (на Android у них нет русского перевода).
Dialog {
    id: control

    parent: Overlay.overlay
    anchors.centerIn: parent

    modal: true
    dim: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property int preferredWidth: 400

    onOpenedChanged: {
        if (opened)
            DialogStack.register(control)
        else
            DialogStack.unregister(control)
    }
    Component.onDestruction: DialogStack.unregister(control)

    padding: 20
    width: Math.min(preferredWidth, parent ? parent.width - 32 : preferredWidth)

    header: Item {
        implicitHeight: control.title !== "" ? titleText.implicitHeight + 2 : 0

        Text {
            id: titleText
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: control.leftPadding
            anchors.rightMargin: control.rightPadding
            anchors.bottom: parent.bottom
            visible: control.title !== ""
            text: control.title
            color: Theme.text
            font.pixelSize: 18
            font.bold: true
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: 2
        }
    }

    background: Rectangle {
        color: Theme.surface
        radius: Theme.radiusLarge
        border.color: Theme.border
        border.width: 1
    }
}
