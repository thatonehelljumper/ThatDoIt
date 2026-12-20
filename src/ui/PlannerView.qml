import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    readonly property int pageMargin: width < 600 ? 16 : 24
    readonly property int cardMargin: width < 380 ? 12 : 16

    property string selectedDate: Qt.formatDate(new Date(), "yyyy-MM-dd")
    property string status: ""
    property var spacesModel: {
        appRepository.revision
        return appRepository.spaces()
    }
    property var previewModel: {
        appRepository.revision
        var all = appRepository.entriesForDay(
            spaceCombo.currentIndex >= 0 ? spacesModel[spaceCombo.currentIndex].id : appRepository.diarySpaceId(),
            selectedDate, true)
        var result = []
        for (var i = 0; i < all.length; ++i)
            if (all[i].topLevel) result.push(all[i])
        return result
    }

    signal dayRequested(string spaceId, string dateIso)

    function validDate(value) {
        if (!/^\d{4}-\d{2}-\d{2}$/.test(value)) return false
        var parsed = new Date(value + "T12:00:00")
        return !isNaN(parsed.getTime()) && Qt.formatDate(parsed, "yyyy-MM-dd") === value
    }

    function editedDate() {
        return Qt.platform.os === "android" ? selectedDate : dateField.text
    }

    function chooseDate() {
        Qt.inputMethod.hide()
        const initialDate = validDate(editedDate()) ? editedDate() : selectedDate
        if (typeof datePicker !== "undefined" && datePicker.pickDate(initialDate))
            return
        dateField.forceActiveFocus()
        Qt.inputMethod.show()
    }

    function addEntry() {
        status = ""
        const dateIso = editedDate()
        if (!validDate(dateIso)) {
            status = qsTr("Дата указывается в формате ГГГГ-ММ-ДД.")
            return
        }
        if (titleField.text.trim() === "") {
            status = qsTr("Введите текст задачи.")
            return
        }
        if (kindCombo.currentIndex === 1 && !timeField.timeValid) {
            status = qsTr("Время указывается в формате ЧЧ:ММ (00–23 часов, 00–59 минут).")
            return
        }
        var id = appRepository.createEntry(spacesModel[spaceCombo.currentIndex].id,
            dateIso, kindCombo.currentIndex === 1, titleField.text,
            descriptionField.text, timeField.text, completedCheck.checked, "")
        if (!id) {
            status = appRepository.lastError
            return
        }
        selectedDate = dateIso
        status = qsTr("Добавлено первой строкой выбранного дня.")
        titleField.text = ""
        descriptionField.text = ""
        timeField.text = ""
        completedCheck.checked = false
    }

    AppFlickable {
        anchors.fill: parent
        contentHeight: content.implicitHeight + 48
        clip: true
        ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: content
            x: root.pageMargin
            y: root.pageMargin
            width: Math.min(parent.width - root.pageMargin * 2, 900)
            spacing: 16

            Text {
                text: qsTr("Планировщик")
                color: Theme.text
                font.pixelSize: 28
                font.bold: true
            }
            Text {
                text: qsTr("Планируйте задачи на прошедшие, текущие и будущие даты.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: formColumn.implicitHeight + 32
                radius: Theme.radiusLarge
                color: Theme.surface
                border.color: Theme.border

                ColumnLayout {
                    id: formColumn
                    anchors.fill: parent
                    anchors.margins: root.cardMargin
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            Text { text: qsTr("Дата"); color: Theme.textMuted; font.pixelSize: 12 }
                            AppField {
                                id: dateField
                                objectName: "plannerDateField"
                                visible: Qt.platform.os !== "android"
                                text: root.selectedDate
                                placeholderText: qsTr("ГГГГ-ММ-ДД")
                                inputMethodHints: Qt.ImhDate
                                Layout.fillWidth: true
                                onEditingFinished: if (root.validDate(text)) root.selectedDate = text
                            }
                            AppButton {
                                objectName: "pickDateButton"
                                visible: Qt.platform.os === "android"
                                text: appRepository.formatDateLong(root.selectedDate)
                                alignLeft: true
                                implicitHeight: 42
                                Layout.fillWidth: true
                                Accessible.name: qsTr("Выбрать дату")
                                onClicked: root.chooseDate()
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Text { text: qsTr("Пространство"); color: Theme.textMuted; font.pixelSize: 12 }
                            AppComboBox {
                                id: spaceCombo
                                model: root.spacesModel
                                textRole: "name"
                                Layout.fillWidth: true
                                implicitHeight: 42
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            Text { text: qsTr("Тип задачи"); color: Theme.textMuted; font.pixelSize: 12 }
                            AppComboBox {
                                id: kindCombo
                                model: [qsTr("Обычный пункт"), qsTr("Полноценная задача")]
                                Layout.fillWidth: true
                                implicitHeight: 42
                            }
                        }
                        ColumnLayout {
                            visible: kindCombo.currentIndex === 1
                            Layout.fillWidth: true
                            Text { text: qsTr("Время (необязательно)"); color: Theme.textMuted; font.pixelSize: 12 }
                            AppTimeField {
                                id: timeField
                                objectName: "plannerTimeField"
                                Layout.fillWidth: true
                                onAccepted: root.addEntry()
                            }
                        }
                    }

                    AppField {
                        id: titleField
                        placeholderText: kindCombo.currentIndex === 1 ? qsTr("Название задачи") : qsTr("Текст пункта")
                        Layout.fillWidth: true
                        onAccepted: root.addEntry()
                    }
                    AppField {
                        id: descriptionField
                        visible: kindCombo.currentIndex === 1
                        placeholderText: qsTr("Описание (необязательно)")
                        Layout.fillWidth: true
                    }
                    AppCheckBox {
                        id: completedCheck
                        text: qsTr("Сразу отметить выполненной")
                        Layout.fillWidth: true
                    }
                    Text {
                        visible: root.status !== ""
                        text: root.status
                        color: appRepository.lastError && root.status === appRepository.lastError ? Theme.dangerText : Theme.success
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        AppButton {
                            text: kindCombo.currentIndex === 1 ? qsTr("+ Добавить задачу") : qsTr("+ Добавить пункт")
                            variant: "primary"
                            Layout.fillWidth: true
                            onClicked: root.addEntry()
                        }
                        AppButton {
                            text: qsTr("Открыть день")
                            enabled: spaceCombo.currentIndex >= 0 && root.validDate(root.editedDate())
                            onClicked: root.dayRequested(spacesModel[spaceCombo.currentIndex].id, root.editedDate())
                        }
                    }
                }
            }

            Text {
                text: qsTr("Задачи выбранного дня")
                color: Theme.text
                font.pixelSize: 19
                font.bold: true
                Layout.topMargin: 8
            }
            Text {
                visible: root.previewModel.length === 0
                text: qsTr("Пока пусто — новая задача станет первой строкой.")
                color: Theme.textMuted
            }
            Repeater {
                model: root.previewModel
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    height: 52
                    radius: Theme.radiusSmall
                    color: Theme.surface
                    border.color: Theme.border
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        Item {
                            width: 20
                            height: 20
                            AppCheckMark {
                                anchors.centerIn: parent
                                visible: modelData.completed
                                width: 16
                                height: 16
                                color: Theme.success
                            }
                            Text {
                                anchors.centerIn: parent
                                visible: !modelData.completed
                                text: "○"
                                color: Theme.textMuted
                            }
                        }
                        Text {
                            text: modelData.text
                            color: Theme.text
                            font.strikeout: modelData.completed
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Text {
                            text: modelData.kind === "task" ? qsTr("Задача") : qsTr("Пункт")
                            color: Theme.textMuted
                            font.pixelSize: 12
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: Qt.platform.os === "android" && typeof datePicker !== "undefined" ? datePicker : null
        function onDateSelected(dateIso) {
            if (!root.visible) return
            if (!root.validDate(dateIso)) {
                root.status = qsTr("Выбрана некорректная дата.")
                return
            }
            dateField.text = dateIso
            root.selectedDate = dateIso
            root.status = ""
        }
    }
}
