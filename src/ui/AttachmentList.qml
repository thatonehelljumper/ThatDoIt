import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property string entryId: ""
    property bool compact: false
    property var attachmentModel: {
        appRepository.revision
        return entryId ? appRepository.attachments(entryId) : []
    }

    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        spacing: 8

        RowLayout {
            width: parent.width
            Text {
                text: qsTr("Изображения")
                color: Theme.text
                font.pixelSize: root.compact ? 13 : 17
                font.bold: !root.compact
                Layout.fillWidth: true
            }
            AppButton {
                text: root.compact ? qsTr("+ Фото") : qsTr("+ Изображение")
                variant: "ghost"
                implicitHeight: root.compact ? 30 : 36
                font.pixelSize: root.compact ? 12 : 13
                enabled: root.entryId !== ""
                onClicked: appRepository.pickImageAttachment(root.entryId)
            }
        }

        Text {
            visible: root.attachmentModel.length === 0 && !root.compact
            text: qsTr("Изображений пока нет.")
            color: Theme.textMuted
            font.pixelSize: 12
            width: parent.width
        }

        Flow {
            width: parent.width
            spacing: 10
            visible: root.attachmentModel.length > 0

            Repeater {
                model: root.attachmentModel
                delegate: Rectangle {
                    required property var modelData
                    width: root.compact ? 112 : 170
                    height: imageBox.height + nameText.implicitHeight + removeButton.implicitHeight + 16
                    radius: Theme.radiusSmall
                    color: Theme.surfaceMuted
                    border.color: modelData.available ? Theme.border : appRepository.synchronizing ? Theme.accent : Theme.danger

                    Column {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 6
                        spacing: 5

                        Rectangle {
                            id: imageBox
                            width: parent.width
                            height: root.compact ? 72 : 110
                            radius: Theme.radiusSmall
                            color: Theme.window
                            clip: true

                            Image {
                                anchors.fill: parent
                                visible: modelData.available
                                source: modelData.available ? modelData.url : ""
                                asynchronous: true
                                fillMode: Image.PreserveAspectCrop
                            }
                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 10
                                visible: !modelData.available
                                text: appRepository.synchronizing ? qsTr("Ожидание загрузки…") : qsTr("Файл отсутствует")
                                color: appRepository.synchronizing ? Theme.accentText : Theme.dangerText
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: modelData.available
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    previewDialog.sourceUrl = modelData.url
                                    previewDialog.titleText = modelData.displayName
                                    previewDialog.open()
                                }
                            }
                        }
                        Text {
                            id: nameText
                            width: parent.width
                            text: modelData.displayName
                            color: Theme.textMuted
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                        AppButton {
                            id: removeButton
                            width: parent.width
                            implicitHeight: 28
                            text: qsTr("Удалить ссылку")
                            variant: "ghost"
                            font.pixelSize: 11
                            onClicked: appRepository.removeAttachment(root.entryId, modelData.sha256)
                        }
                    }
                }
            }
        }

        Text {
            visible: !root.compact && root.attachmentModel.length > 0
            text: qsTr("Нажмите на изображение для просмотра. Если файла нет на устройстве, задача остаётся доступной. Синхронизируйтесь с устройством, где есть изображение, или выберите исходный файл повторно через «+ Изображение».")
            color: Theme.textMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
            width: parent.width
        }
    }

    AppDialog {
        id: previewDialog
        property string sourceUrl: ""
        property string titleText: ""
        title: titleText
        preferredWidth: 900
        height: Math.min(700, parent ? parent.height - 32 : 700)
        contentItem: ColumnLayout {
            spacing: 12
            Image {
                source: previewDialog.sourceUrl
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                AppButton {
                    text: qsTr("Закрыть")
                    onClicked: previewDialog.close()
                }
            }
        }
    }
}
