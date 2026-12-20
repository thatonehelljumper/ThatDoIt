import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window

    width: 1280
    height: 800
    minimumWidth: 360
    minimumHeight: 400
    visible: true
    title: "ThatDoIt"
    color: Theme.window

    property string currentPage: "home"
    property string selectedSpaceId: appRepository.diarySpaceId()
    property string selectedDate: Qt.formatDate(new Date(), "yyyy-MM-dd")
    property string selectedTaskId: ""
    property string selectedConflictId: ""
    property string conflictReturnPage: "notifications"
    property string dismissedError: ""
    readonly property bool compact: width < 900
    readonly property bool showThirdArea: width >= 1180
    readonly property bool taskInline: selectedTaskId !== "" && !showThirdArea
    readonly property bool rightAreaVisible: showThirdArea &&
        (selectedTaskId !== "" || currentPage === "diary" || currentPage === "category")
    readonly property bool hasHistoryPage: currentPage === "diary" || currentPage === "category"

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

    Connections {
        target: Theme
        function onAccentColorChanged() { window.applySystemBars() }
        function onDarkChanged() { window.applySystemBars() }
    }

    Connections {
        target: appRepository
        function onConflictDetected(conflictId) { window.openConflict(conflictId) }
        function onConflictResolved(conflictId) {
            if (window.currentPage === "conflict" && window.selectedConflictId === conflictId)
                window.closeConflict()
        }
        function onSyncStateChanged() { window.closeConflictIfResolved() }
    }

    Component.onCompleted: {
        if (Qt.platform.os !== "android") {
            window.width = Math.max(window.minimumWidth, appRepository.windowWidth)
            window.height = Math.max(window.minimumHeight, appRepository.windowHeight)
        }
        window.applySystemBars()
        window.updateAndroidGestures()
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

    function clearInputFocus() {
        const focusedItem = window.activeFocusItem
        if (focusedItem)
            focusedItem.focus = false
        Qt.inputMethod.hide()
    }

    function navigate(page) {
        window.clearInputFocus()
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
        window.clearInputFocus()
        selectedSpaceId = spaceId
        selectedDate = today()
        selectedTaskId = ""
        currentPage = spaceId === appRepository.diarySpaceId() ? "diary" : "category"
        navigationDrawer.close()
    }

    function openDay(spaceId, dateIso) {
        searchView.deactivate()
        window.clearInputFocus()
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
        if (currentPage !== "conflict")
            conflictReturnPage = currentPage
        searchView.deactivate()
        window.clearInputFocus()
        selectedTaskId = ""
        selectedConflictId = conflictId
        currentPage = "conflict"
        navigationDrawer.close()
        historyDrawer.close()
    }

    function closeConflict() {
        const returnPage = conflictReturnPage === "conflict" ? "notifications" : conflictReturnPage
        conflictReturnPage = "notifications"
        navigate(returnPage)
    }

    function closeConflictIfResolved() {
        if (currentPage !== "conflict")
            return
        const unresolved = appRepository.conflicts
        for (let index = 0; index < unresolved.length; ++index) {
            if (unresolved[index].id === selectedConflictId)
                return
        }
        closeConflict()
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

    // Мобильная шапка Android сразу использует акцент темы;
    // обнаружение первого касания на окраску не влияет.
    readonly property bool accentChrome: window.compact && Qt.platform.os === "android"

    function applySystemBars() {
        if (typeof systemBars === "undefined" || !systemBars)
            return
        systemBars.apply(Theme.systemBarsFill)
    }

    function updateAndroidGestures() {
        if (typeof androidGestures === "undefined" || !androidGestures)
            return
        const isAndroid = Qt.platform.os === "android"
        const navClosed = !navigationDrawer.openLatch && !navigationDrawer.settling
        const histClosed = !historyDrawer.openLatch && !historyDrawer.settling
        androidGestures.backEnabled = isAndroid || navigationDrawer.position > 0 || historyDrawer.position > 0
        androidGestures.setEdgeSwipeZones(
            isAndroid && window.compact && navClosed,
            isAndroid && !window.showThirdArea && window.hasHistoryPage && navClosed && histClosed,
            32)
    }

    function closeTopDrawer() {
        if (historyDrawer.position > 0)
            historyDrawer.close()
        else if (navigationDrawer.position > 0)
            navigationDrawer.close()
    }

    function closeTopPopup() {
        return DialogStack.closeTop()
    }

    function handleBackPressed() {
        if (closeTopPopup()) return
        if (navigationDrawer.position > 0 || historyDrawer.position > 0) {
            closeTopDrawer()
            return
        }
        if (selectedTaskId !== "") {
            selectedTaskId = ""
            return
        }
        if (currentPage === "conflict") {
            closeConflict()
            return
        }
        if (currentPage !== "home") {
            navigate("home")
            return
        }
        if (Qt.platform.os === "android" && typeof androidGestures !== "undefined" && androidGestures) {
            androidGestures.moveToBackground()
            return
        }
        window.close()
    }

    onCompactChanged: window.applySystemBars()
    onCurrentPageChanged: window.updateAndroidGestures()
    onWidthChanged: {
        window.applySystemBars()
        window.updateAndroidGestures()
    }
    onHeightChanged: {
        window.applySystemBars()
        window.updateAndroidGestures()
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
            onDeleteCategoryRequested: function(spaceId, currentName) {
                navigationDrawer.close()
                deleteCategoryDialog.spaceId = spaceId
                deleteCategoryDialog.spaceName = currentName
                deleteCategoryDialog.open()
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
                    color: window.accentChrome ? Theme.accent : Theme.surface
                    border.color: window.accentChrome ? Theme.accent : Theme.border
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 18
                        AppButton {
                            iconSource: "icons/menu.png"
                            iconSize: 20
                            variant: window.accentChrome ? "primary" : "ghost"
                            implicitWidth: 42
                            Accessible.name: qsTr("Открыть навигацию")
                            onClicked: navigationDrawer.open()
                        }
                        Text {
                            text: window.pageTitle()
                            color: window.accentChrome ? Theme.accentForeground : Theme.text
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
                        DevicesView {
                            screenActive: window.currentPage === "devices"
                        }
                        SettingsView {
                            onHideToTrayRequested: window.hide()
                            onDeleteAllDataRequested: deleteAllDataDialog.open()
                        }
                        ConflictView {
                            objectName: "conflictView"
                            conflictId: window.selectedConflictId
                            onResolved: {
                                if (window.currentPage === "conflict")
                                    window.closeConflict()
                            }
                            onBackRequested: window.closeConflict()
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

    // Единый верхний слой свайпа (только Android): зона и обработчик одни и те
    // же для открытия и закрытия, поверх контента и открытых панелей. Тапы
    // проходят сквозь него (оверлей и кнопка закрытия работают), вертикальная
    // прокрутка списков не перехватывается (yAxis выключен).
    Item {
        id: swipeOverlay
        objectName: "swipeOverlay"
        parent: window.contentItem
        z: 96
        anchors.fill: parent
        property var swipeTarget: null
        readonly property real touchSlop: Math.round(Theme.swipeSlopDp * navigationDrawer.dpScale)

        DragHandler {
            id: swipeDrag
            objectName: "swipeDrag"
            acceptedDevices: PointerDevice.TouchScreen
            enabled: navigationDrawer.interactive || historyDrawer.interactive
            target: null
            yAxis.enabled: false
            dragThreshold: swipeOverlay.touchSlop
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: {
                if (active) {
                    const dx = centroid.scenePosition.x - centroid.scenePressPosition.x
                    // Если панель движется или уже приоткрыта, перехватываем именно её:
                    // обратный свайп в любой фазе доводки разворачивает её без смены цели.
                    if (historyDrawer.settling || historyDrawer.position > 0)
                        swipeOverlay.swipeTarget = historyDrawer
                    else if (navigationDrawer.settling || navigationDrawer.position > 0)
                        swipeOverlay.swipeTarget = navigationDrawer
                    else if (dx > 0)
                        swipeOverlay.swipeTarget = navigationDrawer.interactive ? navigationDrawer : null
                    else
                        swipeOverlay.swipeTarget = historyDrawer.interactive ? historyDrawer : null
                    if (swipeOverlay.swipeTarget) {
                        // Отсчёт от текущей позиции пальца на момент захвата: порог slop
                        // уже пройден, и повторный учёт scenePressPosition дал бы скачок.
                        swipeOverlay.swipeTarget.beginDrag(centroid.scenePosition.x)
                        swipeOverlay.swipeTarget.updateDrag(centroid.scenePosition.x)
                    }
                } else if (swipeOverlay.swipeTarget) {
                    swipeOverlay.swipeTarget.endDrag(centroid.scenePosition.x, centroid.velocity.x)
                    swipeOverlay.swipeTarget = null
                }
            }
            onTranslationChanged: {
                if (active && swipeOverlay.swipeTarget)
                    swipeOverlay.swipeTarget.updateDrag(centroid.scenePosition.x)
            }
            onCanceled: {
                if (swipeOverlay.swipeTarget) {
                    swipeOverlay.swipeTarget.cancelDrag()
                    swipeOverlay.swipeTarget = null
                }
            }
        }

        // Первый сенсорный контакт включает тач-режим интерфейса.
        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onPressedChanged: {
                if (pressed && Theme.touchPointer === null && point.device !== null
                        && point.device.type === PointerDevice.TouchScreen)
                    Theme.touchPointer = point.device
            }
        }
    }

    // Боковое меню навигации (только Android): свайп слева направо от края или
    // из центра открывает, свайп справа налево закрывает.
    SwipeDrawer {
        id: navigationDrawer
        objectName: "navigationDrawer"
        parent: window.contentItem
        z: 90
        anchors.fill: parent
        edge: Qt.LeftEdge
        builtInGestures: false
        interactive: window.compact && Qt.platform.os === "android"
        onOpenLatchChanged: {
            if (navigationDrawer.openLatch)
                window.clearInputFocus()
            window.updateAndroidGestures()
        }
        onSettlingChanged: window.updateAndroidGestures()

        NavigationPane {
            objectName: "drawerNavigation"
            anchors.fill: parent
            currentPage: window.currentPage
            currentSpaceId: window.selectedSpaceId
            closeVisible: true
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
            onDeleteCategoryRequested: function(spaceId, currentName) {
                navigationDrawer.close()
                deleteCategoryDialog.spaceId = spaceId
                deleteCategoryDialog.spaceName = currentName
                deleteCategoryDialog.open()
            }
            onCloseRequested: navigationDrawer.close()
        }
    }

    // Панель истории (только Android): свайп справа налево от края или из
    // центра при закрытой навигации открывает историю, свайп вправо закрывает.
    SwipeDrawer {
        id: historyDrawer
        objectName: "historyDrawer"
        parent: window.contentItem
        z: 91
        anchors.fill: parent
        edge: Qt.RightEdge
        builtInGestures: false
        drawerWidth: Math.min(window.width * 0.92, Math.round(360 * dpScale))
        interactive: !window.showThirdArea && Qt.platform.os === "android"
            && window.hasHistoryPage
        onOpenLatchChanged: {
            if (historyDrawer.openLatch)
                window.clearInputFocus()
            window.updateAndroidGestures()
        }
        onSettlingChanged: window.updateAndroidGestures()

        HistoryPanel {
            objectName: "drawerHistoryPanel"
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
        objectName: "categoryDialog"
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

    AppDialog {
        id: deleteCategoryDialog
        objectName: "deleteCategoryDialog"
        property string spaceId: ""
        property string spaceName: ""
        title: qsTr("Удалить категорию?")
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: qsTr("Категория «%1» и её задачи будут скрыты как удалённые. Для общей категории удаление синхронизируется с другими устройствами. Это действие не удаляет встроенный ежедневник.")
                    .arg(deleteCategoryDialog.spaceName)
                color: Theme.text
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                AppButton {
                    text: qsTr("Отмена")
                    variant: "ghost"
                    onClicked: deleteCategoryDialog.close()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    text: qsTr("Удалить")
                    variant: "primary"
                    onClicked: deleteCategoryDialog.accept()
                }
            }
        }
        onAccepted: {
            if (appRepository.deleteSpace(spaceId) && window.selectedSpaceId === spaceId)
                window.openSpace(appRepository.diarySpaceId())
        }
    }

    AppDialog {
        id: deleteAllDataDialog
        objectName: "deleteAllDataDialog"
        title: qsTr("Удалить все данные?")
        preferredWidth: 460
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: qsTr("Все записи, задачи, категории и изображения на этом устройстве будут удалены без возможности восстановления. Сопряжённые устройства будут отключены. Настройки приложения сохранятся.")
                color: Theme.text
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Text {
                text: qsTr("Данные на других устройствах не удаляются.")
                color: Theme.dangerText
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                AppButton {
                    text: qsTr("Отмена")
                    variant: "ghost"
                    onClicked: deleteAllDataDialog.close()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    objectName: "confirmDeleteAllDataButton"
                    text: qsTr("Удалить всё")
                    variant: "danger"
                    onClicked: deleteAllDataDialog.accept()
                }
            }
        }
        onAccepted: {
            if (!appRepository.clearAllData())
                return
            window.selectedTaskId = ""
            window.selectedConflictId = ""
            window.selectedSpaceId = appRepository.diarySpaceId()
            window.selectedDate = window.today()
            window.navigate("home")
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
                color: Theme.dangerText
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            AppButton {
                iconSource: "icons/x.png"
                variant: "ghost"
                implicitWidth: 34
                Accessible.name: qsTr("Скрыть ошибку")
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
        if (Qt.platform.os !== "android")
            appRepository.saveWindowSize(window.width, window.height)
        const canHideToTray = Qt.platform.os !== "android"
            && typeof trayIconAvailable !== "undefined" && trayIconAvailable
        if (canHideToTray && appRepository.closeToTray) {
            close.accepted = false
            window.hide()
            return
        }
        searchView.deactivate()
        Qt.inputMethod.hide()
        appRepository.shutdown()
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
    Shortcut {
        sequence: "Escape"
        enabled: navigationDrawer.opened || historyDrawer.opened
        onActivated: window.closeTopDrawer()
    }
    Shortcut {
        sequence: "Back"
        context: Qt.ApplicationShortcut
        onActivated: window.handleBackPressed()
    }
    Connections {
        target: typeof androidGestures !== "undefined" ? androidGestures : null
        function onBackPressed() { window.handleBackPressed() }
    }
}
