import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property var item
    property var childItems: []
    signal completionRequested(string entryId, bool completed)
    signal textEdited(string entryId, string text)
    signal taskRequested(string entryId)
    signal childRequested(string parentId, string text)
    signal deleteRequested(string entryId)
    signal moveRequested(string entryId, int direction)

    radius: Theme.radius
    color: item && item.completed ? Theme.surfaceMuted : Theme.surface
    border.color: Theme.border
    implicitHeight: mainColumn.implicitHeight + 16
    clip: true

    Column {
        id: mainColumn
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        spacing: 4

        RowLayout {
            width: parent.width
            spacing: 8

            AppCheckBox {
                checked: root.item.completed
                padding: 2
                Accessible.name: root.item.completed ? qsTr("Вернуть запись") : qsTr("Выполнить запись")
                onClicked: root.completionRequested(root.item.id, checked)
            }

            AppField {
                                visible: root.item.kind === "point"
                text: root.item.text
                font.strikeout: root.item.completed
                Layout.fillWidth: true
                background.visible: activeFocus || hovered
                onEditingFinished: {
                    if (text.trim() !== root.item.text)
                        root.textEdited(root.item.id, text)
                }
            }

            AppButton {
                visible: root.item.kind === "task"
                text: root.item.text
                variant: "ghost"
                alignLeft: true
                font.strikeout: root.item.completed
                Layout.fillWidth: true
                onClicked: root.taskRequested(root.item.id)
            }

            Label {
                visible: root.item.kind === "task" && root.item.time !== null && root.item.time !== undefined
                text: visible ? root.item.time : ""
                color: Theme.accent
                font.pixelSize: 12
                font.bold: true
                background: Rectangle { color: Theme.accentSoft; radius: 6 }
                leftPadding: 7
                rightPadding: 7
                topPadding: 4
                bottomPadding: 4
            }

            Label {
                visible: root.childItems.length > 0
                text: {
                    var complete = 0
                    for (var i = 0; i < root.childItems.length; ++i)
                        if (root.childItems[i].completed) ++complete
                    return complete + "/" + root.childItems.length
                }
                color: Theme.textMuted
                font.pixelSize: 12
            }

            AppButton {
                text: "↑"
                variant: "ghost"
                implicitWidth: 30
                implicitHeight: 32
                Accessible.name: qsTr("Переместить выше")
                ToolTip.text: Accessible.name
                ToolTip.visible: pointerHovered
                onClicked: root.moveRequested(root.item.id, -1)
            }
            AppButton {
                text: "↓"
                variant: "ghost"
                implicitWidth: 30
                implicitHeight: 32
                Accessible.name: qsTr("Переместить ниже")
                ToolTip.text: Accessible.name
                ToolTip.visible: pointerHovered
                onClicked: root.moveRequested(root.item.id, 1)
            }
        }

        Repeater {
            model: root.childItems
            delegate: RowLayout {
                required property var modelData
                width: mainColumn.width
                spacing: 8

                Item { width: 26; Layout.fillHeight: true }
                AppCheckBox {
                    checked: modelData.completed
                    padding: 2
                    Accessible.name: modelData.text
                    onClicked: root.completionRequested(modelData.id, checked)
                }
                AppField {
                    text: modelData.text
                    font.strikeout: modelData.completed
                    Layout.fillWidth: true
                    background.visible: activeFocus || hovered
                    onEditingFinished: {
                        if (text.trim() !== modelData.text)
                            root.textEdited(modelData.id, text)
                    }
                }
            }
        }

        AttachmentList {
            width: parent.width - 34
            x: 34
            entryId: root.item.id
            compact: true
        }

        RowLayout {
            Layout.leftMargin: 34
            visible: !root.item.completed
            AppButton {
                text: root.item.kind === "task" ? qsTr("+ Подзадача") : qsTr("+ Подпункт")
                variant: "ghost"
                implicitHeight: 30
                font.pixelSize: 12
                onClicked: root.childRequested(root.item.id,
                    root.item.kind === "task" ? qsTr("Новая подзадача") : qsTr("Новый подпункт"))
            }
            Item { Layout.fillWidth: true }
            AppButton {
                text: qsTr("Удалить")
                variant: "ghost"
                implicitHeight: 30
                font.pixelSize: 12
                onClicked: root.deleteRequested(root.item.id)
            }
        }
    }
}
