import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    width: 620
    height: 440
    minimumWidth: 480
    minimumHeight: 380
    visible: true
    title: qsTr("ThatDoIt — тестовое приложение")
    color: "#f3f5f9"

    property int counter: 0

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 32
        spacing: 22

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: "ThatDoIt"
                color: "#2563eb"
                font.pixelSize: 18
                font.bold: true
            }

            Label {
                text: qsTr("Тестовое приложение готово")
                color: "#172033"
                font.pixelSize: 28
                font.bold: true
                wrapMode: Label.Wrap
                Layout.fillWidth: true
            }

            Label {
                text: qsTr("C++ и Qt Quick успешно работают на этом ПК")
                color: "#64748b"
                font.pixelSize: 15
                wrapMode: Label.Wrap
                Layout.fillWidth: true
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 16
            color: "white"
            border.color: "#e2e8f0"

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 360)
                spacing: 18

                Label {
                    text: qsTr("Проверка взаимодействия")
                    color: "#334155"
                    font.pixelSize: 17
                    font.bold: true
                    Layout.alignment: Qt.AlignHCenter
                }

                Label {
                    text: window.counter
                    color: "#2563eb"
                    font.pixelSize: 52
                    font.bold: true
                    Layout.alignment: Qt.AlignHCenter
                }

                Button {
                    text: qsTr("Нажми меня")
                    highlighted: true
                    font.pixelSize: 16
                    padding: 14
                    Layout.fillWidth: true
                    onClicked: window.counter += 1
                }

                Label {
                    text: qsTr("Каждое нажатие увеличивает счётчик")
                    color: "#64748b"
                    font.pixelSize: 13
                    horizontalAlignment: Label.AlignHCenter
                    wrapMode: Label.Wrap
                    Layout.fillWidth: true
                }
            }
        }

        Label {
            text: qsTr("Qt %1 · %2").arg(qtVersion).arg(systemDescription)
            color: "#8290a6"
            font.pixelSize: 12
            elide: Label.ElideRight
            Layout.fillWidth: true
        }
    }
}
