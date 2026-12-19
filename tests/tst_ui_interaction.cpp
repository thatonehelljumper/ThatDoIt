#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"
#include "platform/AndroidGestures.h"
#include "platform/InputFocusFilter.h"
#include "platform/SystemBars.h"

#include <QGuiApplication>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

#include <memory>

// QPA-заголовки не входят в бинарную поставку Qt для Windows, поэтому
// объявляем экспортированную функцию регистрации устройств ввода явно:
// без регистрации QWindowSystemInterface отбрасывает тестовые тач-события.
QT_BEGIN_NAMESPACE
class QWindowSystemInterface {
public:
    static void registerInputDevice(const QInputDevice *device);
};
QT_END_NAMESPACE

using namespace ThatDoIt;

class UiInteractionTest final : public QObject
{
    Q_OBJECT

    QTemporaryDir m_settingsDirectory;
    std::unique_ptr<MockAppRepository> m_repository;
    std::unique_ptr<RepositoryAdapter> m_adapter;
    std::unique_ptr<SystemBars> m_systemBars;
    std::unique_ptr<AndroidGestures> m_androidGestures;
    std::unique_ptr<InputFocusFilter> m_inputFocusFilter;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QPointingDevice m_touchScreen{
        QStringLiteral("test-touchscreen"), 1001, QInputDevice::DeviceType::TouchScreen,
        QPointingDevice::PointerType::Finger,
        QInputDevice::Capabilities(QInputDevice::Capability::Position), 10, 0};
    QPointingDevice m_touchPad{
        QStringLiteral("test-touchpad"), 1002, QInputDevice::DeviceType::TouchPad,
        QPointingDevice::PointerType::Finger,
        QInputDevice::Capabilities(QInputDevice::Capability::Position
            | QInputDevice::Capability::PixelScroll | QInputDevice::Capability::Scroll), 10, 0};

    static QPoint centerOf(QQuickItem *item)
    {
        return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    }

    static void dragMouse(QQuickWindow *window, const QPoint &start, const QPoint &end)
    {
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        for (int step = 1; step <= 6; ++step) {
            const QPoint point = start + (end - start) * step / 6;
            QTest::mouseMove(window, point);
            QTest::qWait(20);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
    }

    void dragTouch(QQuickWindow *window, const QPoint &start, const QPoint &end)
    {
        auto sequence = QTest::touchEvent(window, &m_touchScreen, false);
        sequence.press(0, start);
        sequence.commit();
        for (int step = 1; step <= 6; ++step) {
            const QPoint point = start + (end - start) * step / 6;
            sequence.move(0, point);
            sequence.commit();
            QTest::qWait(20);
        }
        sequence.release(0, end);
        sequence.commit();
    }

    void loadMain()
    {
        m_repository = std::make_unique<MockAppRepository>();
        m_adapter = std::make_unique<RepositoryAdapter>(
            m_repository.get(), QStringLiteral("test"), nullptr, nullptr, false);
        m_systemBars = std::make_unique<SystemBars>();
        m_androidGestures = std::make_unique<AndroidGestures>();
        m_inputFocusFilter = std::make_unique<InputFocusFilter>();
        QGuiApplication::instance()->installEventFilter(m_inputFocusFilter.get());
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_engine->rootContext()->setContextProperty(QStringLiteral("appRepository"), m_adapter.get());
        m_engine->rootContext()->setContextProperty(QStringLiteral("systemBars"), m_systemBars.get());
        m_engine->rootContext()->setContextProperty(QStringLiteral("androidGestures"), m_androidGestures.get());
        m_engine->load(QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/Main.qml")));
        QVERIFY(!m_engine->rootObjects().isEmpty());
        m_window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().constFirst());
        QVERIFY(m_window != nullptr);
        m_window->setProperty("minimumHeight", 240);
        m_window->resize(500, 650);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

    // Первое касание включает тач-режим (обнаружение сенсорного экрана).
    void discoverTouchScreen(const QPoint &at)
    {
        auto sequence = QTest::touchEvent(m_window, &m_touchScreen, false);
        sequence.press(0, at);
        sequence.commit();
        QTest::qWait(30);
        sequence.release(0, at);
        sequence.commit();
    }

private slots:
    // Регрессионная проверка доставки QTest-тача: сенсорное устройство
    // регистрируется в initTestCase, иначе QWindowSystemInterface молча
    // отбрасывает события и все тач-сценарии проверяют пустоту.
    void touchDeliveryAndDrawerFollowProbe()
    {
        QQmlApplicationEngine engine;
        engine.loadData(R"QML(
import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id: w
    width: 400
    height: 400
    visible: true
    property int taps: 0
    Rectangle { anchors.fill: parent }
    TapHandler { onTapped: w.taps++ }
    Drawer {
        id: drawer
        objectName: "probeDrawer"
        width: 300
        height: w.height
        interactive: true
        dragMargin: 24
        Rectangle { anchors.fill: parent }
    }
}
)QML", QUrl(QStringLiteral("qrc:/probe.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        dragTouch(window, QPoint(20, 200), QPoint(20, 200));
        QTest::qWait(100);
        QCOMPARE(window->property("taps").toInt(), 1);

        auto *drawer = window->findChild<QObject *>(QStringLiteral("probeDrawer"));
        QVERIFY(drawer != nullptr);
        auto sequence = QTest::touchEvent(window, &m_touchScreen, false);
        sequence.press(0, QPoint(20, 200));
        sequence.commit();
        QTest::qWait(30);
        qreal tracked = 0.0;
        for (int x = 40; x <= 150; x += 22) {
            sequence.move(0, QPoint(x, 200));
            sequence.commit();
            QTest::qWait(20);
            tracked = qMax(tracked, drawer->property("position").toReal());
        }
        sequence.release(0, QPoint(150, 200));
        sequence.commit();
        QTest::qWait(400);
        QVERIFY(tracked > 0.1); // Drawer следует за пальцем во время свайпа
        QCOMPARE(drawer->property("position").toReal(), 1.0);
    }

    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("ThatDoItTests"));
        QCoreApplication::setApplicationName(QStringLiteral("UiInteraction"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
        // QTest доставляет тач только от зарегистрированных устройств
        // (QWindowSystemInterface отбрасывает события незарегистрированных).
        // Деструктор устройства сам снимает его с регистрации.
        QWindowSystemInterface::registerInputDevice(&m_touchScreen);
        QWindowSystemInterface::registerInputDevice(&m_touchPad);
    }

    void init()
    {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void cleanup()
    {
        QGuiApplication::instance()->removeEventFilter(m_inputFocusFilter.get());
        m_inputFocusFilter.reset();
        m_window = nullptr;
        m_engine.reset();
        m_androidGestures.reset();
        m_systemBars.reset();
        m_adapter.reset();
        m_repository.reset();
        QCoreApplication::processEvents();
    }

    void enableAndroidSwipe(QObject *drawer)
    {
        QVERIFY(drawer != nullptr);
        drawer->setProperty("interactive", true);
        QVERIFY(drawer->property("interactive").toBool());
    }

    void dragTouchSlow(QQuickWindow *window, const QPoint &start, const QPoint &end, int steps = 8)
    {
        auto sequence = QTest::touchEvent(window, &m_touchScreen, false);
        sequence.press(0, start);
        sequence.commit();
        QTest::qWait(30);
        for (int step = 1; step <= steps; ++step) {
            const QPoint point = start + (end - start) * step / steps;
            sequence.move(0, point);
            sequence.commit();
            QTest::qWait(30);
        }
        sequence.release(0, end);
        sequence.commit();
    }

    void drawerDesktopMouseDisabled()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *history = m_window->findChild<QObject *>(QStringLiteral("historyDrawer"));
        QVERIFY(drawer != nullptr);
        QVERIFY(history != nullptr);
        QVERIFY(!drawer->property("interactive").toBool());
        QVERIFY(!history->property("interactive").toBool());
        const qreal edgeMargin = drawer->property("dragMargin").toReal();
        QVERIFY(edgeMargin >= 8.0 && edgeMargin <= 96.0);
        const qreal touchSlop = drawer->property("touchSlop").toReal();
        QVERIFY(touchSlop >= 4.0 && touchSlop <= 32.0);
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));

        dragMouse(m_window, QPoint(10, 300), QPoint(260, 300));
        QTest::qWait(250);
        QCOMPARE(drawer->property("position").toReal(), 0.0);
        dragMouse(m_window, QPoint(490, 300), QPoint(240, 300));
        QTest::qWait(250);
        QCOMPARE(history->property("position").toReal(), 0.0);

        discoverTouchScreen(QPoint(250, 29));
        dragTouchSlow(m_window, QPoint(10, 300), QPoint(260, 300));
        QTest::qWait(250);
        QCOMPARE(drawer->property("position").toReal(), 0.0);

        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("position").toReal() > 0.95);
        QTRY_VERIFY(drawer->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        QTRY_VERIFY(drawer->property("position").toReal() < 0.05);

        m_window->setProperty("minimumWidth", 1000);
        m_window->resize(1000, 650);
        QTRY_VERIFY(!m_window->property("compact").toBool());
        QVERIFY(!drawer->property("interactive").toBool());
    }

    void desktopMouseNavigationPassesSwipeOverlay()
    {
        loadMain();
        m_window->setProperty("minimumWidth", 1000);
        m_window->resize(1000, 650);
        QTRY_VERIFY(!m_window->property("compact").toBool());

        auto *navigation = m_window->findChild<QQuickItem *>(QStringLiteral("desktopNavigation"));
        QVERIFY(navigation != nullptr);
        auto *button = navigation->findChild<QQuickItem *>(QStringLiteral("notificationsMenuButton"));
        QVERIFY(button != nullptr);

        QTest::mouseClick(m_window, Qt::LeftButton, Qt::NoModifier, centerOf(button));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("notifications"));
    }

    void touchCancelAndKeyboardFocus()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *navigation = m_window->findChild<QQuickItem *>(QStringLiteral("drawerNavigation"));
        QVERIFY(drawer != nullptr);
        QVERIFY(navigation != nullptr);
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("position").toReal() > 0.95);

        auto *button = navigation->findChild<QQuickItem *>(QStringLiteral("notificationsMenuButton"));
        QVERIFY(button != nullptr);
        const QPoint buttonCenter = centerOf(button);
        dragTouch(m_window, buttonCenter, QPoint(buttonCenter.x(), buttonCenter.y() + 160));
        QTRY_VERIFY(!button->property("down").toBool());
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));

        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("position").toReal() > 0.95);
        QVERIFY(!button->property("selected").toBool());
        QVERIFY(!button->property("down").toBool());
        QVERIFY(!button->property("activeFocus").toBool());
        QVERIFY(!button->property("pointerHovered").toBool());

        button->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(button->property("activeFocus").toBool());
        button->setFocus(false, Qt::TabFocusReason);
        QTRY_VERIFY(!button->property("activeFocus").toBool());
    }

    void touchSwipeDeadZoneDoesNotMoveDrawer()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        auto sequence = QTest::touchEvent(m_window, &m_touchScreen, false);
        sequence.press(0, QPoint(8, 300));
        sequence.commit();
        QTest::qWait(30);
        // Смещение внутри мёртвой зоны (slop): жест не захватывается.
        sequence.move(0, QPoint(12, 300));
        sequence.commit();
        QTest::qWait(50);
        QCOMPARE(drawer->property("position").toReal(), 0.0);
        sequence.release(0, QPoint(12, 300));
        sequence.commit();
        QTest::qWait(250);
        QCOMPARE(drawer->property("position").toReal(), 0.0);
        QVERIFY(!drawer->property("opened").toBool());

        // Микродвижение из центра экрана тоже не запускает жест.
        auto centerTap = QTest::touchEvent(m_window, &m_touchScreen, false);
        centerTap.press(0, QPoint(250, 300));
        centerTap.commit();
        QTest::qWait(30);
        centerTap.move(0, QPoint(254, 302));
        centerTap.commit();
        QTest::qWait(50);
        centerTap.release(0, QPoint(254, 302));
        centerTap.commit();
        QTest::qWait(200);
        QCOMPARE(drawer->property("position").toReal(), 0.0);
    }

    void touchCenterSwipeOpensNavigation()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        // Большая зона свайпа: горизонтальный жест из центра экрана открывает меню.
        dragTouchSlow(m_window, QPoint(220, 350), QPoint(430, 350));
        QTRY_VERIFY(drawer->property("opened").toBool());
    }

    void touchSwipeBelowThresholdSnapsBack()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        const int menuWidth = drawer->property("drawerWidth").toReal();
        // Тянем меньше 40% ширины и отпускаем без флика — меню закрывается обратно.
        dragTouchSlow(m_window, QPoint(8, 300), QPoint(8 + int(menuWidth * 0.2), 300), 10);
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);
        QVERIFY(!drawer->property("opened").toBool());
    }

    void touchSwipeTracksFingerAndSettles()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        const int menuWidth = drawer->property("drawerWidth").toReal();
        QVERIFY(menuWidth > 60.0);
        const int openEnd = 8 + int(menuWidth * 0.55);
        auto sequence = QTest::touchEvent(m_window, &m_touchScreen, false);
        sequence.press(0, QPoint(8, 300));
        sequence.commit();
        QTest::qWait(30);
        bool followed = false;
        for (int x = 30; x <= openEnd; x += 20) {
            sequence.move(0, QPoint(x, 300));
            sequence.commit();
            QTest::qWait(25);
            if (drawer->property("position").toReal() > 0.15)
                followed = true;
        }
        QVERIFY(followed);
        sequence.release(0, QPoint(openEnd, 300));
        sequence.commit();
        QTRY_VERIFY(drawer->property("settling").toBool());
        QTRY_VERIFY(drawer->property("opened").toBool());
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 1.0);

        // Закрытие свайпом влево по открытому меню: следует за пальцем и закрывается.
        const int closeStart = menuWidth - 8;
        const int closeEnd = int(menuWidth * 0.35);
        auto closing = QTest::touchEvent(m_window, &m_touchScreen, false);
        closing.press(0, QPoint(closeStart, 300));
        closing.commit();
        QTest::qWait(30);
        bool closingFollowed = false;
        for (int x = closeStart - 20; x >= closeEnd; x -= 20) {
            closing.move(0, QPoint(x, 300));
            closing.commit();
            QTest::qWait(25);
            if (drawer->property("position").toReal() < 0.85)
                closingFollowed = true;
        }
        QVERIFY(closingFollowed);
        closing.release(0, QPoint(closeEnd, 300));
        closing.commit();
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);
        QVERIFY(!drawer->property("opened").toBool());
    }

    void touchVerticalScrollAtEdgeDoesNotDragDrawer()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        auto sequence = QTest::touchEvent(m_window, &m_touchScreen, false);
        sequence.press(0, QPoint(8, 550));
        sequence.commit();
        QTest::qWait(30);
        for (int y = 500; y >= 250; y -= 50) {
            sequence.move(0, QPoint(8, y));
            sequence.commit();
            QTest::qWait(30);
            QCOMPARE(drawer->property("position").toReal(), 0.0);
        }
        sequence.release(0, QPoint(8, 250));
        sequence.commit();
        QTest::qWait(250);
        QCOMPARE(drawer->property("position").toReal(), 0.0);
        QVERIFY(!drawer->property("opened").toBool());
    }

    void touchScrollsOverflowingNavigationMenu()
    {
        loadMain();
        m_window->resize(500, 300);
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *navigation = m_window->findChild<QQuickItem *>(QStringLiteral("drawerNavigation"));
        QVERIFY(drawer && navigation);
        auto *menuScroll = navigation->findChild<QQuickItem *>(QStringLiteral("menuScroll"));
        auto *menuColumn = navigation->findChild<QQuickItem *>(QStringLiteral("menuColumn"));
        QVERIFY(menuScroll != nullptr && menuColumn != nullptr);
        for (int i = 0; i < 50
                && menuScroll->property("contentHeight").toReal() <= menuScroll->height() + 1.0; ++i)
            QTest::qWait(20);
        QVERIFY2(menuScroll->property("contentHeight").toReal() > menuScroll->height() + 1.0,
                 qPrintable(QStringLiteral("contentHeight=%1 height=%2 columnHeight=%3 columnImplicit=%4")
                     .arg(menuScroll->property("contentHeight").toReal())
                     .arg(menuScroll->height())
                     .arg(menuColumn->height())
                     .arg(menuColumn->implicitHeight())));

        discoverTouchScreen(QPoint(250, 29));
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        // Как на телефоне: жесты шторки активны, палец тянет меню вверх.
        enableAndroidSwipe(drawer);

        const int panelWidth = drawer->property("drawerWidth").toReal();
        // Короткий драг: меню прокручивается, но верхние пункты остаются
        // на экране для следующего тапа.
        dragTouchSlow(m_window, QPoint(panelWidth / 2, 250), QPoint(panelWidth / 2, 205));
        QTRY_VERIFY(menuScroll->property("contentY").toReal() > 5.0);
        QTRY_VERIFY(!menuScroll->property("moving").toBool()
                    && !menuScroll->property("flicking").toBool());

        // Чистый тап по пункту меню активирует его ровно один раз.
        auto *button = navigation->findChild<QQuickItem *>(QStringLiteral("notificationsMenuButton"));
        QVERIFY(button != nullptr);
        QSignalSpy clickSpy(button, SIGNAL(clicked()));
        const QPoint buttonCenter = centerOf(button);
        QVERIFY(navigation->mapRectToScene(button->mapRectToItem(navigation, button->boundingRect()))
                    .contains(buttonCenter));
        auto tap = QTest::touchEvent(m_window, &m_touchScreen, false);
        tap.press(0, buttonCenter);
        tap.commit();
        QTest::qWait(40);
        tap.release(0, buttonCenter);
        tap.commit();
        QTRY_VERIFY2(clickSpy.count() == 1,
                     qPrintable(QStringLiteral("clicks=%1").arg(clickSpy.count())));
    }

    void touchSwipeOverMenuButtonDoesNotNavigate()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *navigation = m_window->findChild<QQuickItem *>(QStringLiteral("drawerNavigation"));
        QVERIFY(drawer && navigation);
        auto *button = navigation->findChild<QQuickItem *>(QStringLiteral("notificationsMenuButton"));
        QVERIFY(button != nullptr);

        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        const QPoint buttonCenter = centerOf(button);
        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        QTRY_VERIFY(!drawer->property("settling").toBool());

        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        const QPoint overButton(buttonCenter.x() + 40, buttonCenter.y());
        dragTouchSlow(m_window, QPoint(8, buttonCenter.y()), overButton);
        QTRY_VERIFY(drawer->property("opened").toBool());
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));
        QVERIFY(!button->property("down").toBool());
    }

    void touchRightEdgeOpensHistoryAndSwipeClosesIt()
    {
        loadMain();
        m_window->setProperty("currentPage", QStringLiteral("diary"));
        auto *navigation = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *history = m_window->findChild<QObject *>(QStringLiteral("historyDrawer"));
        QVERIFY(navigation && history);
        enableAndroidSwipe(navigation);
        enableAndroidSwipe(history);
        discoverTouchScreen(QPoint(250, 29));

        const int width = m_window->width();
        const int historyWidth = history->property("drawerWidth").toReal();
        const int endX = width - int(historyWidth * 0.55);

        auto sequence = QTest::touchEvent(m_window, &m_touchScreen, false);
        sequence.press(0, QPoint(width - 6, 300));
        sequence.commit();
        QTest::qWait(30);
        bool followed = false;
        for (int x = width - 30; x >= endX; x -= 20) {
            sequence.move(0, QPoint(x, 300));
            sequence.commit();
            QTest::qWait(25);
            if (history->property("position").toReal() > 0.15)
                followed = true;
        }
        QVERIFY(followed);
        sequence.release(0, QPoint(endX, 300));
        sequence.commit();
        QTRY_VERIFY(history->property("opened").toBool());
        QTRY_VERIFY(!history->property("settling").toBool());
        QCOMPARE(navigation->property("position").toReal(), 0.0);

        // Свайп слева направо по открытой истории закрывает её.
        const int closeStart = width - historyWidth + 8;
        dragTouchSlow(m_window, QPoint(closeStart, 300),
            QPoint(closeStart + int(historyWidth * 0.65), 300));
        QTRY_VERIFY(history->property("position").toReal() < 0.05);
        QTRY_VERIFY(!history->property("settling").toBool());
        QCOMPARE(history->property("position").toReal(), 0.0);
        QVERIFY(!history->property("opened").toBool());
    }

    void drawerOverlayTapAndCloseButton()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *navigation = m_window->findChild<QQuickItem *>(QStringLiteral("drawerNavigation"));
        QVERIFY(drawer && navigation);
        auto *closeButton = navigation->findChild<QQuickItem *>(QStringLiteral("navigationCloseButton"));
        auto *overlay = m_window->findChild<QQuickItem *>(QStringLiteral("swipeDrawerOverlay"));
        QVERIFY(closeButton && overlay);

        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QVERIFY(closeButton->property("visible").toBool());

        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QVERIFY(overlay->property("opacity").toReal() > 0.3);
        QTest::mouseClick(m_window, Qt::LeftButton, Qt::NoModifier,
            QPoint(m_window->width() - 40, 300));
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);

        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QTest::mouseClick(m_window, Qt::LeftButton, Qt::NoModifier, centerOf(closeButton));
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);
    }

    void backKeyClosesOpenDrawers()
    {
        loadMain();
        auto *navigation = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *history = m_window->findChild<QObject *>(QStringLiteral("historyDrawer"));
        QVERIFY(navigation && history);

        QVERIFY(QMetaObject::invokeMethod(navigation, "open"));
        QTRY_VERIFY(navigation->property("opened").toBool());
        QVERIFY(m_androidGestures->backEnabled());
        QSignalSpy backSpy(m_androidGestures.get(), &AndroidGestures::backPressed);
        m_androidGestures->setBackEnabled(true);
        QTest::keyClick(m_window, Qt::Key_Back);
        QTRY_VERIFY(!navigation->property("settling").toBool());
        QCOMPARE(navigation->property("position").toReal(), 0.0);

        m_window->setProperty("currentPage", QStringLiteral("diary"));
        QVERIFY(QMetaObject::invokeMethod(history, "open"));
        QTRY_VERIFY(history->property("opened").toBool());
        QTest::keyClick(m_window, Qt::Key_Back);
        QTRY_VERIFY(!history->property("settling").toBool());
        QCOMPARE(history->property("position").toReal(), 0.0);
        QTRY_VERIFY(!m_androidGestures->backEnabled());
    }

    void touchFlickOpensAndClosesNavigationQuickly()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        auto flick = [this](const QPoint &start, int dx) {
            auto sequence = QTest::touchEvent(m_window, &m_touchScreen, false);
            sequence.press(0, start);
            sequence.commit();
            for (int step = 1; step <= 4; ++step) {
                sequence.move(0, start + QPoint(step * dx / 4, 0));
                sequence.commit();
                QTest::qWait(10);
            }
            sequence.release(0, start + QPoint(dx, 0));
            sequence.commit();
        };

        // Короткий флик вправо (< 40% ширины) открывает меню.
        const int menuWidth = drawer->property("drawerWidth").toReal();
        flick(QPoint(120, 320), 30);
        QTRY_VERIFY(drawer->property("opened").toBool());
        QTRY_VERIFY(!drawer->property("settling").toBool());

        // Такой же короткий флик влево (< 40% ширины) закрывает меню.
        flick(QPoint(int(menuWidth) - 30, 320), -30);
        QTRY_VERIFY(!drawer->property("opened").toBool());
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);
    }

    void drawerSwipeLockedDuringAnimation()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);

        // Свайп во время анимации доводки не запускает второй жест.
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("settling").toBool());
        dragTouchSlow(m_window, QPoint(180, 250), QPoint(8, 250), 3);
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 1.0);

        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        QTRY_VERIFY(drawer->property("settling").toBool());
        dragTouchSlow(m_window, QPoint(8, 250), QPoint(200, 250), 3);
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);
    }

    void devicesWheelTouchpadAndMouseDrag()
    {
        loadMain();
        m_window->resize(500, 360);
        m_window->setProperty("currentPage", QStringLiteral("devices"));
        auto *flickable = m_window->findChild<QQuickItem *>(QStringLiteral("devicesFlickable"));
        QVERIFY(flickable != nullptr);
        QTRY_VERIFY(flickable->property("contentHeight").toReal()
            > flickable->property("height").toReal());
        QCOMPARE(flickable->property("contentWidth").toReal(), flickable->property("width").toReal());
        QCOMPARE(flickable->property("flickableDirection").toInt(), 2);

        const QPoint wheelPoint = flickable->mapToScene(
            QPointF(flickable->width() / 2, 100)).toPoint();
        QTest::wheelEvent(m_window, wheelPoint, QPoint(0, -120));
        QTRY_VERIFY(flickable->property("contentY").toReal() >= 40.0);
        QCOMPARE(flickable->property("contentY").toReal(), 48.0);

        const double beforeTouchpad = flickable->property("contentY").toReal();
        QWheelEvent touchpadEvent(wheelPoint, m_window->mapToGlobal(wheelPoint),
            QPoint(0, -35), QPoint(), Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate,
            false, Qt::MouseEventNotSynthesized, &m_touchPad);
        QGuiApplication::sendEvent(m_window, &touchpadEvent);
        QTRY_VERIFY(flickable->property("contentY").toReal() >= beforeTouchpad + 30.0);

        const double beforeDrag = flickable->property("contentY").toReal();
        const QPoint dragStart = flickable->mapToScene(QPointF(8, 260)).toPoint();
        const QPoint dragEnd = flickable->mapToScene(QPointF(8, 70)).toPoint();
        dragMouse(m_window, dragStart, dragEnd);
        QTRY_VERIFY(flickable->property("contentY").toReal() > beforeDrag + 40.0);
    }

    void scrollingPreservesFieldAndButtonInteractions()
    {
        QQmlApplicationEngine engine;
        engine.loadData(R"QML(
import QtQuick
import QtQuick.Controls
import ThatDoIt

ApplicationWindow {
    id: window
    width: 360
    height: 300
    visible: true
    color: Theme.window
    property int buttonClicks: 0

    AppFlickable {
        id: flickable
        objectName: "fixtureFlickable"
        anchors.fill: parent
        contentHeight: 700

        Item {
            width: parent.width
            height: 700

            AppField {
                id: field
                objectName: "fixtureField"
                x: 20
                y: 20
                width: parent.width - 40
                text: "abcdefgh"
            }

            AppButton {
                id: button
                objectName: "fixtureButton"
                x: 20
                y: 80
                width: 220
                text: "Test"
                onClicked: window.buttonClicks++
            }

            Rectangle {
                objectName: "fixtureDragArea"
                x: 20
                y: 140
                width: parent.width - 40
                height: 540
                color: Theme.surfaceMuted
            }
        }
    }
}
)QML", QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/InteractionFixture.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *flickable = window->findChild<QQuickItem *>(QStringLiteral("fixtureFlickable"));
        auto *field = window->findChild<QQuickItem *>(QStringLiteral("fixtureField"));
        auto *button = window->findChild<QQuickItem *>(QStringLiteral("fixtureButton"));
        auto *dragArea = window->findChild<QQuickItem *>(QStringLiteral("fixtureDragArea"));
        QVERIFY(flickable && field && button && dragArea);

        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(button));
        QTRY_COMPARE(window->property("buttonClicks").toInt(), 1);
        QCOMPARE(flickable->property("contentY").toReal(), 0.0);

        const QPoint blankStart = dragArea->mapToScene(QPointF(dragArea->width() / 2, 100)).toPoint();
        dragMouse(window, blankStart, QPoint(blankStart.x(), 30));
        QTRY_VERIFY(flickable->property("contentY").toReal() > 80.0);
        QCOMPARE(window->property("buttonClicks").toInt(), 1);

        flickable->setProperty("contentY", 0.0);
        const QPoint selectionStart = field->mapToScene(QPointF(14, field->height() / 2)).toPoint();
        const QPoint selectionEnd = field->mapToScene(QPointF(130, field->height() / 2)).toPoint();
        dragMouse(window, selectionStart, selectionEnd);
        QVERIFY(!field->property("selectedText").toString().isEmpty());
        QCOMPARE(flickable->property("contentY").toReal(), 0.0);

        QVERIFY(QMetaObject::invokeMethod(field, "deselect"));
        const QPoint fieldStart = centerOf(field);
        dragMouse(window, fieldStart, QPoint(fieldStart.x(), 3));
        QTRY_VERIFY(flickable->property("contentY").toReal() > 10.0);

        const double beforeButtonDrag = flickable->property("contentY").toReal();
        const QPoint buttonStart = centerOf(button);
        dragMouse(window, buttonStart, QPoint(buttonStart.x(), 3));
        QTRY_VERIFY(flickable->property("contentY").toReal() > beforeButtonDrag);
        QCOMPARE(window->property("buttonClicks").toInt(), 1);
    }

    void touchSwipeDoesNotActivateButtonOrFocusField()
    {
        QQmlApplicationEngine engine;
        engine.loadData(R"QML(
import QtQuick
import QtQuick.Controls
import ThatDoIt

ApplicationWindow {
    id: window
    width: 360
    height: 300
    visible: true
    color: Theme.window
    property int buttonClicks: 0

    AppFlickable {
        id: flickable
        objectName: "touchFixtureFlickable"
        anchors.fill: parent
        contentHeight: 700

        Item {
            width: parent.width
            height: 700

            AppField {
                id: field
                objectName: "touchFixtureField"
                x: 20
                y: 20
                width: parent.width - 40
                text: "abcdefgh"
            }

            AppButton {
                id: button
                objectName: "touchFixtureButton"
                x: 20
                y: 80
                width: 220
                text: "Test"
                onClicked: window.buttonClicks++
            }

            Rectangle {
                objectName: "touchFixtureDragArea"
                x: 20
                y: 140
                width: parent.width - 40
                height: 540
                color: Theme.surfaceMuted
            }
        }
    }

    // Оверлей обнаружения сенсорного экрана поверх контента: первое касание
    // включает тач-режим (пассивный захват не мешает прокрутке и тапам).
    Item {
        anchors.fill: parent
        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onPressedChanged: {
                if (pressed && Theme.touchPointer === null && point.device !== null)
                    Theme.touchPointer = point.device
            }
        }
    }
}
)QML", QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/InteractionFixture.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *flickable = window->findChild<QQuickItem *>(QStringLiteral("touchFixtureFlickable"));
        auto *field = window->findChild<QQuickItem *>(QStringLiteral("touchFixtureField"));
        auto *button = window->findChild<QQuickItem *>(QStringLiteral("touchFixtureButton"));
        auto *dragArea = window->findChild<QQuickItem *>(QStringLiteral("touchFixtureDragArea"));
        QVERIFY(flickable && field && button && dragArea);

        // Первое касание включает тач-режим.
        const QPoint blank = dragArea->mapToScene(QPointF(40, 40)).toPoint();
        QVERIFY(window->height() > blank.y());
        auto sequence = QTest::touchEvent(window, &m_touchScreen, false);
        sequence.press(0, blank);
        sequence.commit();
        QTest::qWait(50);
        sequence.release(0, blank);
        sequence.commit();

        // Чистый тап по кнопке работает.
        const QPoint buttonCenter = centerOf(button);
        dragTouch(window, buttonCenter, buttonCenter);
        QTRY_COMPARE(window->property("buttonClicks").toInt(), 1);

        // Зажатие кнопки со смещением с возвратом в пределы кнопки перед
        // отпусканием активирует её: жест остался у кнопки (прокрутка его
        // не уводила), это стандартное поведение платформы. Активации при
        // уводе в прокрутку всё равно нет — проверка ниже.
        auto swipe = QTest::touchEvent(window, &m_touchScreen, false);
        swipe.press(0, buttonCenter);
        swipe.commit();
        QTest::qWait(30);
        swipe.move(0, buttonCenter + QPoint(0, 20));
        swipe.commit();
        QTest::qWait(50);
        swipe.move(0, buttonCenter);
        swipe.commit();
        QTest::qWait(30);
        swipe.release(0, buttonCenter);
        swipe.commit();
        QTest::qWait(150);
        QCOMPARE(window->property("buttonClicks").toInt(), 2);
        QVERIFY(!button->property("down").toBool());

        // Свайп, начавшийся на кнопке и ушедший в прокрутку списка,
        // не кликает по кнопке.
        const double beforeListDrag = flickable->property("contentY").toReal();
        dragTouch(window, buttonCenter, QPoint(buttonCenter.x(), buttonCenter.y() - 120));
        QTest::qWait(150);
        QCOMPARE(window->property("buttonClicks").toInt(), 2);
        QVERIFY(flickable->property("contentY").toReal() > beforeListDrag + 30.0);

        // Зажатие поля со смещением не ставит фокус (клавиатуру).
        const QPoint fieldCenter = centerOf(field);
        auto fieldSwipe = QTest::touchEvent(window, &m_touchScreen, false);
        fieldSwipe.press(0, fieldCenter);
        fieldSwipe.commit();
        QTest::qWait(30);
        fieldSwipe.move(0, fieldCenter + QPoint(0, 24));
        fieldSwipe.commit();
        QTest::qWait(50);
        fieldSwipe.release(0, fieldCenter + QPoint(0, 24));
        fieldSwipe.commit();
        QTest::qWait(150);
        QVERIFY(!field->property("activeFocus").toBool());
        QVERIFY(window->activeFocusItem() != field);

        // Чистый тап по полю ставит фокус. Перед тапом возвращаем прокрутку
        // наверх и пересчитываем центр: список сдвинулся после жестов выше.
        flickable->setProperty("contentY", 0.0);
        QTest::qWait(50);
        const QPoint fieldTap = centerOf(field);
        QVERIFY(fieldTap.y() > 0 && fieldTap.y() < window->height());
        dragTouch(window, fieldTap, fieldTap);
        QTRY_VERIFY(field->property("activeFocus").toBool());
    }

    void outsidePressAndDrawersClearFieldFocus()
    {
        loadMain();
        m_window->setProperty("currentPage", QStringLiteral("planner"));
        auto *field = m_window->findChild<QQuickItem *>(QStringLiteral("plannerDateField"));
        auto *navigation = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *history = m_window->findChild<QObject *>(QStringLiteral("historyDrawer"));
        QVERIFY(field && navigation && history);
        QTRY_VERIFY(field->property("visible").toBool());

        field->setFocus(true, Qt::MouseFocusReason);
        QTRY_VERIFY(field->property("activeFocus").toBool());
        QTest::mouseClick(m_window, Qt::LeftButton, Qt::NoModifier,
            QPoint(m_window->width() - 10, m_window->height() - 10));
        QTRY_VERIFY(!field->property("activeFocus").toBool());

        field->setFocus(true, Qt::MouseFocusReason);
        QTRY_VERIFY(field->property("activeFocus").toBool());
        QVERIFY(QMetaObject::invokeMethod(navigation, "open"));
        QTRY_VERIFY(navigation->property("opened").toBool());
        QTRY_VERIFY(!field->property("activeFocus").toBool());
        QVERIFY(QMetaObject::invokeMethod(navigation, "close"));
        QTRY_VERIFY(!navigation->property("settling").toBool());

        field->setFocus(true, Qt::MouseFocusReason);
        QTRY_VERIFY(field->property("activeFocus").toBool());
        QVERIFY(QMetaObject::invokeMethod(history, "open"));
        QTRY_VERIFY(history->property("opened").toBool());
        QTRY_VERIFY(!field->property("activeFocus").toBool());
    }

    void backKeyClosesDialogBeforeNavigating()
    {
        loadMain();
        auto *dialog = m_window->findChild<QObject *>(QStringLiteral("categoryDialog"));
        QVERIFY(dialog != nullptr);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(m_window, Qt::Key_Back);
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));
        QVERIFY(m_window->isVisible());
    }

    void newConflictOpensVersionChoiceImmediately()
    {
        loadMain();
        const QString conflictId = QStringLiteral("00000000-0000-4000-8000-000000000777");
        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictDetected",
            Qt::DirectConnection, Q_ARG(QString, conflictId)));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("conflict"));
        QCOMPARE(m_window->property("selectedConflictId").toString(), conflictId);
        QVERIFY(m_window->isVisible());
    }

    void localConflictChoiceReturnsToPreviousPage()
    {
        loadMain();
        const QString conflictId = QStringLiteral("00000000-0000-4000-8000-000000000777");
        m_window->setProperty("currentPage", QStringLiteral("planner"));
        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictDetected",
            Qt::DirectConnection, Q_ARG(QString, conflictId)));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("conflict"));

        auto *conflictView = m_window->findChild<QObject *>(QStringLiteral("conflictView"));
        QVERIFY(conflictView != nullptr);
        QVERIFY(QMetaObject::invokeMethod(conflictView, "resolved", Qt::DirectConnection));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("planner"));
    }

    void conflictResolutionClosesOnlyItsOpenVersionChoice()
    {
        loadMain();
        const QString firstId = QStringLiteral("00000000-0000-4000-8000-000000000777");
        const QString secondId = QStringLiteral("00000000-0000-4000-8000-000000000778");
        m_window->setProperty("currentPage", QStringLiteral("planner"));
        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictDetected",
            Qt::DirectConnection, Q_ARG(QString, firstId)));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("conflict"));

        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictResolved",
            Qt::DirectConnection, Q_ARG(QString, secondId)));
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("conflict"));
        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictResolved",
            Qt::DirectConnection, Q_ARG(QString, firstId)));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("planner"));

        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictDetected",
            Qt::DirectConnection, Q_ARG(QString, secondId)));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("conflict"));
        m_window->setProperty("currentPage", QStringLiteral("home"));
        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictResolved",
            Qt::DirectConnection, Q_ARG(QString, secondId)));
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));

        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "conflictDetected",
            Qt::DirectConnection, Q_ARG(QString, secondId)));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("conflict"));
        QVERIFY(QMetaObject::invokeMethod(m_adapter.get(), "syncStateChanged",
            Qt::DirectConnection));
        QTRY_COMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));
    }

    void backKeyClosesTaskAndReturnsThroughConflictToHome()
    {
        loadMain();
        m_window->setProperty("currentPage", QStringLiteral("diary"));
        m_window->setProperty("selectedTaskId", QStringLiteral("test-task"));
        QTest::keyClick(m_window, Qt::Key_Back);
        QCOMPARE(m_window->property("selectedTaskId").toString(), QString());
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("diary"));
        QVERIFY(m_window->isVisible());

        m_window->setProperty("currentPage", QStringLiteral("conflict"));
        QTest::keyClick(m_window, Qt::Key_Back);
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("notifications"));
        QTest::keyClick(m_window, Qt::Key_Back);
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));
        QVERIFY(m_window->isVisible());
    }

    void timeFieldNormalizesAndValidatesInput()
    {
        QQmlApplicationEngine engine;
        engine.loadData(R"QML(
import QtQuick
import QtQuick.Controls
import ThatDoIt

ApplicationWindow {
    width: 360
    height: 200
    visible: true
    color: Theme.window
    AppTimeField {
        id: field
        objectName: "timeFixture"
        anchors.centerIn: parent
        width: 220
    }
}
)QML", QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/TimeFixture.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *field = window->findChild<QQuickItem *>(QStringLiteral("timeFixture"));
        QVERIFY(field != nullptr);
        QCOMPARE(field->property("placeholderText").toString(), QStringLiteral("ЧЧ:ММ"));

        field->setProperty("text", QStringLiteral("6"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("06:"));
        QVERIFY(!field->property("timeValid").toBool());
        field->setProperty("text", QStringLiteral("1230"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("12:30"));
        QVERIFY(field->property("timeValid").toBool());
        field->setProperty("text", QStringLiteral("25:00"));
        QVERIFY(!field->property("timeValid").toBool());
        field->setProperty("text", QStringLiteral("12:75"));
        QVERIFY(!field->property("timeValid").toBool());

        field->setProperty("text", QString());
        QVERIFY(field->setProperty("focus", true));
        QTRY_VERIFY(field->property("activeFocus").toBool());
        QTest::keyClick(window, Qt::Key_6);
        QCOMPARE(field->property("text").toString(), QStringLiteral("06:"));
        QCOMPARE(field->property("cursorPosition").toInt(), 3);
        QTest::keyClick(window, Qt::Key_3);
        QTest::keyClick(window, Qt::Key_0);
        QCOMPARE(field->property("text").toString(), QStringLiteral("06:30"));
        QVERIFY(field->property("timeValid").toBool());

        field->setProperty("text", QString());
        QTest::keyClick(window, Qt::Key_1);
        QTest::keyClick(window, Qt::Key_2);
        QCOMPARE(field->property("text").toString(), QStringLiteral("12:"));
        QCOMPARE(field->property("cursorPosition").toInt(), 3);
        QTest::qWait(20);
        QCOMPARE(field->property("cursorPosition").toInt(), 3);
        QTest::keyClick(window, Qt::Key_3);
        QTest::keyClick(window, Qt::Key_0);
        QCOMPARE(field->property("text").toString(), QStringLiteral("12:30"));
        QVERIFY(field->property("timeValid").toBool());
    }

    void backKeyFromHomeClosesWindow()
    {
        loadMain();
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));
        QTest::keyClick(m_window, Qt::Key_Back);
        QTRY_VERIFY(!m_window->isVisible());
    }
};

QTEST_MAIN(UiInteractionTest)

#include "tst_ui_interaction.moc"
