import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    readonly property bool compact: width < 640
    property string pairingPeerId: ""
    property string removeDeviceId: ""
    property string removeDeviceName: ""

    AppFlickable {
        id: contentFlickable
        objectName: "devicesFlickable"
        anchors.fill: parent
        contentHeight: content.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: content
            x: root.compact ? 16 : 24
            y: root.compact ? 16 : 24
            width: parent.width - x * 2
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: qsTr("Устройства")
                    color: Theme.text
                    font.pixelSize: 28
                    font.bold: true
                    Layout.fillWidth: true
                }
                AppButton {
                    text: qsTr("Синхронизировать все")
                    enabled: appRepository.networkRunning
                    onClicked: appRepository.synchronizeAll()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: statusText.implicitHeight + 24
                radius: Theme.radius
                color: appRepository.synchronizing ? Theme.accentSoft : Theme.surfaceMuted
                border.color: Theme.border
                Text {
                    id: statusText
                    anchors.fill: parent
                    anchors.margins: 12
                    text: appRepository.syncStatus
                    color: Theme.accent
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: pairingLayout.implicitHeight + 28
                radius: Theme.radius
                color: Theme.surface
                border.color: Theme.border
                ColumnLayout {
                    id: pairingLayout
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10
                    Text {
                        text: qsTr("Сопряжение нового устройства")
                        color: Theme.text
                        font.pixelSize: 18
                        font.bold: true
                    }
                    Text {
                        text: appRepository.pairingCode === ""
                            ? qsTr("На этом устройстве получите код, затем выберите его в списке обнаруженных устройств на новом устройстве и введите код.")
                            : qsTr("Введите этот код на новом устройстве в течение пяти минут. После проверки кода подтвердите запрос здесь.")
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            visible: appRepository.pairingCode !== ""
                            text: appRepository.pairingCode
                            color: Theme.accent
                            font.pixelSize: 32
                            font.bold: true
                            font.letterSpacing: 5
                            Layout.fillWidth: true
                        }
                        AppButton {
                            text: appRepository.pairingCode === "" ? qsTr("Получить код сопряжения") : qsTr("Отменить")
                            variant: appRepository.pairingCode === "" ? "primary" : "secondary"
                            enabled: appRepository.networkRunning
                            Layout.fillWidth: appRepository.pairingCode === ""
                            onClicked: appRepository.pairingCode === ""
                                ? appRepository.beginPairing() : appRepository.cancelPairing()
                        }
                    }
                }
            }

            ColumnLayout {
                visible: appRepository.pairingRequests.length > 0
                Layout.fillWidth: true
                spacing: 10
                Text {
                    text: qsTr("Запросы на подключение")
                    color: Theme.text
                    font.pixelSize: 20
                    font.bold: true
                }
                Repeater {
                    model: appRepository.pairingRequests
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: requestLayout.implicitHeight + 28
                        radius: Theme.radius
                        color: Theme.accentSoft
                        border.color: Theme.accent
                        ColumnLayout {
                            id: requestLayout
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 8
                            Text {
                                text: qsTr("%1 · %2").arg(modelData.name).arg(modelData.address)
                                color: Theme.text
                                font.pixelSize: 16
                                font.bold: true
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                            Text {
                                text: qsTr("Запрос: %1").arg(modelData.requestedAt)
                                color: Theme.textMuted
                                font.pixelSize: 12
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                AppButton {
                                    text: qsTr("Подтвердить")
                                    Layout.fillWidth: true
                                    onClicked: appRepository.confirmPairing(modelData.id, true)
                                }
                                AppButton {
                                    text: qsTr("Отклонить")
                                    variant: "ghost"
                                    Layout.fillWidth: true
                                    onClicked: appRepository.confirmPairing(modelData.id, false)
                                }
                            }
                        }
                    }
                }
            }

            Text {
                text: qsTr("Обнаружено в локальной сети")
                color: Theme.text
                font.pixelSize: 20
                font.bold: true
                Layout.topMargin: 4
            }
            Text {
                visible: appRepository.discoveredDevices.length === 0
                text: qsTr("Доступных узлов пока нет. Запустите ThatDoIt на другом устройстве в той же сети.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Repeater {
                model: appRepository.discoveredDevices
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: discoveredLayout.implicitHeight + 24
                    radius: Theme.radius
                    color: Theme.surfaceMuted
                    border.color: Theme.border
                    RowLayout {
                        id: discoveredLayout
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Text {
                                text: modelData.name
                                color: Theme.text
                                font.bold: true
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: modelData.address
                                color: Theme.textMuted
                                font.pixelSize: 12
                            }
                        }
                        AppButton {
                            visible: !modelData.paired
                            text: qsTr("Ввести код")
                            enabled: modelData.pairingAvailable
                            onClicked: {
                                root.pairingPeerId = modelData.id
                                pairingDialog.open()
                            }
                        }
                        AppButton {
                            visible: modelData.paired
                            text: qsTr("Синхронизировать")
                            onClicked: appRepository.synchronizeDevice(modelData.id)
                        }
                    }
                }
            }

            Text {
                text: qsTr("Мои устройства")
                color: Theme.text
                font.pixelSize: 20
                font.bold: true
                Layout.topMargin: 4
            }
            Repeater {
                model: appRepository.devices
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: card.implicitHeight + 28
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.border
                    ColumnLayout {
                        id: card
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 9
                        AppField {
                            text: modelData.name
                            readOnly: !modelData.current
                            Layout.fillWidth: true
                            Accessible.name: modelData.current
                                ? qsTr("Название этого устройства")
                                : qsTr("Название устройства задаётся на нём самом")
                            onEditingFinished: {
                                if (text !== modelData.name)
                                    appRepository.renameDevice(modelData.id, text)
                            }
                        }
                        Text {
                            text: modelData.platform + (modelData.current ? qsTr(" · текущее устройство") : "")
                            color: Theme.textMuted
                            font.pixelSize: 12
                        }
                        Text {
                            text: modelData.state
                            color: modelData.available ? Theme.success : Theme.textMuted
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: !modelData.current
                            text: qsTr("Последняя доступность: %1").arg(modelData.lastSeen)
                            color: Theme.textMuted
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: !modelData.current
                            text: qsTr("Последняя синхронизация: %1").arg(modelData.lastSync)
                            color: Theme.textMuted
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Text {
                            text: modelData.pendingText
                            color: modelData.pending ? Theme.accent : Theme.textMuted
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        RowLayout {
                            visible: !modelData.current
                            Layout.fillWidth: true
                            AppButton {
                                text: modelData.active ? qsTr("Передача…") : qsTr("Синхронизировать")
                                enabled: modelData.available && !modelData.active
                                Layout.fillWidth: true
                                onClicked: appRepository.synchronizeDevice(modelData.id)
                            }
                            AppButton {
                                text: qsTr("Отозвать")
                                variant: "ghost"
                                Layout.fillWidth: true
                                onClicked: {
                                    root.removeDeviceId = modelData.id
                                    root.removeDeviceName = modelData.name
                                    removeDialog.open()
                                }
                            }
                        }
                        AppButton {
                            visible: !modelData.current
                            text: qsTr("Принять изменения…")
                            variant: "ghost"
                            enabled: modelData.available && !modelData.active
                            Layout.fillWidth: true
                            onClicked: appRepository.requestDiarySnapshot(modelData.id)
                        }
                    }
                }
            }
        }
    }

    AppDialog {
        id: pairingDialog
        title: qsTr("Подключить устройство")
        onOpened: {
            pairingCodeField.text = ""
            pairingCodeField.forceActiveFocus()
        }
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: qsTr("Введите восьмизначный код, показанный на другом устройстве.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            AppField {
                id: pairingCodeField
                Layout.fillWidth: true
                placeholderText: "00000000"
                inputMethodHints: Qt.ImhDigitsOnly
                validator: RegularExpressionValidator { regularExpression: /[0-9]{0,8}/ }
                onAccepted: acceptButton.clicked()
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                AppButton {
                    text: qsTr("Отмена")
                    variant: "ghost"
                    onClicked: pairingDialog.close()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    id: acceptButton
                    text: qsTr("Подключить")
                    variant: "primary"
                    enabled: pairingCodeField.text.length === 8
                    onClicked: pairingDialog.accept()
                }
            }
        }
        onAccepted: {
            if (pairingCodeField.text.length === 8)
                appRepository.requestPairing(root.pairingPeerId, pairingCodeField.text)
        }
    }

    AppDialog {
        id: removeDialog
        title: qsTr("Отозвать и удалить устройство?")
        onAccepted: appRepository.removeDevice(root.removeDeviceId)
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: qsTr("%1 исчезнет из списка «Мои устройства» и не сможет подключаться без нового сопряжения. Подключить его заново можно будет по коду. Уже полученные этим устройством копии данных останутся на нём.").arg(root.removeDeviceName)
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
                    onClicked: removeDialog.close()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    text: qsTr("Отозвать и удалить")
                    variant: "danger"
                    onClicked: removeDialog.accept()
                }
            }
        }
    }

    Connections {
        target: appRepository
        function onDiarySnapshotOfferChanged() {
            if (Object.keys(appRepository.diarySnapshotOffer).length > 0)
                snapshotDialog.open()
            else
                snapshotDialog.close()
        }
    }

    AppDialog {
        id: snapshotDialog
        objectName: "diarySnapshotDialog"
        title: appRepository.diarySnapshotOffer.pairing
            ? qsTr("Принять общие данные устройства «%1»?").arg(appRepository.diarySnapshotOffer.deviceName || "")
            : qsTr("Принять изменения устройства «%1»?").arg(appRepository.diarySnapshotOffer.deviceName || "")
        onClosed: {
            if (Object.keys(appRepository.diarySnapshotOffer).length > 0)
                appRepository.cancelDiarySnapshot()
        }
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: appRepository.diarySnapshotOffer.pairing
                    ? qsTr("Ежедневник и все общие категории на этом устройстве будут заменены состоянием устройства, показавшего код. Получено пространств: %1, записей: %2. Личные категории и их вложения не изменятся.")
                        .arg(appRepository.diarySnapshotOffer.spaceCount || 0)
                        .arg(appRepository.diarySnapshotOffer.entryCount || 0)
                    : qsTr("Локальные записи общего ежедневника будут заменены состоянием другого устройства. Получено записей: %1. Личные категории не изменятся.")
                        .arg(appRepository.diarySnapshotOffer.entryCount || 0)
                color: Theme.text
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Text {
                text: appRepository.diarySnapshotOffer.pairing
                    ? qsTr("«Да с бэкапом» сначала скопирует текущие общие записи с иерархией, вложениями, датами и отметками выполнения в локальные категории «Бэкап». Существующие бэкапы сохраняются.")
                    : qsTr("«Да с бэкапом» сначала скопирует текущие записи с подпунктами, датами и отметками выполнения в локальную категорию «Бэкап». Существующие бэкапы сохраняются.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                AppButton {
                    text: qsTr("Нет")
                    variant: "ghost"
                    Layout.fillWidth: true
                    onClicked: {
                        appRepository.cancelDiarySnapshot()
                        snapshotDialog.close()
                    }
                }
                AppButton {
                    text: qsTr("Да")
                    variant: "primary"
                    Layout.fillWidth: true
                    onClicked: {
                        if (appRepository.acceptDiarySnapshot(false))
                            snapshotDialog.close()
                    }
                }
                AppButton {
                    text: qsTr("Да с бэкапом")
                    variant: "primary"
                    Layout.fillWidth: true
                    onClicked: {
                        if (appRepository.acceptDiarySnapshot(true))
                            snapshotDialog.close()
                    }
                }
            }
        }
    }
}
