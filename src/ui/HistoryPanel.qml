import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property string spaceId: ""
    property string selectedDate: ""
    property bool closeVisible: false
    property var historyModel: {
        appRepository.revision
        return spaceId ? appRepository.history(spaceId, 40) : []
    }
    signal dateRequested(string dateIso)
    signal closeRequested()

    color: Theme.surface
    border.color: Theme.border

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: qsTr("История")
                color: Theme.text
                font.pixelSize: 20
                font.bold: true
                Layout.fillWidth: true
            }
            AppButton {
                visible: root.closeVisible
                iconSource: "icons/x.png"
                variant: "ghost"
                implicitWidth: 36
                Accessible.name: qsTr("Закрыть историю")
                onClicked: root.closeRequested()
            }
        }
        Text {
            text: qsTr("Завершённые задачи остаются в счётчике дня.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            font.pixelSize: 12
            Layout.fillWidth: true
        }

        AppFlickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: historyColumn.implicitHeight
            clip: true
            ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }

            ColumnLayout {
                id: historyColumn
                width: parent.width
                spacing: 8

                Text {
                    visible: root.historyModel.length === 0
                    text: qsTr("Дней с задачами пока нет.\nСоздайте задачу на любую дату через Планировщик.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.topMargin: 24
                }

                Repeater {
                    model: root.historyModel
                    delegate: AppButton {
                        required property var modelData
                        Layout.fillWidth: true
                        variant: "ghost"
                        selected: modelData.date === root.selectedDate
                        implicitHeight: 66
                        onClicked: root.dateRequested(modelData.date)
                        contentItem: Column {
                            spacing: 3
                            Text {
                                text: appRepository.formatDateLong(modelData.date)
                                color: Theme.text
                                font.pixelSize: 14
                                font.bold: true
                            }
                            Text {
                                text: qsTr("✓ %1 из %2").arg(modelData.completed).arg(modelData.total)
                                color: modelData.completed === modelData.total ? Theme.success : Theme.textMuted
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }
        }
    }
}
