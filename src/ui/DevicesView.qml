import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    readonly property bool compact: width < 640
    property bool screenActive: visible
    property string pairingPeerId: ""
    property string removeDeviceId: ""
    property string removeDeviceName: ""
    readonly property var networkInfoSource: typeof networkInfo !== "undefined" ? networkInfo : null
    readonly property string wifiSsid: networkInfoSource && networkInfoSource.wifiSsid
        ? String(networkInfoSource.wifiSsid).trim() : ""
    readonly property string networkTitle: wifiSsid.length > 0
        ? qsTr("Обнаружено в Wi-Fi «%1»").arg(wifiSsid)
        : qsTr("Обнаружено в локальной сети")

    function refreshNetworkInfo(allowPermissionRequest) {
        if (networkInfoSource && typeof networkInfoSource.refresh === "function")
            networkInfoSource.refresh(allowPermissionRequest)
    }

    onScreenActiveChanged: {
        if (screenActive)
            refreshNetworkInfo(true)
    }
    onNetworkInfoSourceChanged: refreshNetworkInfo(screenActive)
    Component.onCompleted: refreshNetworkInfo(false)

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
                    color: Theme.accentText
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
                            ? qsTr("Получите код и введите его на новом устройстве.")
                            : qsTr("Действует 5 минут. Затем подтвердите запрос здесь.")
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            objectName: "pairingCodeText"
                            visible: appRepository.pairingCode !== ""
                            text: appRepository.pairingCode
                            color: Theme.accentText
                            font.pixelSize: root.compact ? 26 : 32
                            font.bold: true
                            font.letterSpacing: root.compact ? 2 : 4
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
                        objectName: "pairingRequestCard"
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
                objectName: "discoveredHeaderText"
                text: root.networkTitle
                color: Theme.text
                font.pixelSize: 20
                font.bold: true
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Layout.topMargin: 4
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
                            color: modelData.pending ? Theme.accentText : Theme.textMuted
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
        objectName: "pairingDialog"
        title: qsTr("Подключить устройство")
        onOpened: {
            pairingCodeField.updatingCode = true
            pairingCodeField.text = ""
            pairingCodeField.updatingCode = false
            pairingCodeField.cursorPosition = 0
            pairingCodeField.forceActiveFocus()
        }
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                text: qsTr("Введите код в формате 0000-0000.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            AppField {
                id: pairingCodeField
                objectName: "pairingCodeField"
                property bool updatingCode: false
                property int codeCursorRequest: 0

                Layout.fillWidth: true
                placeholderText: "0000-0000"
                inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhNoPredictive

                function cursorAfterDigits(formatted, digitCount) {
                    if (digitCount <= 0) return 0
                    var seen = 0
                    for (var i = 0; i < formatted.length; ++i) {
                        const ch = formatted.charAt(i)
                        if (ch >= "0" && ch <= "9") ++seen
                        if (seen === digitCount)
                            return digitCount === 4 && i + 1 < formatted.length ? i + 2 : i + 1
                    }
                    return formatted.length
                }

                onTextChanged: {
                    if (updatingCode) return
                    ++codeCursorRequest
                    const formatted = appRepository.formatPairingCode(text)
                    if (formatted === text) return
                    const digitsBeforeCursor = text.slice(0, cursorPosition).replace(/[^0-9]/g, "").length
                    const nextCursor = cursorAfterDigits(formatted, Math.min(8, digitsBeforeCursor))
                    const request = codeCursorRequest
                    updatingCode = true
                    text = formatted
                    cursorPosition = nextCursor
                    updatingCode = false
                    Qt.callLater(function() {
                        if (pairingCodeField.codeCursorRequest === request)
                            pairingCodeField.cursorPosition = Math.min(nextCursor, pairingCodeField.text.length)
                    })
                }

                Keys.onPressed: function(event) {
                    // Backspace сразу после тире удаляет цифру перед тире, иначе маска
                    // мгновенно вернула бы тире и ввод бы «залип».
                    if (event.key === Qt.Key_Backspace && cursorPosition === 5
                            && selectionStart === selectionEnd
                            && text.length >= 5 && text.charAt(4) === "-") {
                        const formatted = appRepository.formatPairingCode(text.slice(0, 3) + text.slice(4))
                        ++codeCursorRequest
                        updatingCode = true
                        text = formatted
                        cursorPosition = 3
                        updatingCode = false
                        event.accepted = true
                    }
                }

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
                    objectName: "pairingAcceptButton"
                    text: qsTr("Подключить")
                    variant: "primary"
                    enabled: appRepository.isPairingCodeValid(pairingCodeField.text)
                    onClicked: pairingDialog.accept()
                }
            }
        }
        onAccepted: {
            if (appRepository.isPairingCodeValid(pairingCodeField.text))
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
                text: qsTr("«%1» не сможет подключаться без нового кода. Уже полученные данные на нём сохранятся.").arg(root.removeDeviceName)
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
                    ? qsTr("Общие данные будут заменены данными устройства с кодом: пространств %1, задач %2. Личные категории не изменятся.")
                        .arg(appRepository.diarySnapshotOffer.spaceCount || 0)
                        .arg(appRepository.diarySnapshotOffer.entryCount || 0)
                    : qsTr("Ежедневник будет заменён данными другого устройства (%1 задач). Личные категории не изменятся.")
                        .arg(appRepository.diarySnapshotOffer.entryCount || 0)
                color: Theme.text
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Text {
                text: qsTr("«Да с бэкапом» сначала скопирует текущие задачи в локальную категорию «Бэкап».")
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
