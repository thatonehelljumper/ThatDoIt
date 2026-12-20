import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    readonly property int pageMargin: width < 400 ? 16 : 20

    property string entryId: ""
    property bool backVisible: false
    property string status: ""
    property bool saving: false
    property var itemData: {
        appRepository.revision
        return entryId ? appRepository.entry(entryId) : ({})
    }
    property var childItems: {
        appRepository.revision
        if (!itemData.id) return []
        var all = appRepository.entriesForDay(itemData.spaceId, itemData.date, true)
        var result = []
        for (var i = 0; i < all.length; ++i)
            if (all[i].parentId === entryId) result.push(all[i])
        return result
    }

    signal closeRequested()
    signal deleted()
    signal dateMoved(string dateIso)

    function validDate(value) {
        if (!/^\d{4}-\d{2}-\d{2}$/.test(value)) return false
        const parsed = new Date(value + "T12:00:00")
        return !isNaN(parsed.getTime()) && Qt.formatDate(parsed, "yyyy-MM-dd") === value
    }

    function chooseDate() {
        Qt.inputMethod.hide()
        const initialDate = validDate(dateField.text) ? dateField.text : itemData.date
        if (typeof datePicker !== "undefined" && datePicker.pickDate(initialDate))
            return
        dateField.forceActiveFocus()
        Qt.inputMethod.show()
    }

    function loadEntry() {
        if (!itemData.id) return
        titleField.text = itemData.text
        descriptionArea.text = itemData.description || ""
        dateField.text = itemData.date
        timeField.text = itemData.time || ""
        status = ""
    }

    function save() {
        status = ""
        if (!validDate(dateField.text)) {
            status = qsTr("Дата указывается в формате ГГГГ-ММ-ДД.")
            return
        }
        if (!timeField.timeValid) {
            status = qsTr("Время указывается в формате ЧЧ:ММ (00–23 часов, 00–59 минут).")
            return
        }
        var oldDate = itemData.date
        saving = true
        const saved = appRepository.setEntryText(entryId, titleField.text)
            && appRepository.setEntryDescription(entryId, descriptionArea.text)
            && appRepository.setEntryDate(entryId, dateField.text)
            && appRepository.setEntryTime(entryId, timeField.text)
        saving = false
        if (!saved) {
            status = appRepository.lastError
            return
        }
        status = qsTr("Сохранено")
        if (oldDate !== dateField.text)
            root.dateMoved(dateField.text)
    }

    onEntryIdChanged: loadEntry()
    onItemDataChanged: {
        if (!saving && itemData.id && !titleField.activeFocus && !descriptionArea.activeFocus
                && !dateField.activeFocus && !timeField.activeFocus)
            loadEntry()
    }
    Component.onCompleted: loadEntry()

    AppFlickable {
        anchors.fill: parent
        contentHeight: content.implicitHeight + 40
        clip: true
        ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: content
            x: root.pageMargin
            y: 20
            width: parent.width - root.pageMargin * 2
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                AppButton {
                    visible: root.backVisible
                    text: "‹"
                    variant: "ghost"
                    implicitWidth: 38
                    Accessible.name: qsTr("Назад к дню")
                    onClicked: root.closeRequested()
                }
                Text {
                    text: qsTr("Задача")
                    color: Theme.text
                    font.pixelSize: 21
                    font.bold: true
                    Layout.fillWidth: true
                }
                AppButton {
                    text: qsTr("Удалить")
                    variant: "ghost"
                    onClicked: deleteDialog.open()
                }
            }

            AppCheckBox {
                text: root.itemData.completed ? qsTr("Выполнена") : qsTr("Отметить выполненной")
                checked: !!root.itemData.completed
                onClicked: appRepository.setEntryCompleted(root.entryId, checked)
            }

            Text { text: qsTr("Название"); color: Theme.textMuted; font.pixelSize: 12 }
            AppField {
                id: titleField
                Layout.fillWidth: true
                font.pixelSize: 17
                onAccepted: root.save()
            }

            Text { text: qsTr("Описание"); color: Theme.textMuted; font.pixelSize: 12 }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 130
                radius: Theme.radiusSmall
                color: Theme.surface
                border.color: descriptionArea.activeFocus ? Theme.accent : Theme.border
                border.width: descriptionArea.activeFocus ? 2 : 1
                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    TextArea {
                        id: descriptionArea
                        placeholderText: qsTr("Добавьте подробности…")
                        placeholderTextColor: Theme.textFaint
                        color: Theme.text
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentForeground
                        wrapMode: TextArea.Wrap
                        selectByMouse: true
                        font.pixelSize: 14
                    }
                }
            }

            Text { text: qsTr("Дата"); color: Theme.textMuted; font.pixelSize: 12 }
            AppField {
                id: dateField
                objectName: "taskDateField"
                visible: Qt.platform.os !== "android"
                Layout.fillWidth: true
                placeholderText: "ГГГГ-ММ-ДД"
                inputMethodHints: Qt.ImhDate
            }
            AppButton {
                objectName: "taskDatePickerButton"
                visible: Qt.platform.os === "android"
                text: root.validDate(dateField.text) ? appRepository.formatDateLong(dateField.text) : dateField.text
                alignLeft: true
                implicitHeight: 42
                Layout.fillWidth: true
                Accessible.name: qsTr("Выбрать дату задачи")
                onClicked: root.chooseDate()
            }
            Text {
                visible: root.itemData.kind === "task"
                text: qsTr("Время (необязательно)")
                color: Theme.textMuted
                font.pixelSize: 12
            }
            AppTimeField {
                id: timeField
                objectName: "taskTimeField"
                visible: root.itemData.kind === "task"
                Layout.fillWidth: true
                onAccepted: root.save()
            }
            Text {
                text: qsTr("При переносе задача не копируется: дата меняется у существующей задачи.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                font.pixelSize: 12
                Layout.fillWidth: true
            }

            Text {
                visible: root.status !== ""
                text: root.status
                color: root.status === qsTr("Сохранено") ? Theme.success : Theme.dangerText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            AppButton {
                text: qsTr("Сохранить изменения")
                variant: "primary"
                Layout.fillWidth: true
                onClicked: root.save()
            }

            AttachmentList {
                entryId: root.entryId
                Layout.fillWidth: true
            }

            Rectangle { height: 1; Layout.fillWidth: true; color: Theme.border; Layout.topMargin: 6 }

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: qsTr("Подзадачи")
                    color: Theme.text
                    font.pixelSize: 18
                    font.bold: true
                    Layout.fillWidth: true
                }
                AppButton {
                    iconSource: "icons/plus.png"
                    variant: "ghost"
                    Accessible.name: qsTr("Добавить подзадачу")
                    onClicked: appRepository.createEntry(root.itemData.spaceId, root.itemData.date,
                        true, qsTr("Новая подзадача"), "", "", false, root.entryId)
                }
            }
            Text {
                visible: root.childItems.length === 0
                text: qsTr("Подзадач пока нет. Вложенность ограничена одним уровнем.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Repeater {
                model: root.childItems
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    AppCheckBox {
                        checked: modelData.completed
                        onClicked: appRepository.setEntryCompleted(modelData.id, checked)
                    }
                    AppField {
                        text: modelData.text
                        Layout.fillWidth: true
                        onEditingFinished: appRepository.setEntryText(modelData.id, text)
                    }
                }
            }
        }
    }

    Connections {
        target: Qt.platform.os === "android" && typeof datePicker !== "undefined" ? datePicker : null
        function onDateSelected(dateIso) {
            if (!root.visible || !root.entryId) return
            if (!root.validDate(dateIso)) {
                root.status = qsTr("Выбрана некорректная дата.")
                return
            }
            dateField.text = dateIso
            root.status = ""
        }
    }

    AppDialog {
        id: deleteDialog
        title: qsTr("Удалить задачу?")
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: qsTr("Это отдельное явное удаление, а не отметка о выполнении.")
                color: Theme.text
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                AppButton {
                    text: qsTr("Отмена")
                    variant: "ghost"
                    onClicked: deleteDialog.close()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    text: qsTr("Удалить")
                    variant: "danger"
                    onClicked: deleteDialog.accept()
                }
            }
        }
        onAccepted: {
            if (appRepository.deleteEntry(root.entryId))
                root.deleted()
        }
    }
}
