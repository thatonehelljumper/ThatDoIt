import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property var results: {
        appRepository.revision
        return appRepository.search(searchField.text)
    }
    signal entryRequested(var entryData)

    function activate() {
        searchField.forceActiveFocus()
    }

    function deactivate() {
        searchField.focus = false
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 16
        Text {
            text: qsTr("Поиск")
            color: Theme.text
            font.pixelSize: 28
            font.bold: true
        }
        AppField {
            id: searchField
            Layout.fillWidth: true
            placeholderText: qsTr("Название или описание записи")
            onAccepted: forceActiveFocus()
        }
        Text {
            text: searchField.text.trim() === "" ? qsTr("Искать можно по ежедневнику и всем категориям.")
                : qsTr("Найдено: %1").arg(root.results.length)
            color: Theme.textMuted
        }
        AppFlickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: resultColumn.implicitHeight
            clip: true
            ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }
            Column {
                id: resultColumn
                width: parent.width
                spacing: 10
                Text {
                    visible: searchField.text.trim() !== "" && root.results.length === 0
                    text: qsTr("Ничего не найдено. Попробуйте другой запрос.")
                    color: Theme.textMuted
                    width: parent.width
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: root.results
                    delegate: Rectangle {
                        required property var modelData
                        width: resultColumn.width
                        implicitHeight: resultRow.implicitHeight + 20
                        radius: Theme.radius
                        color: Theme.surface
                        border.color: Theme.border
                        RowLayout {
                            id: resultRow
                            anchors.fill: parent
                            anchors.margins: 10
                            ColumnLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.text
                                    color: Theme.text
                                    font.pixelSize: 15
                                    font.bold: modelData.kind === "task"
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                                Text {
                                    text: appRepository.spaceName(modelData.spaceId) + " · " +
                                        Qt.formatDate(new Date(modelData.date + "T12:00:00"), "d MMMM yyyy")
                                    color: Theme.textMuted
                                    font.pixelSize: 12
                                }
                                Text {
                                    visible: !!modelData.description
                                    text: modelData.description || ""
                                    color: Theme.textMuted
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                            }
                            AppButton {
                                text: qsTr("Открыть")
                                onClicked: root.entryRequested(modelData)
                            }
                        }
                    }
                }
            }
        }
    }
}
