import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    Flickable {
        anchors.fill: parent
        contentHeight: content.implicitHeight + 48
        clip: true
        ColumnLayout {
            id: content
            x: 24
            y: 24
            width: Math.min(parent.width - 48, 720)
            spacing: 16
            Text {
                text: qsTr("Настройки")
                color: Theme.text
                font.pixelSize: 28
                font.bold: true
            }
            Text {
                text: qsTr("Названия и показ выполненных сохраняются на этом устройстве и восстанавливаются после перезапуска.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: fields.implicitHeight + 32
                radius: Theme.radiusLarge
                color: Theme.surface
                border.color: Theme.border
                ColumnLayout {
                    id: fields
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12
                    Text { text: qsTr("Название профиля"); color: Theme.textMuted; font.pixelSize: 12 }
                    AppField {
                        text: appRepository.profileName
                        Layout.fillWidth: true
                        onEditingFinished: appRepository.profileName = text
                    }
                    Text { text: qsTr("Текущее устройство"); color: Theme.textMuted; font.pixelSize: 12 }
                    AppField {
                        text: appRepository.deviceName
                        Layout.fillWidth: true
                        onEditingFinished: appRepository.deviceName = text
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            Text { text: qsTr("Показывать выполненные"); color: Theme.text }
                            Text {
                                text: qsTr("Применяется к спискам всех пространств.")
                                color: Theme.textMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                        Switch {
                            checked: appRepository.showCompleted
                            onClicked: appRepository.showCompleted = checked
                        }
                    }
                }
            }
            Text {
                text: qsTr("О приложении")
                color: Theme.text
                font.pixelSize: 19
                font.bold: true
                Layout.topMargin: 8
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: about.implicitHeight + 32
                radius: Theme.radius
                color: Theme.surfaceMuted
                border.color: Theme.border
                ColumnLayout {
                    id: about
                    anchors.fill: parent
                    anchors.margins: 16
                    Text { text: "ThatDoIt " + appRepository.applicationVersion; color: Theme.text }
                    Text { text: qsTr("Хранилище: %1").arg(appRepository.storageDescription); color: Theme.textMuted; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    Text { text: qsTr("Синхронизация: %1").arg(appRepository.syncStatus); color: Theme.textMuted; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    Text {
                        visible: Qt.platform.os === "android"
                        text: qsTr("На Android синхронизация запускается при открытии, возвращении в приложение и во время активной работы. Постоянная фоновая синхронизация не используется.")
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }
        }
    }
}
