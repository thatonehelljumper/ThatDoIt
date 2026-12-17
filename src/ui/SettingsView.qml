import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    AppFlickable {
        anchors.fill: parent
        contentHeight: content.implicitHeight + 48
        clip: true
        ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }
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
                        AppSwitch {
                            checked: appRepository.showCompleted
                            onClicked: appRepository.showCompleted = checked
                        }
                    }
                }
            }
            Text {
                text: qsTr("Оформление")
                color: Theme.text
                font.pixelSize: 19
                font.bold: true
                Layout.topMargin: 8
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: appearanceFields.implicitHeight + 32
                radius: Theme.radiusLarge
                color: Theme.surface
                border.color: Theme.border
                ColumnLayout {
                    id: appearanceFields
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 10

                    Text { text: qsTr("Тема"); color: Theme.textMuted; font.pixelSize: 12 }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        AppButton {
                            text: qsTr("Системная")
                            selected: appRepository.themeMode === "system"
                            Accessible.name: qsTr("Тема: Системная")
                            Layout.fillWidth: true
                            onClicked: appRepository.themeMode = "system"
                        }
                        AppButton {
                            text: qsTr("Светлая")
                            selected: appRepository.themeMode === "light"
                            Accessible.name: qsTr("Тема: Светлая")
                            Layout.fillWidth: true
                            onClicked: appRepository.themeMode = "light"
                        }
                        AppButton {
                            text: qsTr("Тёмная")
                            selected: appRepository.themeMode === "dark"
                            Accessible.name: qsTr("Тема: Тёмная")
                            Layout.fillWidth: true
                            onClicked: appRepository.themeMode = "dark"
                        }
                    }
                    Text {
                        visible: appRepository.themeMode === "system"
                        text: appRepository.effectiveDark
                            ? qsTr("Сейчас в системе выбрана тёмная тема. Изменение системной темы применяется автоматически.")
                            : qsTr("Сейчас в системе выбрана светлая тема. Изменение системной темы применяется автоматически.")
                        color: Theme.textMuted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }

                    Text {
                        text: qsTr("Акцентный цвет")
                        color: Theme.textMuted
                        font.pixelSize: 12
                        Layout.topMargin: 6
                    }
                    Flow {
                        id: accentFlow
                        Layout.fillWidth: true
                        spacing: 6
                        property var swatches: []

                        Repeater {
                            model: appRepository.accentPresets
                            delegate: Button {
                                id: swatchButton
                                required property var modelData
                                required property int index
                                readonly property bool isSelected: appRepository.accentColor.toLowerCase() === modelData.color.toLowerCase()
                                readonly property color swatchColor: modelData.color
                                readonly property color swatchForeground: (0.299 * swatchColor.r + 0.587 * swatchColor.g + 0.114 * swatchColor.b) > 0.45 ? "#171a21" : "#ffffff"

                                width: 40
                                height: 40
                                padding: 0
                                hoverEnabled: true
                                Accessible.name: qsTr("Акцентный цвет: %1").arg(modelData.name)
                                Accessible.role: Accessible.RadioButton
                                Accessible.checked: isSelected
                                ToolTip.text: modelData.name
                                ToolTip.visible: hovered

                                onClicked: appRepository.accentColor = modelData.color
                                Component.onCompleted: accentFlow.swatches.push(swatchButton)

                                Keys.onLeftPressed: function(event) {
                                    const count = accentFlow.swatches.length
                                    if (count > 0) accentFlow.swatches[(index - 1 + count) % count].forceActiveFocus()
                                    event.accepted = true
                                }
                                Keys.onRightPressed: function(event) {
                                    const count = accentFlow.swatches.length
                                    if (count > 0) accentFlow.swatches[(index + 1) % count].forceActiveFocus()
                                    event.accepted = true
                                }

                                contentItem: Item {
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 32
                                        height: 32
                                        radius: 16
                                        color: swatchButton.swatchColor
                                        Text {
                                            anchors.centerIn: parent
                                            text: "✓"
                                            visible: swatchButton.isSelected
                                            color: swatchButton.swatchForeground
                                            font.pixelSize: 16
                                            font.bold: true
                                        }
                                    }
                                }

                                background: Rectangle {
                                    anchors.fill: parent
                                    radius: width / 2
                                    color: swatchButton.hovered && !swatchButton.isSelected ? Theme.surfaceMuted : "transparent"
                                    border.width: swatchButton.activeFocus || swatchButton.isSelected ? 2 : 0
                                    border.color: swatchButton.activeFocus ? Theme.accent : Theme.text
                                }
                            }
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
