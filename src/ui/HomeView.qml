import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    readonly property int pageMargin: width < 600 ? 16 : 24

    property var upcomingModel: {
        appRepository.revision
        return appRepository.upcoming(Qt.formatDate(new Date(), "yyyy-MM-dd"), 6)
    }
    property var todaySummary: {
        appRepository.revision
        var result = {total: 0, completed: 0}
        var spaces = appRepository.spaces()
        var today = Qt.formatDate(new Date(), "yyyy-MM-dd")
        for (var i = 0; i < spaces.length; ++i) {
            var value = appRepository.daySummary(spaces[i].id, today)
            result.total += value.total
            result.completed += value.completed
        }
        return result
    }

    signal todayRequested()
    signal quickTaskRequested()
    signal entryRequested(var entryData)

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
            spacing: 22

            Text {
                text: qsTr("С чего начнём?")
                color: Theme.text
                font.pixelSize: 30
                font.bold: true
            }

            Rectangle {
                id: summaryCard
                objectName: "homeSummaryCard"
                Layout.fillWidth: true
                implicitHeight: summaryColumn.implicitHeight + 36
                radius: Theme.radiusLarge
                color: Theme.window
                border.width: 1
                border.color: Theme.crystalBorder
                clip: true

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: Math.max(0, summaryCard.radius - 1)
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: Theme.crystalGlow }
                        GradientStop { position: 0.72; color: Theme.withAlpha(Theme.accent, 0) }
                        GradientStop { position: 1.0; color: Theme.crystalGlow }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: Math.max(0, summaryCard.radius - 1)
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: Theme.crystalSurface }
                        GradientStop { position: 1.0; color: Theme.crystalSurfaceEnd }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 1
                    radius: Math.max(0, summaryCard.radius - 1)
                    height: Math.min(30, summaryCard.height / 3)
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: Theme.crystalHighlight }
                        GradientStop { position: 0.35; color: Theme.crystalSheen }
                        GradientStop { position: 1.0; color: Theme.withAlpha("#ffffff", 0) }
                    }
                }

                ColumnLayout {
                    id: summaryColumn
                    anchors.fill: parent
                    anchors.margins: summaryCard.width < 380 ? 14 : 18
                    spacing: 14

                    GridLayout {
                        id: summaryGrid
                        Layout.fillWidth: true
                        columns: summaryGrid.width >= 430 ? 2 : 1
                        columnSpacing: 18
                        rowSpacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Text {
                                text: qsTr("Сегодня")
                                color: Theme.textMuted
                                font.pixelSize: 13
                            }
                            Text {
                                text: qsTr("Выполнено %1 из %2").arg(root.todaySummary.completed).arg(root.todaySummary.total)
                                color: Theme.text
                                font.pixelSize: 24
                                font.bold: true
                            }
                            Text {
                                text: root.todaySummary.total === root.todaySummary.completed && root.todaySummary.total > 0
                                    ? qsTr("Все задачи выполнены!")
                                    : qsTr("По одному пункту за раз.")
                                color: Theme.textMuted
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                        AppButton {
                            objectName: "homeDiaryButton"
                            text: qsTr("Ежедневник")
                            variant: "primary"
                            onClicked: root.todayRequested()
                            Layout.alignment: summaryGrid.width >= 430
                                ? Qt.AlignVCenter | Qt.AlignRight
                                : Qt.AlignVCenter | Qt.AlignLeft
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: qsTr("Ближайшие задачи")
                    color: Theme.text
                    font.pixelSize: 20
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
                AppButton {
                    text: qsTr("+ Добавить задачу")
                    variant: "primary"
                    onClicked: root.quickTaskRequested()
                }
            }

            Rectangle {
                visible: root.upcomingModel.length === 0
                Layout.fillWidth: true
                height: 120
                radius: Theme.radius
                color: Theme.surface
                border.color: Theme.border
                Text {
                    anchors.centerIn: parent
                    text: qsTr("Невыполненных задач нет.")
                    color: Theme.textMuted
                }
            }

            Repeater {
                model: root.upcomingModel
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: upcomingRow.implicitHeight + 20
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.border

                    RowLayout {
                        id: upcomingRow
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 12
                        Rectangle {
                            width: 6
                            Layout.fillHeight: true
                            radius: 3
                            color: modelData.kind === "task" ? Theme.accent : Theme.success
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Text {
                                text: modelData.text
                                color: Theme.text
                                font.pixelSize: 15
                                font.bold: modelData.kind === "task"
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: appRepository.spaceName(modelData.spaceId) + " · " +
                                    appRepository.formatDateShort(modelData.date) +
                                    (modelData.time ? " · " + modelData.time : "")
                                color: Theme.textMuted
                                font.pixelSize: 12
                            }
                        }
                        AppButton {
                            text: qsTr("Открыть")
                            variant: "ghost"
                            onClicked: root.entryRequested(modelData)
                        }
                    }
                }
            }
        }
    }
}
