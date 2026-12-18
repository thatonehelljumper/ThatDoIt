import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Переиспользуемый выдвижной боковой контейнер с жестом от края экрана.
// Qt.LeftEdge: свайп слева направо открывает, справа налево по панели закрывает.
// Qt.RightEdge: свайп справа налево открывает, слева направо по панели закрывает.
// Содержимое передаётся как default-свойство (contentData).
Item {
    id: root

    property int edge: Qt.LeftEdge
    property bool interactive: true
    // Встроенные краевой и панельный жесты. При едином верхнем слое свайпа
    // (несколько панелей) отключаются, и панель двигается через begin/update/endDrag.
    property bool builtInGestures: true
    property real drawerWidth: Math.min(parent ? parent.width * 0.86 : 300,
        Math.round(310 * root.dpScale))
    property real dragMargin: Math.round(32 * root.dpScale)
    property bool closeButtonVisible: false
    property string title: ""
    property real position: 0
    // Защёлка полностью открытого состояния: не переворачивается посреди жеста,
    // иначе обработчик закрытия отключался бы и рвал захват.
    property bool openLatch: false

    readonly property bool opened: position > 0.999
    readonly property bool settling: settleAnim.running
    readonly property bool gestureActive: edgeDrag.active || panelDrag.active
    readonly property real touchSlop: Math.round(Theme.swipeSlopDp * root.dpScale)

    default property alias contentData: contentHost.data

    signal closed()

    function open() { settleTo(1) }
    function close() { settleTo(0) }
    function toggle() { openLatch ? close() : open() }

    readonly property real dpScale: Screen.pixelDensity * 25.4 / 160
    readonly property int openSign: edge === Qt.LeftEdge ? 1 : -1

    property real dragStartX: 0
    property real dragStartPosition: 0
    property int dragDirection: 1
    property bool dragInProgress: false
    property bool hapticArmed: true

    function beginDrag(sceneX) {
        settleAnim.stop()
        dragStartX = sceneX
        dragStartPosition = position
        dragDirection = position < 0.5 ? 1 : -1
        dragInProgress = true
        hapticArmed = position < Theme.swipeCommitFraction
    }

    function updateDrag(sceneX) {
        const widthPx = Math.max(1.0, drawerWidth)
        let fraction = (sceneX - dragStartX) * openSign / widthPx
        const lo = -dragStartPosition
        const hi = 1.0 - dragStartPosition
        if (fraction < lo)
            fraction = lo - Math.pow(lo - fraction, Theme.swipeRubberExponent)
        else if (fraction > hi)
            fraction = hi + Math.pow(fraction - hi, Theme.swipeRubberExponent)
        position = Math.max(0.0, Math.min(1.0, dragStartPosition + fraction))
        if (position >= Theme.swipeCommitFraction) {
            if (hapticArmed) {
                hapticArmed = false
                if (typeof systemBars !== "undefined" && systemBars)
                    systemBars.hapticTick()
            }
        } else if (position < Theme.swipeCommitFraction - 0.05) {
            hapticArmed = true
        }
    }

    function endDrag(sceneX, velocityX) {
        if (!dragInProgress)
            return
        dragInProgress = false
        const widthPx = Math.max(1.0, drawerWidth)
        // Смещение и скорость проецируем на направление текущего жеста,
        // чтобы флик одинаково работал при открытии и закрытии любой панели.
        const deltaPx = (sceneX - dragStartX) * openSign * dragDirection
        const velocityPx = velocityX * openSign * dragDirection
        const deltaDp = deltaPx / dpScale
        const velocityDp = velocityPx / dpScale
        const committed = deltaPx / widthPx > Theme.swipeCommitFraction
            || (deltaDp > Theme.swipeFlickDistanceDp
                && velocityDp > Theme.swipeFlickVelocityDp)
        settleTo(committed ? (dragDirection > 0 ? 1 : 0) : dragStartPosition)
    }

    function cancelDrag() {
        if (!dragInProgress)
            return
        dragInProgress = false
        settleTo(dragStartPosition)
    }

    function settleTo(target) {
        settleAnim.stop()
        if (position === target) {
            openLatch = target === 1
            return
        }
        settleAnim.to = target
        // Доводка с easing-кривой: 200–300 мс в зависимости от оставшегося пути.
        settleAnim.duration = Math.round(200
            + 100 * Math.min(1.0, Math.abs(target - position)))
        settleAnim.start()
    }

    onPositionChanged: {
        if (position > 0.999)
            openLatch = true
        else if (position < 0.001)
            openLatch = false
    }

    // При повороте экрана или переключении компактного режима не оставляем
    // панель в промежуточном состоянии: открытая остаётся открытой, закрытая —
    // закрытой, при выходе из компактного режима панель убирается.
    onInteractiveChanged: {
        if (!interactive) {
            settleAnim.stop()
            position = 0
            openLatch = false
        }
    }
    onWidthChanged: {
        if (!gestureActive && !settling)
            position = openLatch ? 1 : 0
    }

    NumberAnimation {
        id: settleAnim
        target: root
        property: "position"
        easing.type: Easing.OutCubic
        onStopped: {
            if (root.gestureActive)
                return
            if (to === 1 && root.position > 0.99)
                root.position = 1
            else if (to === 0 && root.position < 0.01)
                root.position = 0
            if (root.position === 0)
                root.closed()
        }
    }

    // Затемнение фона плавно следует за position; тап по оверлею закрывает панель.
    Rectangle {
        id: dimOverlay
        objectName: "swipeDrawerOverlay"
        z: 0
        anchors.fill: parent
        color: "#000000"
        opacity: root.position * Theme.swipeMaxDimOpacity
        visible: root.position > 0.001

        TapHandler {
            enabled: root.position > 0.02
            onTapped: root.close()
        }
    }

    Item {
        id: panel
        objectName: "swipeDrawerPanel"
        z: 1
        width: root.drawerWidth
        height: root.height
        x: root.edge === Qt.LeftEdge
            ? (root.position - 1) * width
            : root.width - root.position * width
        visible: root.position > 0.001
        clip: true

        Rectangle {
            anchors.fill: parent
            color: Theme.sidebar
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            RowLayout {
                visible: root.closeButtonVisible
                Layout.fillWidth: true
                Layout.margins: 10
                spacing: 8

                Text {
                    text: root.title
                    color: Theme.text
                    font.pixelSize: 17
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                AppButton {
                    objectName: "swipeDrawerCloseButton"
                    text: "×"
                    variant: "ghost"
                    implicitWidth: 38
                    Accessible.name: qsTr("Закрыть панель")
                    onClicked: root.close()
                }
            }

            Item {
                id: contentHost
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }

        Rectangle {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            x: root.edge === Qt.LeftEdge ? parent.width - width : 0
            width: Math.max(2, Math.round(2 * Screen.logicalPixelDensity))
            color: Theme.accent
        }

        DragHandler {
            id: panelDrag
            acceptedDevices: PointerDevice.TouchScreen
            enabled: root.interactive && root.builtInGestures && root.openLatch
                && !root.settling && !edgeDrag.active
            target: null
            yAxis.enabled: false
            dragThreshold: root.touchSlop
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: {
                if (active) {
                    root.beginDrag(centroid.scenePressPosition.x)
                    root.updateDrag(centroid.scenePosition.x)
                } else {
                    root.endDrag(centroid.scenePosition.x, centroid.velocity.x)
                }
            }
            onTranslationChanged: {
                if (active)
                    root.updateDrag(centroid.scenePosition.x)
            }
            onCanceled: root.cancelDrag()
        }
    }

    // Краевая зона открытия: вертикальные прокрутки списков под ней не блокируются,
    // жест захватывается только после превышения slop по горизонтали.
    Item {
        id: edgeStrip
        objectName: "swipeDrawerEdgeStrip"
        z: 2
        width: root.dragMargin
        height: parent.height
        x: root.edge === Qt.LeftEdge ? 0 : parent.width - width
        visible: root.interactive && root.builtInGestures && !root.openLatch

        DragHandler {
            id: edgeDrag
            acceptedDevices: PointerDevice.TouchScreen
            enabled: root.interactive && root.builtInGestures && !root.openLatch
                && !root.settling && !panelDrag.active
            target: null
            yAxis.enabled: false
            dragThreshold: root.touchSlop
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: {
                if (active) {
                    root.beginDrag(centroid.scenePressPosition.x)
                    root.updateDrag(centroid.scenePosition.x)
                } else {
                    root.endDrag(centroid.scenePosition.x, centroid.velocity.x)
                }
            }
            onTranslationChanged: {
                if (active)
                    root.updateDrag(centroid.scenePosition.x)
            }
            onCanceled: root.cancelDrag()
        }
    }
}
