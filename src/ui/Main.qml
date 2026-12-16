import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window

    width: 480
    height: 320
    minimumWidth: 320
    minimumHeight: 240
    visible: true
    title: "ThatDoIt"
    color: "#f5f6f8"

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 360)
        spacing: 12

        Label {
            text: "ThatDoIt"
            color: "#20242c"
            font.pixelSize: 32
            font.bold: true
            Layout.fillWidth: true
        }

        Label {
            text: qsTr("Ежедневник и задачник")
            color: "#4c5565"
            font.pixelSize: 18
            wrapMode: Label.Wrap
            Layout.fillWidth: true
        }

        Label {
            text: qsTr("Локально на ваших устройствах")
            color: "#737d8e"
            font.pixelSize: 13
            wrapMode: Label.Wrap
            Layout.fillWidth: true
        }
    }
}
