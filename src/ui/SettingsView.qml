import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    signal deleteAllDataRequested()

    readonly property int pageMargin: width < 600 ? 16 : 24
    readonly property int cardMargin: width < 380 ? 12 : 16

    AppFlickable {
        anchors.fill: parent
        contentHeight: content.implicitHeight + 48
        clip: true
        ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }
        ColumnLayout {
            id: content
            x: root.pageMargin
            y: root.pageMargin
            width: Math.min(parent.width - root.pageMargin * 2, 720)
            spacing: 16
            Text {
                text: qsTr("Настройки")
                color: Theme.text
                font.pixelSize: 28
                font.bold: true
            }
            Text {
                text: qsTr("Сохраняются только на этом устройстве.")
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
                    anchors.margins: root.cardMargin
                    spacing: 12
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
                    RowLayout {
                        visible: Qt.platform.os !== "android"
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            Text { text: qsTr("Скрывать в трей при закрытии"); color: Theme.text }
                            Text {
                                text: qsTr("Окно будет скрываться вместо выхода. Для полного завершения выберите «Выход» в меню значка в трее.")
                                color: Theme.textMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                        AppSwitch {
                            objectName: "closeToTraySwitch"
                            checked: appRepository.closeToTray
                            onClicked: appRepository.closeToTray = checked
                        }
                    }
                    RowLayout {
                        visible: Qt.platform.os === "windows"
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            Text { text: qsTr("Запускать вместе с Windows"); color: Theme.text }
                            Text {
                                text: qsTr("Приложение будет автоматически запускаться после входа в систему.")
                                color: Theme.textMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                        AppSwitch {
                            objectName: "launchAtStartupSwitch"
                            checked: appRepository.launchAtStartup
                            onClicked: appRepository.launchAtStartup = checked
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
                    anchors.margins: root.cardMargin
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
                        text: qsTr("Акцентный цвет")
                        color: Theme.textMuted
                        font.pixelSize: 12
                        Layout.topMargin: 6
                    }
                    RowLayout {
                        id: accentRow
                        objectName: "accentSwatchRow"
                        Layout.fillWidth: true
                        spacing: width < 340 ? 2 : 6
                        property var swatches: []

                        Repeater {
                            model: appRepository.accentPresets
                            delegate: Button {
                                id: swatchButton
                                objectName: "accentSwatch"
                                required property var modelData
                                required property int index
                                readonly property bool isMonochrome: modelData.id === "monochrome"
                                readonly property color swatchColor: isMonochrome && !appRepository.effectiveDark ? "#000000" : modelData.color
                                readonly property string swatchName: isMonochrome
                                    ? (appRepository.effectiveDark ? qsTr("Белый") : qsTr("Чёрный")) : modelData.name
                                readonly property bool isSelected: appRepository.accentColor.toLowerCase() === swatchColor.toString().toLowerCase()

                                Layout.fillWidth: true
                                Layout.preferredWidth: 40
                                height: 40
                                padding: 0
                                hoverEnabled: true
                                Accessible.name: qsTr("Акцентный цвет: %1").arg(swatchName)
                                Accessible.role: Accessible.RadioButton
                                Accessible.checked: isSelected
                                ToolTip.text: swatchName
                                ToolTip.visible: hovered

                                onClicked: appRepository.accentColor = swatchColor
                                Component.onCompleted: accentRow.swatches.push(swatchButton)

                                Keys.onLeftPressed: function(event) {
                                    const count = accentRow.swatches.length
                                    if (count > 0) accentRow.swatches[(index - 1 + count) % count].forceActiveFocus()
                                    event.accepted = true
                                }
                                Keys.onRightPressed: function(event) {
                                    const count = accentRow.swatches.length
                                    if (count > 0) accentRow.swatches[(index + 1) % count].forceActiveFocus()
                                    event.accepted = true
                                }

                                contentItem: Item {
                                    Rectangle {
                                        anchors.centerIn: parent
                                        readonly property real diameter: Math.max(0, Math.min(32, swatchButton.width - 4))
                                        width: diameter
                                        height: diameter
                                        radius: diameter / 2
                                        color: swatchButton.swatchColor
                                        AppCheckMark {
                                            objectName: "swatchCheckMark"
                                            anchors.centerIn: parent
                                            visible: swatchButton.isSelected
                                            width: 16
                                            height: 16
                                            color: Theme.onColor(swatchButton.swatchColor)
                                        }
                                    }
                                }

                                background: Rectangle {
                                    anchors.centerIn: parent
                                    readonly property real diameter: Math.max(0, Math.min(40, swatchButton.width, swatchButton.height))
                                    width: diameter
                                    height: diameter
                                    radius: diameter / 2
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
                text: qsTr("Данные")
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
                    anchors.margins: root.cardMargin
                    Text { text: "ThatDoIt " + appRepository.applicationVersion; color: Theme.text }
                    Text { text: qsTr("Хранилище: %1").arg(appRepository.storageDescription); color: Theme.textMuted; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    Text { text: qsTr("Синхронизация: %1").arg(appRepository.syncStatus); color: Theme.textMuted; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    Text {
                        visible: Qt.platform.os === "android"
                        text: qsTr("На Android синхронизация работает только при активном приложении.")
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }
            Text {
                text: qsTr("Удаление затрагивает только это устройство. Записи на других устройствах останутся без изменений.")
                color: Theme.textMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            AppButton {
                objectName: "deleteAllDataButton"
                text: qsTr("Удалить все данные")
                variant: "danger"
                Layout.fillWidth: true
                onClicked: root.deleteAllDataRequested()
            }
        }
    }
}
