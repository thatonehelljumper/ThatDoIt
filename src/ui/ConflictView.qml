import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property string conflictId: ""
    property bool resolving: false
    property var conflictData: {
        appRepository.revision
        appRepository.conflicts
        return conflictId ? appRepository.conflict(conflictId) : ({})
    }

    signal resolved()
    signal backRequested()

    onConflictDataChanged: {
        if (!resolving && conflictData.resolved === true)
            resolved()
    }

    AppFlickable {
        anchors.fill: parent
        contentHeight: content.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: content
            x: root.width < 640 ? 16 : 24
            y: root.width < 640 ? 16 : 24
            width: parent.width - x * 2
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                AppButton {
                    text: qsTr("‹ Назад")
                    variant: "ghost"
                    onClicked: root.backRequested()
                }
                Item { Layout.fillWidth: true }
            }
            Text {
                text: qsTr("Конфликт синхронизации")
                color: Theme.text
                font.pixelSize: 28
                font.bold: true
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Text {
                visible: conflictData.id !== undefined
                text: qsTr("Устройства изменили одно поле независимо. Выберите версию: приложение создаст операцию conflict.resolve и передаст её другим устройствам.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Rectangle {
                visible: conflictData.id !== undefined
                Layout.fillWidth: true
                implicitHeight: details.implicitHeight + 24
                radius: Theme.radius
                color: Theme.surfaceMuted
                border.color: Theme.border
                ColumnLayout {
                    id: details
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 4
                    Text {
                        text: conflictData.entryTitle || ""
                        color: Theme.text
                        font.pixelSize: 17
                        font.bold: true
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    Text {
                        text: qsTr("%1 · %2").arg(conflictData.spaceName || "").arg(conflictData.fieldLabel || "")
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }

            Repeater {
                model: conflictData.versions || []
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    implicitHeight: versionLayout.implicitHeight + 32
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.accent
                    ColumnLayout {
                        id: versionLayout
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 12
                        Text {
                            text: qsTr("Версия %1").arg(index + 1)
                            color: Theme.accentText
                            font.pixelSize: 13
                            font.bold: true
                        }
                        Text {
                            text: modelData.valueText
                            color: Theme.text
                            font.pixelSize: 21
                            wrapMode: Text.WrapAnywhere
                            Layout.fillWidth: true
                        }
                        Text {
                            text: qsTr("Устройство: %1").arg(modelData.deviceName)
                            color: Theme.textMuted
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Text {
                            text: qsTr("Время изменения: %1").arg(modelData.createdAt)
                            color: Theme.textMuted
                            font.pixelSize: 12
                        }
                        AppButton {
                            text: qsTr("Выбрать эту версию")
                            enabled: !root.resolving
                            Layout.fillWidth: true
                            onClicked: {
                                root.resolving = true
                                if (appRepository.resolveConflict(root.conflictId, modelData.operationId))
                                    root.resolved()
                                root.resolving = false
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                visible: conflictData.id === undefined
                Layout.fillWidth: true
                spacing: 10
                Text {
                    text: qsTr("Конфликт уже разрешён")
                    color: Theme.success
                    font.pixelSize: 20
                    font.bold: true
                }
                AppButton {
                    text: qsTr("Вернуться")
                    onClicked: root.backRequested()
                }
            }
        }
    }
}
