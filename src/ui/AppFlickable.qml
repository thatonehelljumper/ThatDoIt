import QtQuick
import QtQuick.Controls

Flickable {
    id: control

    contentWidth: width
    flickableDirection: Flickable.VerticalFlick
    boundsBehavior: Flickable.StopAtBounds
    clip: true

    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        orientation: Qt.Vertical
        target: null
        onWheel: function(event) {
            var delta = event.pixelDelta.y !== 0
                ? event.pixelDelta.y : event.angleDelta.y * 0.4
            if (event.inverted)
                delta = -delta
            if (delta === 0) {
                event.accepted = false
                return
            }
            var maximumY = Math.max(0, control.contentHeight - control.height)
            control.contentY = Math.max(0, Math.min(maximumY, control.contentY - delta))
            event.accepted = true
        }
    }
}
