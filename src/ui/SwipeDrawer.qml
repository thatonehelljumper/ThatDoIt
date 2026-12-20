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
    readonly property bool gestureActive: dragInProgress || edgeDrag.active || panelDrag.active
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
    property bool suppressingSettleStop: false

    function stopSettle() {
        if (!settleAnim.running)
            return
        suppressingSettleStop = true
        settleAnim.stop()
        suppressingSettleStop = false
    }

    function beginDrag(sceneX) {
        dragInProgress = true
        stopSettle()
        dragStartX = sceneX
        dragStartPosition = position
        dragDirection = position < 0.5 ? 1 : -1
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
        // Направление считаем по фактическому смещению и скорости этого жеста,
        // а не по позиции в момент захвата: при реверсе посреди доводки панель
        // едет туда, куда потянули (или бросили) палец, без отскока назад.
        const movePx = (sceneX - dragStartX) * openSign
        const velocityPx = velocityX * openSign
        const deltaDp = movePx / dpScale
        const velocityDp = velocityPx / dpScale
        const flickMinDp = Theme.swipeFlickDistanceDp * 0.2
        let target
        if (deltaDp > flickMinDp && velocityDp > Theme.swipeFlickVelocityDp)
            target = 1
        else if (deltaDp < -flickMinDp && velocityDp < -Theme.swipeFlickVelocityDp)
            target = 0
        else
            // Проекция движения на 150 мс вперёд с учётом скорости отпускания:
            // продолжает намерение даже при остановке пальца в середине панели.
            target = (position + (velocityPx / widthPx) * 0.15) >= 0.5 ? 1 : 0
        settleTo(target)
    }

    function cancelDrag() {
        if (!dragInProgress)
            return
        dragInProgress = false
        settleTo(dragStartPosition)
    }

    function settleTo(target) {
        stopSettle()
        if (position === target) {
            openLatch = target === 1
            return
        }
        settleAnim.to = target
        const span = Math.max(1, Theme.swipeSettleMaxDuration - Theme.swipeSettleDuration)
        settleAnim.duration = Math.round(Theme.swipeSettleDuration
            + span * Math.min(1.0, Math.abs(target - position)))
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
            if (root.suppressingSettleStop || root.gestureActive)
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
                    iconSource: "icons/x.png"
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
                && !edgeDrag.active
            target: null
            yAxis.enabled: false
            dragThreshold: root.touchSlop
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: {
                if (active) {
                    root.beginDrag(centroid.scenePosition.x)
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
                && !panelDrag.active
            target: null
            yAxis.enabled: false
            dragThreshold: root.touchSlop
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: {
                if (active) {
                    root.beginDrag(centroid.scenePosition.x)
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
