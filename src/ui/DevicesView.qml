import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 16
        Text {
            text: qsTr("Устройства")
            color: Theme.text
            font.pixelSize: 28
            font.bold: true
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: notice.implicitHeight + 24
            radius: Theme.radius
            color: Theme.accentSoft
            Text {
                id: notice
                anchors.fill: parent
                anchors.margins: 12
                text: qsTr("Показано только это локальное устройство. Сопряжение, состояние передачи и синхронизация ожидают следующего этапа; сетевая активность сейчас не выполняется.")
                color: Theme.accent
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
            }
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: list.implicitHeight
            clip: true
            Column {
                id: list
                width: parent.width
                spacing: 12
                Repeater {
                    model: appRepository.devices
                    delegate: Rectangle {
                        required property var modelData
                        width: list.width
                        implicitHeight: card.implicitHeight + 28
                        radius: Theme.radius
                        color: Theme.surface
                        border.color: modelData.revoked ? Theme.danger : Theme.border
                        ColumnLayout {
                            id: card
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 10
                            RowLayout {
                                Layout.fillWidth: true
                                AppField {
                                    text: modelData.name
                                    enabled: modelData.current && !modelData.revoked
                                    Layout.fillWidth: true
                                    onEditingFinished: appRepository.renameDevice(modelData.id, text)
                                }
                                AppButton {
                                    text: modelData.revoked ? qsTr("Доступ отозван") : qsTr("Отозвать")
                                    variant: "ghost"
                                    visible: !modelData.current
                                    enabled: false
                                    onClicked: appRepository.revokeDevice(modelData.id)
                                }
                            }
                            Text {
                                text: modelData.platform + (modelData.current ? qsTr(" · текущее устройство") : "")
                                color: Theme.textMuted
                                font.pixelSize: 12
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.current ? qsTr("● Локальное устройство · сеть не подключена")
                                        : qsTr("Ожидает следующего этапа")
                                    color: Theme.textMuted
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                                Text {
                                    text: qsTr("Состояние передачи пока недоступно")
                                    color: Theme.textMuted
                                    font.pixelSize: 12
                                }
                            }
                            Text {
                                text: qsTr("Последняя синхронизация: %1").arg(modelData.lastSync)
                                color: Theme.textMuted
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }
        }
    }
}
