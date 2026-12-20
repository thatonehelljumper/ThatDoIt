import QtQuick

Canvas {
    property color color: Theme.accentForeground

    implicitWidth: 16
    implicitHeight: 16
    renderTarget: Canvas.Image

    onColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()

    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        ctx.strokeStyle = color
        ctx.lineWidth = Math.max(1.5, width / 8)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.beginPath()
        ctx.moveTo(width * 0.22, height * 0.54)
        ctx.lineTo(width * 0.42, height * 0.73)
        ctx.lineTo(width * 0.80, height * 0.28)
        ctx.stroke()
    }
}
