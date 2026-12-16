import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            Text {
                text: qsTr("Уведомления")
                color: Theme.text
                font.pixelSize: 28
                font.bold: true
                Layout.fillWidth: true
            }
            AppButton {
                text: qsTr("Прочитать все")
                enabled: appRepository.unreadNotifications > 0
                onClicked: appRepository.markAllNotificationsRead()
            }
        }
        Text {
            text: qsTr("Сетевые уведомления о конфликтах, сопряжении и ошибках ожидают следующего этапа. Напоминания и push не входят в этот этап.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: list.implicitHeight
            clip: true
            Column {
                id: list
                width: parent.width
                spacing: 10
                Text {
                    visible: appRepository.notifications.length === 0
                    text: qsTr("Уведомлений нет")
                    color: Theme.textMuted
                }
                Repeater {
                    model: appRepository.notifications
                    delegate: Rectangle {
                        required property var modelData
                        width: list.width
                        implicitHeight: card.implicitHeight + 24
                        radius: Theme.radius
                        color: modelData.read ? Theme.surfaceMuted : Theme.surface
                        border.color: modelData.read ? Theme.border : Theme.accent
                        ColumnLayout {
                            id: card
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.title
                                    color: Theme.text
                                    font.pixelSize: 16
                                    font.bold: !modelData.read
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                                AppButton {
                                    text: modelData.read ? qsTr("Прочитано") : qsTr("Отметить прочитанным")
                                    variant: "ghost"
                                    enabled: !modelData.read
                                    onClicked: appRepository.markNotificationRead(modelData.id)
                                }
                            }
                            Text {
                                text: modelData.text
                                color: Theme.textMuted
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                    }
                }
            }
        }
    }
}
