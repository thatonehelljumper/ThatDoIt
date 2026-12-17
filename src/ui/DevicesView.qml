import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    readonly property bool compact: width < 640
    property string pairingPeerId: ""
    property string revokeDeviceId: ""
    property string revokeDeviceName: ""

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
                                text: modelData.revoked ? qsTr("Доступ отозван") : modelData.address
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
                            visible: modelData.paired && !modelData.revoked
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
                    border.color: modelData.revoked ? Theme.danger : Theme.border
                    ColumnLayout {
                        id: card
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 9
                        AppField {
                            text: modelData.name
                            enabled: !modelData.revoked
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Название устройства")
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
                            color: modelData.revoked ? Theme.danger : modelData.available ? Theme.success : Theme.textMuted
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
                                enabled: modelData.available && !modelData.active && !modelData.revoked
                                Layout.fillWidth: true
                                onClicked: appRepository.synchronizeDevice(modelData.id)
                            }
                            AppButton {
                                text: modelData.revoked ? qsTr("Доступ отозван") : qsTr("Отозвать")
                                variant: "ghost"
                                enabled: !modelData.revoked
                                Layout.fillWidth: true
                                onClicked: {
                                    root.revokeDeviceId = modelData.id
                                    root.revokeDeviceName = modelData.name
                                    revokeDialog.open()
                                }
                            }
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
        id: revokeDialog
        title: qsTr("Отозвать доступ?")
        onAccepted: appRepository.revokeDevice(root.revokeDeviceId)
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: qsTr("%1 не сможет начать новые сеансы синхронизации. Копии данных, уже полученные этим устройством, останутся на нём.").arg(root.revokeDeviceName)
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
                    onClicked: revokeDialog.close()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    text: qsTr("Отозвать")
                    variant: "danger"
                    onClicked: revokeDialog.accept()
                }
            }
        }
    }
}
