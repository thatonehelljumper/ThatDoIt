import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property string currentPage: "home"
    property string currentSpaceId: ""
    property bool closeVisible: false
    property var spacesModel: {
        appRepository.revision
        return appRepository.spaces()
    }

    signal navigateRequested(string page)
    signal spaceRequested(string spaceId)
    signal createCategoryRequested()
    signal renameCategoryRequested(string spaceId, string currentName)
    signal deleteCategoryRequested(string spaceId, string currentName)
    signal closeRequested()

    color: Theme.sidebar
    implicitWidth: 232

    // Всё меню — единый прокручиваемый список: при малой высоте окна
    // (или большом числе категорий) нижние пункты достижны прокруткой.
    // На высоком экране отступ-заполнитель растягивается, и подвал остаётся
    // прижатым к низу панели.
    AppFlickable {
        id: menuScroll
        objectName: "menuScroll"
        anchors.fill: parent
        anchors.margins: 14
        contentHeight: menuColumn.height
        ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: menuColumn
            objectName: "menuColumn"
            width: menuScroll.width
            height: Math.max(implicitHeight, menuScroll.height)
            spacing: 6

            RowLayout {
                spacing: 10
                Layout.bottomMargin: 18
                Layout.fillWidth: true

                Rectangle {
                    width: 34
                    height: 34
                    radius: 10
                    color: Theme.accent
                    Image {
                        anchors.centerIn: parent
                        source: "icons/atom.png"
                        width: 30
                        height: 30
                        sourceSize: Qt.size(60, 60)
                    }
                }
                Text {
                    text: "ThatDoIt"
                    color: Theme.text
                    font.pixelSize: 21
                    font.bold: true
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    objectName: "navigationCloseButton"
                    visible: root.closeVisible
                    iconSource: "icons/x.png"
                    variant: "ghost"
                    implicitWidth: 36
                    Accessible.name: qsTr("Закрыть меню")
                    onClicked: root.closeRequested()
                }
            }

            AppButton {
                text: qsTr("Главная")
                selected: root.currentPage === "home"
                variant: "ghost"
                alignLeft: true
                Layout.fillWidth: true
                onClicked: root.navigateRequested("home")
            }
            AppButton {
                objectName: "notificationsMenuButton"
                text: appRepository.unreadNotifications > 0
                    ? qsTr("Уведомления  ·  %1").arg(appRepository.unreadNotifications)
                    : qsTr("Уведомления")
                selected: root.currentPage === "notifications"
                variant: "ghost"
                alignLeft: true
                Layout.fillWidth: true
                onClicked: root.navigateRequested("notifications")
            }
            AppButton {
                text: qsTr("Поиск")
                selected: root.currentPage === "search"
                variant: "ghost"
                alignLeft: true
                Layout.fillWidth: true
                onClicked: root.navigateRequested("search")
            }

            Item { height: 8 }

            AppButton {
                text: qsTr("Ежедневник")
                selected: root.currentPage === "diary"
                variant: "ghost"
                alignLeft: true
                Layout.fillWidth: true
                onClicked: root.spaceRequested(appRepository.diarySpaceId())
            }
            AppButton {
                text: qsTr("Планировщик")
                selected: root.currentPage === "planner"
                variant: "ghost"
                alignLeft: true
                Layout.fillWidth: true
                onClicked: root.navigateRequested("planner")
            }

            RowLayout {
                Layout.topMargin: 14
                Layout.fillWidth: true
                Text {
                    text: qsTr("КАТЕГОРИИ")
                    color: Theme.textMuted
                    font.pixelSize: 11
                    font.bold: true
                    Layout.fillWidth: true
                }
                AppButton {
                    iconSource: "icons/plus.png"
                    variant: "ghost"
                    implicitWidth: 34
                    implicitHeight: 32
                    Accessible.name: qsTr("Создать категорию")
                    ToolTip.text: Accessible.name
                    ToolTip.visible: pointerHovered
                    onClicked: root.createCategoryRequested()
                }
            }

            ColumnLayout {
                id: categoryColumn
                Layout.fillWidth: true
                spacing: 3

                Repeater {
                    model: root.spacesModel
                    delegate: RowLayout {
                        required property var modelData
                        visible: modelData.kind === "category"
                        width: categoryColumn.width
                        spacing: 0

                        AppButton {
                            text: modelData.name
                            variant: "ghost"
                            alignLeft: true
                            selected: root.currentSpaceId === modelData.id && root.currentPage === "category"
                            Layout.fillWidth: true
                            onClicked: root.spaceRequested(modelData.id)
                        }
                        AppButton {
                            iconSource: "icons/edit.png"
                            variant: "ghost"
                            implicitWidth: 32
                            implicitHeight: 32
                            Accessible.name: qsTr("Переименовать %1").arg(modelData.name)
                            ToolTip.text: Accessible.name
                            ToolTip.visible: pointerHovered
                            onClicked: root.renameCategoryRequested(modelData.id, modelData.name)
                        }
                        AppButton {
                            objectName: "deleteCategoryButton"
                            iconSource: "icons/x.png"
                            variant: "ghost"
                            implicitWidth: 32
                            implicitHeight: 32
                            Accessible.name: qsTr("Удалить %1").arg(modelData.name)
                            ToolTip.text: Accessible.name
                            ToolTip.visible: pointerHovered
                            onClicked: root.deleteCategoryRequested(modelData.id, modelData.name)
                        }
                    }
                }
            }

            Item { Layout.fillHeight: true; Layout.minimumHeight: 12 }

            Rectangle { height: 1; color: Theme.border; Layout.fillWidth: true }

            AppButton {
                text: qsTr("Устройства")
                selected: root.currentPage === "devices"
                variant: "ghost"
                alignLeft: true
                Layout.fillWidth: true
                onClicked: root.navigateRequested("devices")
            }
            AppButton {
                text: qsTr("Настройки")
                selected: root.currentPage === "settings"
                variant: "ghost"
                alignLeft: true
                Layout.fillWidth: true
                onClicked: root.navigateRequested("settings")
            }
        }
    }
}
