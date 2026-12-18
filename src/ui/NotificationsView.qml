import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    signal conflictRequested(string conflictId)
    signal devicesRequested()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.width < 640 ? 16 : 24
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
            text: qsTr("Здесь появляются конфликты, запросы на сопряжение и ошибки синхронизации. Успешные сеансы не создают уведомлений.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        AppFlickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: list.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }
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
                        border.color: modelData.read ? Theme.border : modelData.kind === "error" ? Theme.danger : Theme.accent
                        ColumnLayout {
                            id: card
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 7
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
                                    text: modelData.read ? qsTr("Прочитано") : qsTr("Прочитать")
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
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.createdAt
                                    color: Theme.textFaint
                                    font.pixelSize: 11
                                    Layout.fillWidth: true
                                }
                                AppButton {
                                    visible: modelData.kind === "conflict"
                                    text: qsTr("Выбрать версию")
                                    onClicked: {
                                        appRepository.markNotificationRead(modelData.id)
                                        root.conflictRequested(modelData.targetId)
                                    }
                                }
                                AppButton {
                                    visible: modelData.kind === "pairing" || modelData.kind === "revoked"
                                    text: qsTr("Открыть устройства")
                                    variant: "ghost"
                                    onClicked: root.devicesRequested()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
