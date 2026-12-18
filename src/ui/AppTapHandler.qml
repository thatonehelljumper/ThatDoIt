import QtQuick

// Активация только чистым тапом: если палец в любой момент жеста сместился
// от точки нажатия больше чем на slop px (свайп меню, прокрутка списка),
// срабатывание отменяется — даже если палец вернулся к точке нажатия.
// Смещение считается в координатах сцены, чтобы увод пальца вместе с
// выезжающим меню не маскировался как «чистый тап». Порог применяется
// только к сенсорному экрану: мышь и стилус активируют как раньше.
TapHandler {
    id: handler

    property real slop: Theme.touchSlop
    property real pressSceneX: 0
    property real pressSceneY: 0
    property bool slopExceeded: false

    readonly property real offsetX: point.scenePosition.x - pressSceneX
    readonly property real offsetY: point.scenePosition.y - pressSceneY
    readonly property bool slopApplies: point.device !== null
        && point.device.type === PointerDevice.TouchScreen
    readonly property bool slopViolatedNow: pressed && slopApplies
        && (Math.abs(offsetX) > slop || Math.abs(offsetY) > slop)

    onPressedChanged: {
        if (pressed) {
            pressSceneX = point.scenePosition.x
            pressSceneY = point.scenePosition.y
            slopExceeded = false
        }
    }
    onSlopViolatedNowChanged: {
        if (slopViolatedNow)
            slopExceeded = true
    }
}
