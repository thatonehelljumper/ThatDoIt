import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property string spaceId: ""
    property string selectedDate: ""
    property string spaceName: ""
    property string spaceSyncScope: ""
    property bool historyButtonVisible: true
    property string lastCompletedId: ""
    property var dayEntries: {
        appRepository.revision
        return spaceId ? appRepository.entriesForDay(spaceId, selectedDate, appRepository.showCompleted) : []
    }
    property var topLevelEntries: {
        var result = []
        for (var i = 0; i < dayEntries.length; ++i)
            if (dayEntries[i].topLevel) result.push(dayEntries[i])
        return result
    }
    property var summary: {
        appRepository.revision
        return spaceId ? appRepository.daySummary(spaceId, selectedDate) : ({total: 0, completed: 0})
    }

    signal taskRequested(string entryId)
    signal historyRequested()
    signal dateChanged(string dateIso)

    readonly property bool narrow: width < 560

    function childrenFor(parentId) {
        var result = []
        for (var i = 0; i < dayEntries.length; ++i)
            if (dayEntries[i].parentId === parentId) result.push(dayEntries[i])
        return result
    }

    function shiftDate(days) {
        var value = new Date(selectedDate + "T12:00:00")
        value.setDate(value.getDate() + days)
        root.dateChanged(Qt.formatDate(value, "yyyy-MM-dd"))
    }

    function addEntry(task) {
        var id = appRepository.createEntry(spaceId, selectedDate, task,
            task ? qsTr("Новая задача") : qsTr("Новый пункт"), "", "", false, "")
        if (id && task)
            root.taskRequested(id)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.narrow ? 16 : 24
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Text {
                    text: root.spaceName
                    color: Theme.textMuted
                    font.pixelSize: 13
                    font.bold: true
                }
                Text {
                    visible: root.spaceSyncScope !== ""
                    text: root.spaceSyncScope === "local_only"
                        ? qsTr("Только это устройство")
                        : qsTr("Синхронизируется между вашими устройствами")
                    color: Theme.textMuted
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    text: appRepository.formatDateLong(root.selectedDate)
                    color: Theme.text
                    font.pixelSize: 27
                    font.bold: true
                }
            }
            AppButton {
                visible: root.historyButtonVisible
                text: qsTr("История")
                variant: "secondary"
                onClicked: root.historyRequested()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            AppButton { text: "‹"; implicitWidth: 38; onClicked: root.shiftDate(-1); Accessible.name: qsTr("Предыдущий день") }
            AppButton {
                text: qsTr("Сегодня")
                onClicked: root.dateChanged(Qt.formatDate(new Date(), "yyyy-MM-dd"))
            }
            AppButton { text: "›"; implicitWidth: 38; onClicked: root.shiftDate(1); Accessible.name: qsTr("Следующий день") }
            Item { Layout.fillWidth: true }
            Text {
                text: qsTr("Выполнено %1 из %2").arg(root.summary.completed).arg(root.summary.total)
                color: Theme.textMuted
                font.pixelSize: 13
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignRight
                Layout.maximumWidth: Math.min(implicitWidth, 140)
                Layout.minimumWidth: 0
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: qsTr("Показать выполненные")
                color: Theme.textMuted
                font.pixelSize: 13
                Layout.fillWidth: true
            }
            AppSwitch {
                checked: appRepository.showCompleted
                Accessible.name: qsTr("Показать выполненные")
                onClicked: appRepository.showCompleted = checked
            }
        }

        Rectangle {
            visible: root.lastCompletedId !== "" && !appRepository.showCompleted
            Layout.fillWidth: true
            implicitHeight: undoRow.implicitHeight + 12
            radius: Theme.radiusSmall
            color: Theme.successSoft
            RowLayout {
                id: undoRow
                anchors.fill: parent
                anchors.margins: 6
                Text {
                    text: qsTr("Задача выполнена и скрыта")
                    color: Theme.success
                    Layout.fillWidth: true
                    leftPadding: 8
                }
                AppButton {
                    text: qsTr("Отменить")
                    onClicked: {
                        appRepository.setEntryCompleted(root.lastCompletedId, false)
                        root.lastCompletedId = ""
                    }
                }
            }
        }
        Timer {
            running: root.lastCompletedId !== ""
            interval: 6000
            onTriggered: root.lastCompletedId = ""
        }

        AppFlickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: entriesColumn.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }

            Column {
                id: entriesColumn
                width: parent.width
                spacing: 10

                Rectangle {
                    visible: root.topLevelEntries.length === 0
                    width: parent.width
                    height: 150
                    radius: Theme.radius
                    color: Theme.surfaceMuted
                    border.color: Theme.border
                    border.width: 1
                    Column {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 32, 360)
                        spacing: 8
                        Text {
                            width: parent.width
                            text: qsTr("На этот день задач нет")
                            color: Theme.text
                            font.pixelSize: 18
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                        }
                        Text {
                            width: parent.width
                            text: qsTr("Добавьте первый пункт или полноценную задачу.")
                            color: Theme.textMuted
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }

                Repeater {
                    model: root.topLevelEntries
                    delegate: EntryRow {
                        required property var modelData
                        width: entriesColumn.width
                        item: modelData
                        childItems: root.childrenFor(modelData.id)
                        onCompletionRequested: function(entryId, completed) {
                            if (appRepository.setEntryCompleted(entryId, completed))
                                root.lastCompletedId = completed ? entryId : ""
                        }
                        onTextEdited: function(entryId, text) { appRepository.setEntryText(entryId, text) }
                        onTaskRequested: function(entryId) { root.taskRequested(entryId) }
                        onChildRequested: function(parentId, text) {
                            var parentEntry = appRepository.entry(parentId)
                            appRepository.createEntry(root.spaceId, root.selectedDate,
                                parentEntry.kind === "task", text, "", "", false, parentId)
                        }
                        onDeleteRequested: function(entryId) { appRepository.deleteEntry(entryId) }
                        onMoveRequested: function(entryId, direction) { appRepository.moveEntry(entryId, direction) }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            AppButton {
                text: qsTr("+ Пункт")
                Layout.fillWidth: true
                onClicked: root.addEntry(false)
            }
            AppButton {
                text: qsTr("+ Задача")
                variant: "primary"
                Layout.fillWidth: true
                onClicked: root.addEntry(true)
            }
        }
    }
}
