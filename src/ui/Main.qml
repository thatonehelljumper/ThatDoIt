import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window

    width: 1280
    height: 800
    minimumWidth: 360
    minimumHeight: 600
    visible: true
    title: "ThatDoIt"
    color: Theme.window

    property string currentPage: "home"
    property string selectedSpaceId: appRepository.diarySpaceId()
    property string selectedDate: Qt.formatDate(new Date(), "yyyy-MM-dd")
    property string selectedTaskId: ""
    property string selectedConflictId: ""
    property string dismissedError: ""
    readonly property bool compact: width < 900
    readonly property bool showThirdArea: width >= 1180
    readonly property bool taskInline: selectedTaskId !== "" && !showThirdArea
    readonly property bool rightAreaVisible: showThirdArea &&
        (selectedTaskId !== "" || currentPage === "diary" || currentPage === "category")

    Binding {
        target: Theme
        property: "dark"
        value: appRepository.effectiveDark
        restoreMode: Binding.RestoreNone
    }
    Binding {
        target: Theme
        property: "accentColor"
        value: appRepository.accentColor
        restoreMode: Binding.RestoreNone
    }

    palette.window: Theme.surface
    palette.windowText: Theme.text
    palette.base: Theme.surface
    palette.alternateBase: Theme.surfaceMuted
    palette.text: Theme.text
    palette.button: Theme.surface
    palette.buttonText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentForeground
    palette.toolTipBase: Theme.surfaceMuted
    palette.toolTipText: Theme.text
    palette.placeholderText: Theme.textFaint
    palette.mid: Theme.textFaint
    palette.dark: Theme.textMuted
    palette.shadow: "#000000"
    palette.disabled.text: Theme.textFaint
    palette.disabled.buttonText: Theme.textFaint
    palette.disabled.windowText: Theme.textFaint

    function today() {
        return Qt.formatDate(new Date(), "yyyy-MM-dd")
    }

    function navigate(page) {
        currentPage = page
        selectedTaskId = ""
        navigationDrawer.close()
        if (page === "search")
            searchView.activate()
        else
            searchView.deactivate()
    }

    function openSpace(spaceId) {
        searchView.deactivate()
        Qt.inputMethod.hide()
        selectedSpaceId = spaceId
        selectedDate = today()
        selectedTaskId = ""
        currentPage = spaceId === appRepository.diarySpaceId() ? "diary" : "category"
        navigationDrawer.close()
    }

    function openDay(spaceId, dateIso) {
        searchView.deactivate()
        Qt.inputMethod.hide()
        selectedSpaceId = spaceId
        selectedDate = dateIso
        currentPage = spaceId === appRepository.diarySpaceId() ? "diary" : "category"
        navigationDrawer.close()
        historyDrawer.close()
    }

    function openEntry(entryData) {
        selectedTaskId = ""
        openDay(entryData.spaceId, entryData.date)
        if (entryData.kind === "task")
            selectedTaskId = entryData.id
    }

    function openConflict(conflictId) {
        searchView.deactivate()
        Qt.inputMethod.hide()
        selectedTaskId = ""
        selectedConflictId = conflictId
        currentPage = "conflict"
        navigationDrawer.close()
        historyDrawer.close()
    }

    function pageIndex() {
        switch (currentPage) {
        case "home": return 0
        case "notifications": return 1
        case "search": return 2
        case "diary":
        case "category": return 3
        case "planner": return 4
        case "devices": return 5
        case "settings": return 6
        case "conflict": return 7
        default: return 0
        }
    }

    function pageTitle() {
        if (taskInline) return qsTr("Задача")
        switch (currentPage) {
        case "home": return qsTr("Главная")
        case "notifications": return qsTr("Уведомления")
        case "search": return qsTr("Поиск")
        case "planner": return qsTr("Планировщик")
        case "devices": return qsTr("Устройства")
        case "settings": return qsTr("Настройки")
        case "conflict": return qsTr("Конфликт синхронизации")
        case "category": return appRepository.spaceName(selectedSpaceId)
        default: return qsTr("Ежедневник")
        }
    }

    function createQuickTask() {
        var id = appRepository.createEntry(appRepository.diarySpaceId(), today(), true,
            qsTr("Новая задача"), "", "", false, "")
        if (id) {
            openDay(appRepository.diarySpaceId(), today())
            selectedTaskId = id
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        NavigationPane {
            objectName: "desktopNavigation"
            visible: !window.compact
            Layout.preferredWidth: 232
            Layout.fillHeight: true
            currentPage: window.currentPage
            currentSpaceId: window.selectedSpaceId
            onNavigateRequested: function(page) { window.navigate(page) }
            onSpaceRequested: function(spaceId) { window.openSpace(spaceId) }
            onCreateCategoryRequested: {
                categoryDialog.editingSpaceId = ""
                categoryDialog.open()
            }
            onRenameCategoryRequested: function(spaceId, currentName) {
                categoryDialog.editingSpaceId = spaceId
                categoryDialog.categoryName = currentName
                categoryDialog.open()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.window

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    visible: window.compact
                    Layout.fillWidth: true
                    implicitHeight: 58
                    color: Theme.surface
                    border.color: Theme.border
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 18
                        AppButton {
                            text: "☰"
                            variant: "ghost"
                            implicitWidth: 42
                            Accessible.name: qsTr("Открыть навигацию")
                            onClicked: navigationDrawer.open()
                        }
                        Text {
                            text: window.pageTitle()
                            color: Theme.text
                            font.pixelSize: 18
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }

                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: window.taskInline ? 1 : 0

                    StackLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: window.pageIndex()

                        HomeView {
                            onTodayRequested: window.openDay(appRepository.diarySpaceId(), window.today())
                            onQuickTaskRequested: window.createQuickTask()
                            onEntryRequested: function(entryData) { window.openEntry(entryData) }
                        }
                        NotificationsView {
                            onConflictRequested: function(conflictId) { window.openConflict(conflictId) }
                            onDevicesRequested: window.navigate("devices")
                        }
                        SearchView {
                            id: searchView
                            onEntryRequested: function(entryData) { window.openEntry(entryData) }
                        }
                        DayView {
                            spaceId: window.selectedSpaceId
                            spaceName: appRepository.spaceName(window.selectedSpaceId)
                            spaceSyncScope: {
                                appRepository.revision
                                return appRepository.spaceSyncScope(window.selectedSpaceId)
                            }
                            selectedDate: window.selectedDate
                            historyButtonVisible: !window.showThirdArea
                            onSelectedDateChanged: window.selectedDate = selectedDate
                            onDateChanged: function(dateIso) { window.selectedDate = dateIso }
                            onTaskRequested: function(entryId) { window.selectedTaskId = entryId }
                            onHistoryRequested: {
                                if (!window.showThirdArea) historyDrawer.open()
                            }
                        }
                        PlannerView {
                            onDayRequested: function(spaceId, dateIso) { window.openDay(spaceId, dateIso) }
                        }
                        DevicesView {}
                        SettingsView {}
                        ConflictView {
                            conflictId: window.selectedConflictId
                            onResolved: window.navigate("notifications")
                            onBackRequested: window.navigate("notifications")
                        }
                    }

                    TaskPanel {
                        entryId: window.selectedTaskId
                        backVisible: true
                        onCloseRequested: window.selectedTaskId = ""
                        onDeleted: window.selectedTaskId = ""
                        onDateMoved: function(dateIso) { window.selectedDate = dateIso }
                    }
                }
            }
        }

        Rectangle {
            visible: window.rightAreaVisible
            Layout.preferredWidth: 344
            Layout.fillHeight: true
            color: Theme.surface
            border.color: Theme.border

            StackLayout {
                anchors.fill: parent
                currentIndex: window.selectedTaskId !== "" ? 0 : 1
                TaskPanel {
                    entryId: window.selectedTaskId
                    onCloseRequested: window.selectedTaskId = ""
                    onDeleted: window.selectedTaskId = ""
                    onDateMoved: function(dateIso) { window.selectedDate = dateIso }
                }
                HistoryPanel {
                    spaceId: window.selectedSpaceId
                    selectedDate: window.selectedDate
                    onDateRequested: function(dateIso) { window.selectedDate = dateIso }
                }
            }
        }
    }

    Item {
        id: navigationTouchOpenArea
        objectName: "navigationTouchOpenArea"
        parent: window.contentItem
        x: 48
        z: 100
        width: 80
        height: parent.height
        visible: window.compact && Qt.platform.os === "android" && !navigationDrawer.visible
        readonly property real openFraction: 0.24

        DragHandler {
            acceptedDevices: PointerDevice.TouchScreen
            target: null
            xAxis.enabled: true
            yAxis.enabled: false
            enabled: navigationTouchOpenArea.visible
            property bool opening: false
            onActiveChanged: if (!active) opening = false
            onTranslationChanged: {
                if (active && !opening
                    && activeTranslation.x >= navigationDrawer.width * navigationTouchOpenArea.openFraction) {
                    opening = true
                    navigationDrawer.open()
                }
            }
        }
    }

    Drawer {
        id: navigationDrawer
        objectName: "navigationDrawer"
        edge: Qt.LeftEdge
        width: Math.min(window.width * 0.86, 310)
        height: window.height
        interactive: window.compact && Qt.platform.os === "android" && visible
        dragMargin: 0
        NavigationPane {
            objectName: "drawerNavigation"
            anchors.fill: parent
            currentPage: window.currentPage
            currentSpaceId: window.selectedSpaceId
            onNavigateRequested: function(page) { window.navigate(page) }
            onSpaceRequested: function(spaceId) { window.openSpace(spaceId) }
            onCreateCategoryRequested: {
                navigationDrawer.close()
                categoryDialog.editingSpaceId = ""
                categoryDialog.open()
            }
            onRenameCategoryRequested: function(spaceId, currentName) {
                navigationDrawer.close()
                categoryDialog.editingSpaceId = spaceId
                categoryDialog.categoryName = currentName
                categoryDialog.open()
            }
        }
    }

    Drawer {
        id: historyDrawer
        edge: Qt.RightEdge
        width: Math.min(window.width * 0.92, 360)
        height: window.height
        HistoryPanel {
            anchors.fill: parent
            spaceId: window.selectedSpaceId
            selectedDate: window.selectedDate
            closeVisible: true
            onDateRequested: function(dateIso) {
                window.selectedDate = dateIso
                historyDrawer.close()
            }
            onCloseRequested: historyDrawer.close()
        }
    }

    AppDialog {
        id: categoryDialog
        property string editingSpaceId: ""
        property alias categoryName: categoryNameField.text
        title: editingSpaceId ? qsTr("Переименовать категорию") : qsTr("Новая категория")
        onOpened: {
            if (!editingSpaceId) categoryNameField.text = ""
            categoryScope.currentIndex = editingSpaceId
                && appRepository.spaceSyncScope(editingSpaceId) === "local_only" ? 1 : 0
            categoryNameField.forceActiveFocus()
        }
        contentItem: ColumnLayout {
            spacing: 12
            AppField {
                id: categoryNameField
                Layout.fillWidth: true
                placeholderText: qsTr("Название категории")
                onAccepted: acceptButton.clicked()
            }
            Text {
                text: qsTr("Синхронизация")
                color: Theme.textMuted
                font.pixelSize: 12
            }
            AppComboBox {
                id: categoryScope
                Layout.fillWidth: true
                enabled: categoryDialog.editingSpaceId === ""
                model: [qsTr("Все мои устройства"), qsTr("Только это устройство")]
            }
            Text {
                text: qsTr("Режим выбирается при создании. После сопряжения уже переданные копии не удаляются автоматически.")
                color: Theme.textMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                AppButton {
                    text: qsTr("Отмена")
                    variant: "ghost"
                    onClicked: categoryDialog.close()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    id: acceptButton
                    text: categoryDialog.editingSpaceId ? qsTr("Сохранить") : qsTr("Создать")
                    variant: "primary"
                    enabled: categoryNameField.text.trim() !== ""
                    onClicked: categoryDialog.accept()
                }
            }
        }
        onAccepted: {
            if (categoryNameField.text.trim() === "") return
            if (editingSpaceId) {
                appRepository.renameSpace(editingSpaceId, categoryNameField.text)
            } else {
                var id = appRepository.createSpace(categoryNameField.text, categoryScope.currentIndex === 1)
                if (id) window.openSpace(id)
            }
        }
    }

    Rectangle {
        parent: window.contentItem
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        width: Math.min(parent.width - 32, errorText.implicitWidth + 120)
        implicitHeight: 48
        radius: Theme.radiusSmall
        color: Theme.dangerSoft
        border.color: Theme.danger
        visible: appRepository.lastError !== "" && appRepository.lastError !== window.dismissedError
        z: 100
        RowLayout {
            anchors.fill: parent
            anchors.margins: 8
            Text {
                id: errorText
                text: appRepository.lastError
                color: Theme.danger
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            AppButton {
                text: "×"
                variant: "ghost"
                implicitWidth: 34
                onClicked: window.dismissedError = appRepository.lastError
            }
        }
    }

    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state !== Qt.ApplicationActive) {
                searchView.deactivate()
                Qt.inputMethod.hide()
            }
        }
    }

    onClosing: function(close) {
        searchView.deactivate()
        Qt.inputMethod.hide()
    }

    Shortcut {
        sequence: "Ctrl+1"
        onActivated: window.navigate("home")
    }
    Shortcut {
        sequence: "Ctrl+2"
        onActivated: window.openSpace(appRepository.diarySpaceId())
    }
    Shortcut {
        sequence: "Ctrl+F"
        onActivated: window.navigate("search")
    }
    Shortcut {
        sequence: "Ctrl+N"
        onActivated: window.createQuickTask()
    }
    Shortcut {
        sequence: "Escape"
        enabled: window.selectedTaskId !== ""
        onActivated: window.selectedTaskId = ""
    }
}
