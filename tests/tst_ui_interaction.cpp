#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"
#include "platform/AndroidGestures.h"
#include "platform/InputFocusFilter.h"
#include "platform/NetworkInfo.h"
#include "platform/SystemBars.h"

#include <QGuiApplication>
#include <QJSValue>
#include <QPointingDevice>
#include <QScreen>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtMath>
#include <QtTest>

#include <algorithm>
#include <cmath>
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

class FakeNetworkInfo final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString wifiSsid READ wifiSsid WRITE setWifiSsid NOTIFY wifiSsidChanged)

public:
    using QObject::QObject;

    [[nodiscard]] QString wifiSsid() const { return m_ssid; }
    void setWifiSsid(const QString &value)
    {
        if (m_ssid == value)
            return;
        m_ssid = value;
        emit wifiSsidChanged();
    }

    Q_INVOKABLE void refresh(bool requestPermission = false)
    {
        ++refreshCount;
        lastRequestedPermission = requestPermission;
    }

    int refreshCount = 0;
    bool lastRequestedPermission = false;

signals:
    void wifiSsidChanged();

private:
    QString m_ssid;
};

class UiInteractionTest final : public QObject
{
    Q_OBJECT

    QTemporaryDir m_settingsDirectory;
    std::unique_ptr<MockAppRepository> m_repository;
    std::unique_ptr<RepositoryAdapter> m_adapter;
    std::unique_ptr<SystemBars> m_systemBars;
    std::unique_ptr<AndroidGestures> m_androidGestures;
    std::unique_ptr<InputFocusFilter> m_inputFocusFilter;
    std::unique_ptr<NetworkInfo> m_networkInfo;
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

    void loadMain(bool trayAvailable = false)
    {
        m_repository = std::make_unique<MockAppRepository>();
        m_adapter = std::make_unique<RepositoryAdapter>(
            m_repository.get(), QStringLiteral("test"), nullptr, nullptr, false);
        m_systemBars = std::make_unique<SystemBars>();
        m_androidGestures = std::make_unique<AndroidGestures>();
        m_inputFocusFilter = std::make_unique<InputFocusFilter>();
        m_networkInfo = std::make_unique<NetworkInfo>();
        QGuiApplication::instance()->installEventFilter(m_inputFocusFilter.get());
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_engine->rootContext()->setContextProperty(QStringLiteral("appRepository"), m_adapter.get());
        m_engine->rootContext()->setContextProperty(QStringLiteral("trayIconAvailable"), trayAvailable);
        m_engine->rootContext()->setContextProperty(QStringLiteral("systemBars"), m_systemBars.get());
        m_engine->rootContext()->setContextProperty(QStringLiteral("androidGestures"), m_androidGestures.get());
        m_engine->rootContext()->setContextProperty(QStringLiteral("networkInfo"), m_networkInfo.get());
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
#if defined(Q_OS_WIN)
        qputenv("THATDOIT_AUTOSTART_RUN_KEY",
            QStringLiteral("HKEY_CURRENT_USER\\Software\\ThatDoItTests\\InteractionAutostartRun").toUtf8());
#endif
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
#if defined(Q_OS_WIN)
        QSettings runKey(
            QStringLiteral("HKEY_CURRENT_USER\\Software\\ThatDoItTests\\InteractionAutostartRun"),
            QSettings::NativeFormat);
        runKey.clear();
        runKey.sync();
#endif
    }

    void cleanup()
    {
        QGuiApplication::instance()->removeEventFilter(m_inputFocusFilter.get());
        m_inputFocusFilter.reset();
        m_window = nullptr;
        m_engine.reset();
        m_networkInfo.reset();
        m_androidGestures.reset();
        m_systemBars.reset();
        m_adapter.reset();
        m_repository.reset();
        QCoreApplication::processEvents();
    }

    static QQuickItem *findVisualChild(QQuickItem *item, const QString &objectName)
    {
        if (!item)
            return nullptr;
        if (item->objectName() == objectName)
            return item;
        for (QQuickItem *child : item->childItems()) {
            if (auto *found = findVisualChild(child, objectName))
                return found;
        }
        return nullptr;
    }

    static bool sceneContainsText(QQuickItem *item, const QString &needle)
    {
        if (!item)
            return false;
        const QVariant textValue = item->property("text");
        if (textValue.isValid()
            && textValue.toString().contains(needle, Qt::CaseInsensitive))
            return true;
        for (QQuickItem *child : item->childItems()) {
            if (sceneContainsText(child, needle))
                return true;
        }
        return false;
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

    void drawerDragInterruptsSettleWithoutJump()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);

        auto *theme = m_engine->singletonInstance<QObject *>(QStringLiteral("ThatDoIt"), QStringLiteral("Theme"));
        QVERIFY(theme != nullptr);
        QVERIFY(theme->property("swipeSettleDuration").toInt() >= 140);
        QVERIFY(theme->property("swipeSettleMaxDuration").toInt() <= 200);

        const auto invokeReal = [drawer](const char *method, double argument) {
            QVariant value = argument;
            return QMetaObject::invokeMethod(drawer, method, Qt::DirectConnection,
                QGenericArgument("QVariant", &value));
        };

        // Перехват доводки открытия сразу после её старта: позиция в момент beginDrag не скачет.
        drawer->setProperty("position", 0.45);
        QVariant dragStart = 100.0;
        QVERIFY(QMetaObject::invokeMethod(drawer, "beginDrag", Qt::DirectConnection,
            QGenericArgument("QVariant", &dragStart)));
        QVariant dragTo = 100.0 + drawer->property("drawerWidth").toReal() * 0.1;
        QVERIFY(QMetaObject::invokeMethod(drawer, "updateDrag", Qt::DirectConnection,
            QGenericArgument("QVariant", &dragTo)));
        QVariant velocity = 0.0;
        QVERIFY(QMetaObject::invokeMethod(drawer, "endDrag", Qt::DirectConnection,
            QGenericArgument("QVariant", &dragTo), QGenericArgument("QVariant", &velocity)));
        QVERIFY(drawer->property("settling").toBool());
        const qreal beforeGrab = drawer->property("position").toReal();
        QVERIFY(beforeGrab > 0.3 && beforeGrab < 0.75);
        QVERIFY(invokeReal("beginDrag", 250.0));
        QCOMPARE(drawer->property("position").toReal(), beforeGrab);
        QVERIFY(!drawer->property("settling").toBool());
        QVERIFY(drawer->property("dragInProgress").toBool());

        // Обратное движение из середины: панель едет за пальцем без отскока к старой цели.
        const qreal width = drawer->property("drawerWidth").toReal();
        QVariant x = 250.0 - width * 0.15;
        QVERIFY(QMetaObject::invokeMethod(drawer, "updateDrag", Qt::DirectConnection,
            QGenericArgument("QVariant", &x)));
        const qreal afterReverse = beforeGrab - 0.15;
        QVERIFY(qAbs(drawer->property("position").toReal() - afterReverse) < 0.001);

        QVariant endX = x;
        velocity = -1500.0;
        QVERIFY(QMetaObject::invokeMethod(drawer, "endDrag", Qt::DirectConnection,
            QGenericArgument("QVariant", &endX), QGenericArgument("QVariant", &velocity)));
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);

        // Перехват доводки закрытия и реверс в обратную сторону.
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        drawer->setProperty("position", 0.75);
        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        QVERIFY(drawer->property("settling").toBool());
        const qreal closeBeforeGrab = drawer->property("position").toReal();
        QVERIFY(invokeReal("beginDrag", 120.0));
        QCOMPARE(drawer->property("position").toReal(), closeBeforeGrab);
        x = 120.0 + width * 0.15;
        QVERIFY(QMetaObject::invokeMethod(drawer, "updateDrag", Qt::DirectConnection,
            QGenericArgument("QVariant", &x)));
        QVERIFY(drawer->property("position").toReal() > closeBeforeGrab);
        endX = x;
        velocity = 1500.0;
        QVERIFY(QMetaObject::invokeMethod(drawer, "endDrag", Qt::DirectConnection,
            QGenericArgument("QVariant", &endX), QGenericArgument("QVariant", &velocity)));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 1.0);
    }

    static QQuickItem *findTextItem(QQuickItem *item, const QString &text)
    {
        if (!item)
            return nullptr;
        const QVariant value = item->property("text");
        if (value.isValid() && value.toString() == text)
            return item;
        for (QQuickItem *child : item->childItems()) {
            if (auto *found = findTextItem(child, text))
                return found;
        }
        return nullptr;
    }

    static QQuickItem *findTextItemPrefix(QQuickItem *item, const QString &prefix)
    {
        if (!item)
            return nullptr;
        const QVariant value = item->property("text");
        if (value.isValid() && value.toString().startsWith(prefix))
            return item;
        for (QQuickItem *child : item->childItems()) {
            if (auto *found = findTextItemPrefix(child, prefix))
                return found;
        }
        return nullptr;
    }

    static QRectF sceneRectOf(QQuickItem *item)
    {
        return item->mapRectToScene(item->boundingRect());
    }

    void narrowScreensKeepHeadersWithinBounds()
    {
        loadMain();
        // Эмулируем ширину 360 dp: физическая плотность экрана тестовой машины
        // отличается от телефона, поэтому переводим dp в пиксели окна.
        const qreal density = QGuiApplication::primaryScreen()->physicalDotsPerInch() / 25.4;
        const int narrowWidth = qCeil(360 * density);
        m_window->resize(narrowWidth, qCeil(640 * density));
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QQuickItem *contentItem = m_window->contentItem();

        // Главная: заголовок «Ближайшие записи» сжимается и не залезает под кнопку.
        auto *heading = findTextItem(contentItem, QStringLiteral("Ближайшие записи"));
        QVERIFY(heading != nullptr);
        auto *addButton = findTextItem(contentItem, QStringLiteral("+ Добавить задачу"));
        QVERIFY(addButton != nullptr);
        QVERIFY2(sceneRectOf(heading).right() <= sceneRectOf(addButton).left() + 1.0,
            qPrintable(QStringLiteral("headingRight=%1 buttonLeft=%2")
                .arg(sceneRectOf(heading).right()).arg(sceneRectOf(addButton).left())));
        QVERIFY(sceneRectOf(heading).right() <= m_window->width() - 8 * density);
        QVERIFY(sceneRectOf(addButton).right() <= m_window->width() - 8 * density);

        // Ежедневник: подзаголовок синхронизации переносится, счётчик не обрезается.
        m_window->setProperty("currentPage", QStringLiteral("diary"));
        QTest::qWait(150);
        auto *subtitle = findTextItem(contentItem,
            QStringLiteral("Синхронизируется между вашими устройствами"));
        QVERIFY(subtitle != nullptr);
        QVERIFY2(sceneRectOf(subtitle).right() <= m_window->width() - 16 * density,
            qPrintable(QStringLiteral("subtitleRight=%1 window=%2")
                .arg(sceneRectOf(subtitle).right()).arg(m_window->width())));
        QQuickItem *summary = findTextItemPrefix(contentItem, QStringLiteral("Выполнено "));
        QVERIFY(summary != nullptr);
        QVERIFY2(sceneRectOf(summary).right() <= m_window->width() - 16 * density,
            qPrintable(QStringLiteral("summaryRight=%1 window=%2")
                .arg(sceneRectOf(summary).right()).arg(m_window->width())));
    }

    void flickCommitsByDistanceAndVelocity()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        QVERIFY(drawer);
        enableAndroidSwipe(drawer);

        const auto invoke = [drawer](const char *method, double argument) {
            QVariant value = argument;
            return QMetaObject::invokeMethod(drawer, method, Qt::DirectConnection,
                QGenericArgument("QVariant", &value));
        };
        const auto endDrag = [drawer](double sceneX, double velocityX) {
            QVariant endX = sceneX;
            QVariant velocity = velocityX;
            return QMetaObject::invokeMethod(drawer, "endDrag", Qt::DirectConnection,
                QGenericArgument("QVariant", &endX), QGenericArgument("QVariant", &velocity));
        };
        const double dpScale = drawer->property("dpScale").toReal();
        QVERIFY(dpScale > 0.0);
        const double menuWidth = drawer->property("drawerWidth").toReal();
        QVERIFY(menuWidth > 60.0);
        // Короткий флик (< 40% ширины панели): направление решает скорость отрыва.
        const double flickPx = menuWidth * 0.14;
        const double flickVelocity = 1500.0; // px/с, больше Theme.swipeFlickVelocityDp

        // Флик вправо открывает меню.
        QVERIFY(invoke("beginDrag", 120.0));
        QVERIFY(invoke("updateDrag", 120.0 + flickPx));
        QVERIFY(endDrag(120.0 + flickPx, flickVelocity));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 1.0);

        // Симметричный короткий флик влево по открытой панели закрывает её.
        const double closeStart = menuWidth - 30.0;
        QVERIFY(invoke("beginDrag", closeStart));
        QVERIFY(invoke("updateDrag", closeStart - flickPx));
        QVERIFY(endDrag(closeStart - flickPx, -flickVelocity));
        QTRY_VERIFY(!drawer->property("opened").toBool());
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 0.0);
    }

    void touchSwipeInterruptsSettleWithReverseGesture()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *history = m_window->findChild<QObject *>(QStringLiteral("historyDrawer"));
        auto *swipeDrag = m_window->findChild<QObject *>(QStringLiteral("swipeDrag"));
        auto *swipeOverlay = m_window->findChild<QObject *>(QStringLiteral("swipeOverlay"));
        QVERIFY(drawer && history && swipeDrag && swipeOverlay);
        enableAndroidSwipe(drawer);
        discoverTouchScreen(QPoint(250, 29));

        const int menuWidth = drawer->property("drawerWidth").toReal();
        QVERIFY(menuWidth > 60);

        // Меню закрывается с небольшой позиции (< 0.5), и в этот момент
        // пользователь тут же свайпает вправо, чтобы снова его открыть.
        drawer->setProperty("position", 0.25);
        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        QVERIFY(drawer->property("settling").toBool());
        const qreal releasePosition = drawer->property("position").toReal();
        QVERIFY(releasePosition > 0.05 && releasePosition < 0.45);

        auto reverse = QTest::touchEvent(m_window, &m_touchScreen, false);
        reverse.press(0, QPoint(60, 300));
        reverse.commit();
        QTest::qWait(15);
        bool grabbedDuringSettle = false;
        bool targetWasNavigation = false;
        qreal previousPosition = drawer->property("position").toReal();
        bool monotonicAfterGrab = true;
        for (int x = 75; x <= 60 + menuWidth; x += 15) {
            reverse.move(0, QPoint(x, 300));
            reverse.commit();
            QTest::qWait(12);
            if (swipeDrag->property("active").toBool()) {
                if (!grabbedDuringSettle)
                    grabbedDuringSettle = true;
                if (swipeOverlay->property("swipeTarget").value<QObject *>() == drawer)
                    targetWasNavigation = true;
                const qreal nowPosition = drawer->property("position").toReal();
                if (nowPosition < previousPosition - 0.02)
                    monotonicAfterGrab = false;
                previousPosition = nowPosition;
            }
        }
        reverse.release(0, QPoint(60 + menuWidth, 300));
        reverse.commit();

        QVERIFY(grabbedDuringSettle);
        QVERIFY(targetWasNavigation);
        QVERIFY(monotonicAfterGrab);
        QTRY_VERIFY(!drawer->property("settling").toBool());
        QCOMPARE(drawer->property("position").toReal(), 1.0);
        QCOMPARE(history->property("position").toReal(), 0.0);
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));
    }

    void devicesTextsSsidAndPairingCodeMask()
    {
        loadMain();
        m_window->setProperty("currentPage", QStringLiteral("devices"));
        auto *header = m_window->findChild<QQuickItem *>(QStringLiteral("discoveredHeaderText"));
        QVERIFY(header != nullptr);
        const QString initialTitle = header->property("text").toString();
        QVERIFY(initialTitle == QStringLiteral("Обнаружено в локальной сети")
            || initialTitle.startsWith(QStringLiteral("Обнаружено в Wi-Fi «")));

        FakeNetworkInfo fakeNetworkInfo;
        fakeNetworkInfo.setWifiSsid(QStringLiteral("HomeNet"));
        m_engine->rootContext()->setContextProperty(QStringLiteral("networkInfo"), &fakeNetworkInfo);
        QTRY_COMPARE(header->property("text").toString(), QStringLiteral("Обнаружено в Wi-Fi «HomeNet»"));
        QVERIFY(fakeNetworkInfo.refreshCount > 0);
        fakeNetworkInfo.setWifiSsid(QString());
        QTRY_COMPARE(header->property("text").toString(), QStringLiteral("Обнаружено в локальной сети"));
        m_engine->rootContext()->setContextProperty(QStringLiteral("networkInfo"), m_networkInfo.get());

        QQuickItem *contentItem = m_window->contentItem();
        QVERIFY(!sceneContainsText(contentItem, QStringLiteral("Доступных узлов пока нет")));
        QVERIFY(!sceneContainsText(contentItem, QStringLiteral("offline")));
        m_window->setProperty("currentPage", QStringLiteral("settings"));
        QTest::qWait(30);
        QVERIFY(!sceneContainsText(contentItem, QStringLiteral("Сейчас в системе")));
        m_window->setProperty("currentPage", QStringLiteral("home"));
        QTest::qWait(30);
        QVERIFY(!sceneContainsText(contentItem, QStringLiteral("вот ваши планы на сегодня")));
        m_window->setProperty("currentPage", QStringLiteral("notifications"));
        QTest::qWait(30);
        QVERIFY(!sceneContainsText(contentItem, QStringLiteral("Здесь появляются")));
        m_window->setProperty("currentPage", QStringLiteral("planner"));
        QTest::qWait(30);
        QVERIFY(sceneContainsText(contentItem, QStringLiteral("Планируйте записи на прошедшие, текущие и будущие даты.")));
        QVERIFY(!sceneContainsText(contentItem, QStringLiteral("Здесь отображаются те же данные")));
        m_window->setProperty("currentPage", QStringLiteral("devices"));
        QTest::qWait(30);

        auto *dialog = m_window->findChild<QObject *>(QStringLiteral("pairingDialog"));
        auto *field = m_window->findChild<QQuickItem *>(QStringLiteral("pairingCodeField"));
        auto *acceptButton = m_window->findChild<QQuickItem *>(QStringLiteral("pairingAcceptButton"));
        QVERIFY(dialog && field && acceptButton);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        field->setFocus(true, Qt::TabFocusReason);
        QTRY_VERIFY(field->property("activeFocus").toBool());
        QVERIFY(!acceptButton->property("enabled").toBool());
        QCOMPARE(field->property("placeholderText").toString(), QStringLiteral("0000-0000"));

        for (int digit = 1; digit <= 8; ++digit) {
            QTest::keyClick(m_window, Qt::Key_0 + digit);
            QTest::qWait(10);
            if (digit == 4)
                QCOMPARE(field->property("text").toString(), QStringLiteral("1234"));
            if (digit == 5)
                QCOMPARE(field->property("text").toString(), QStringLiteral("1234-5"));
        }
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("1234-5678"));
        QTRY_COMPARE(field->property("cursorPosition").toInt(), 9);
        QVERIFY(acceptButton->property("enabled").toBool());

        QTest::keyClick(m_window, Qt::Key_Backspace);
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("1234-567"));
        QVERIFY(!acceptButton->property("enabled").toBool());

        field->setProperty("cursorPosition", 5);
        QTest::keyClick(m_window, Qt::Key_Backspace);
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("1235-67"));
        QTRY_COMPARE(field->property("cursorPosition").toInt(), 3);

        QTest::keyClick(m_window, Qt::Key_9);
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("1239-567"));
        QTRY_COMPARE(field->property("cursorPosition").toInt(), 5);

        // Вставка с тире и без тире приводится к одному виду.
        field->setProperty("text", QStringLiteral("8765-4321"));
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("8765-4321"));
        QVERIFY(acceptButton->property("enabled").toBool());
        field->setProperty("text", QStringLiteral("11223344"));
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("1122-3344"));
        QVERIFY(acceptButton->property("enabled").toBool());
        field->setProperty("text", QStringLiteral("12-34"));
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("1234"));
        QVERIFY(!acceptButton->property("enabled").toBool());

        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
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

    void switchGeometryAndSingleTap()
    {
        QQmlApplicationEngine engine;
        engine.loadData(R"QML(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ThatDoIt

ApplicationWindow {
    id: window
    width: 360
    height: 320
    visible: true
    color: Theme.window
    property int switchClicks: 0
    property int checkClicks: 0

    AppFlickable {
        anchors.fill: parent
        contentHeight: 700

        ColumnLayout {
            width: parent.width
            height: 700

            RowLayout {
                x: 16
                y: 16
                width: 328
                AppSwitch {
                    id: bareSwitch
                    objectName: "bareSwitch"
                    onClicked: window.switchClicks++
                }
                AppCheckBox {
                    id: labeledCheck
                    objectName: "labeledCheck"
                    text: "Показать выполненные"
                    Layout.fillWidth: true
                    onClicked: window.checkClicks++
                }
            }
            AppSwitch {
                id: labeledSwitch
                objectName: "labeledSwitch"
                x: 16
                y: 80
                text: "Синхронизация"
                onClicked: window.switchClicks++
            }
            Rectangle {
                objectName: "scrollArea"
                x: 16
                y: 150
                width: 328
                height: 520
                color: Theme.surfaceMuted
            }
        }
    }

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
)QML", QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/SwitchFixture.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *bareSwitch = window->findChild<QQuickItem *>(QStringLiteral("bareSwitch"));
        auto *labeledSwitch = window->findChild<QQuickItem *>(QStringLiteral("labeledSwitch"));
        auto *labeledCheck = window->findChild<QQuickItem *>(QStringLiteral("labeledCheck"));
        QVERIFY(bareSwitch && labeledSwitch && labeledCheck);
        discoverTouchScreen(QPoint(180, 300));

        for (QQuickItem *toggle : {bareSwitch, labeledSwitch, labeledCheck}) {
            QVERIFY(toggle->width() >= 48.0);
            QVERIFY(toggle->height() >= 48.0);
            const auto indicator = toggle->property("indicator").value<QQuickItem *>();
            QVERIFY(indicator != nullptr);
            QVERIFY(indicator->x() >= 0.0);
            QVERIFY(indicator->y() >= 0.0);
            QVERIFY(indicator->x() + indicator->width() <= toggle->width() + 0.5);
            QVERIFY(indicator->y() + indicator->height() <= toggle->height() + 0.5);
        }

        // Тап по центру визуального индикатора переключает ровно один раз.
        const QPoint bareCenter = centerOf(bareSwitch);
        dragTouch(window, bareCenter, bareCenter);
        QTRY_VERIFY(bareSwitch->property("checked").toBool());
        QCOMPARE(window->property("switchClicks").toInt(), 1);

        // Тап по краю 48×48 области индикатора тоже попадает в триггер.
        dragTouch(window, bareCenter + QPoint(22, 0), bareCenter + QPoint(22, 0));
        QTRY_VERIFY(!bareSwitch->property("checked").toBool());
        QCOMPARE(window->property("switchClicks").toInt(), 2);

        // Тап по подписи переключает один раз.
        const QPoint labelPoint = labeledSwitch->mapToScene(QPointF(labeledSwitch->width() - 16, 24)).toPoint();
        dragTouch(window, labelPoint, labelPoint);
        QTRY_VERIFY(labeledSwitch->property("checked").toBool());
        QCOMPARE(window->property("switchClicks").toInt(), 3);

        // Мышь переключает один раз.
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(labeledCheck));
        QTRY_VERIFY(labeledCheck->property("checked").toBool());
        QCOMPARE(window->property("checkClicks").toInt(), 1);

        // Вертикальный свайп, начавшийся на переключателе, не переключает его.
        dragTouch(window, bareCenter, bareCenter + QPoint(0, -90));
        QTest::qWait(120);
        QCOMPARE(window->property("switchClicks").toInt(), 3);
        QVERIFY(!bareSwitch->property("down").toBool());
    }

    void dialogHeaderHasBalancedPadding()
    {
        loadMain();
        auto *dialog = m_window->findChild<QObject *>(QStringLiteral("categoryDialog"));
        QVERIFY(dialog != nullptr);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *contentItem = dialog->property("contentItem").value<QQuickItem *>();
        auto *header = dialog->property("header").value<QQuickItem *>();
        QVERIFY(contentItem && header);
        QVERIFY(!header->childItems().isEmpty());
        auto *titleText = header->childItems().constFirst();
        QCOMPARE(titleText->objectName(), QStringLiteral("dialogTitleText"));

        const QRectF dialogRect(dialog->property("x").toReal(), dialog->property("y").toReal(),
            dialog->property("width").toReal(), dialog->property("height").toReal());
        const QRectF titleRect = titleText->mapRectToScene(
            QRectF(0, 0, titleText->width(), titleText->height()));
        const QRectF contentRect = contentItem->mapRectToScene(
            QRectF(0, 0, contentItem->width(), contentItem->height()));

        const qreal topGap = titleRect.top() - dialogRect.top();
        const qreal leftInset = titleRect.left() - dialogRect.left();
        const qreal contentLeftInset = contentRect.left() - dialogRect.left();
        const qreal headerContentGap = contentRect.top() - titleRect.bottom();
        QVERIFY2(topGap >= 14.0 && topGap <= 26.0,
            qPrintable(QStringLiteral("topGap=%1 headerContentGap=%2").arg(topGap).arg(headerContentGap)));
        QVERIFY(qAbs(leftInset - contentLeftInset) <= 1.0);
        QVERIFY2(headerContentGap >= 12.0 && headerContentGap <= 22.0,
            qPrintable(QStringLiteral("headerContentGap=%1 topGap=%2").arg(headerContentGap).arg(topGap)));
    }

    void pairingRequestCardUsesAccentSurface()
    {
        QQmlApplicationEngine engine;
        QQmlPropertyMap repository;
        repository.insert("networkRunning", false);
        repository.insert("synchronizing", false);
        repository.insert("syncStatus", QStringLiteral("Локальный режим"));
        repository.insert("pairingCode", QString());
        repository.insert("discoveredDevices", QVariantList());
        repository.insert("devices", QVariantList());
        repository.insert("diarySnapshotOffer", QVariantMap());
        repository.insert("pairingRequests", QVariantList{QVariantMap{
            {QStringLiteral("id"), QStringLiteral("peer")},
            {QStringLiteral("name"), QStringLiteral("Телефон")},
            {QStringLiteral("address"), QStringLiteral("192.168.1.2")},
            {QStringLiteral("requestedAt"), QStringLiteral("20 дек. 2026, 16:58")},
        }});
        engine.rootContext()->setContextProperty(QStringLiteral("appRepository"), &repository);

        auto *theme = engine.singletonInstance<QObject *>(QStringLiteral("ThatDoIt"), QStringLiteral("Theme"));
        QVERIFY(theme != nullptr);
        theme->setProperty("dark", true);
        theme->setProperty("accentColor", QColor(QStringLiteral("#ffffff")));

        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/DevicesView.qml")));
        std::unique_ptr<QQuickItem> view(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY(view != nullptr);
        view->setWidth(500);
        view->setHeight(650);
        QTest::qWait(20);

        auto *card = findVisualChild(view.get(), QStringLiteral("pairingRequestCard"));
        QVERIFY(card != nullptr);
        QCOMPARE(card->property("color").value<QColor>(), theme->property("accentSoft").value<QColor>());
    }

    void accentSwatchesFitOneSymmetricPhoneRow()
    {
        loadMain();
        m_window->resize(360, 650);
        m_window->setProperty("currentPage", QStringLiteral("settings"));
        QTest::qWait(50);

        auto *row = m_window->findChild<QQuickItem *>(QStringLiteral("accentSwatchRow"));
        QVERIFY(row != nullptr);
        const QJSValue swatchesValue = row->property("swatches").value<QJSValue>();
        QVERIFY(swatchesValue.isArray());
        QCOMPARE(swatchesValue.property(QStringLiteral("length")).toInt(), m_adapter->accentPresets().size());
        QList<QQuickItem *> swatches;
        for (int index = 0; index < m_adapter->accentPresets().size(); ++index) {
            auto *swatch = qobject_cast<QQuickItem *>(swatchesValue.property(index).toQObject());
            QVERIFY(swatch != nullptr);
            swatches.push_back(swatch);
        }
        std::sort(swatches.begin(), swatches.end(), [](const QQuickItem *first, const QQuickItem *second) {
            return first->x() < second->x();
        });

        const qreal width = swatches.constFirst()->width();
        const qreal y = swatches.constFirst()->y();
        const qreal gap = swatches.at(1)->x() - swatches.constFirst()->x() - width;
        QVERIFY(width > 0);
        for (int index = 0; index < swatches.size(); ++index) {
            const QQuickItem *swatch = swatches.at(index);
            QVERIFY(swatch->isVisible());
            QVERIFY2(qAbs(swatch->width() - width) < 1.02,
                qPrintable(QStringLiteral("index=%1 width=%2 expected=%3")
                    .arg(index).arg(swatch->width()).arg(width)));
            QVERIFY(qAbs(swatch->y() - y) < 0.02);
            QVERIFY(swatch->x() >= 0);
            QVERIFY(swatch->x() + swatch->width() <= row->width() + 0.02);
            if (index > 0) {
                const QQuickItem *previous = swatches.at(index - 1);
                const qreal currentGap = swatch->x() - previous->x() - previous->width();
                QVERIFY(qAbs(currentGap - gap) < 1.02);
            }
        }
        QVERIFY(qAbs(swatches.constLast()->x() + swatches.constLast()->width() - row->width()) < 0.02);

        m_adapter->setThemeMode(QStringLiteral("dark"));
        QQuickItem *lastSwatch = swatches.constLast();
        QCOMPARE(lastSwatch->property("swatchColor").value<QColor>(), QColor(QStringLiteral("#ffffff")));
        QCOMPARE(lastSwatch->property("swatchName").toString(), QStringLiteral("Белый"));
        m_adapter->setThemeMode(QStringLiteral("light"));
        QCOMPARE(lastSwatch->property("swatchColor").value<QColor>(), QColor(QStringLiteral("#000000")));
        QCOMPARE(lastSwatch->property("swatchName").toString(), QStringLiteral("Чёрный"));
        QVERIFY(!m_adapter->effectiveDark());
        QVERIFY(lastSwatch->findChild<QQuickItem *>(QStringLiteral("swatchCheckMark")) != nullptr);
        const auto checkMark = lastSwatch->findChild<QQuickItem *>(QStringLiteral("swatchCheckMark"));
        QVERIFY(!checkMark->isVisible());

        m_adapter->setAccentColor(QStringLiteral("#000000"));
        QVERIFY(checkMark->isVisible());
        QCOMPARE(checkMark->property("color").value<QColor>(), QColor(QStringLiteral("#ffffff")));
        QVERIFY(!m_adapter->effectiveDark());
        m_adapter->setThemeMode(QStringLiteral("dark"));
        QCOMPARE(m_adapter->accentColor(), QStringLiteral("#ffffff"));
        QCOMPARE(lastSwatch->property("swatchColor").value<QColor>(), QColor(QStringLiteral("#ffffff")));
        QCOMPARE(checkMark->property("color").value<QColor>(), QColor(QStringLiteral("#14171d")));
        auto *theme = m_engine->singletonInstance<QObject *>(QStringLiteral("ThatDoIt"), QStringLiteral("Theme"));
        QVERIFY(theme != nullptr);
        QVERIFY(theme->property("dark").toBool());
    }

    void traySettingHidesWindowAndCloseCanBeIntercepted()
    {
        loadMain(true);
        m_window->setProperty("currentPage", QStringLiteral("settings"));
        m_window->resize(600, 900);
        QTest::qWait(50);
        QVERIFY(!m_window->findChild<QQuickItem *>(QStringLiteral("hideToTrayButton")));
        auto *closeSwitch = m_window->findChild<QQuickItem *>(QStringLiteral("closeToTraySwitch"));
        QVERIFY(closeSwitch);
        QVERIFY(!closeSwitch->property("checked").toBool());
        auto *showCompletedText = findTextItem(m_window->contentItem(), QStringLiteral("Показывать выполненные"));
        auto *closeToTrayText = findTextItem(m_window->contentItem(), QStringLiteral("Скрывать в трей при закрытии"));
        auto *appearanceHeader = findTextItem(m_window->contentItem(), QStringLiteral("Оформление"));
        QVERIFY(showCompletedText && closeToTrayText && appearanceHeader);
        QVERIFY(sceneRectOf(closeSwitch).top() > sceneRectOf(showCompletedText).top());
        QVERIFY(sceneRectOf(closeToTrayText).bottom() < sceneRectOf(appearanceHeader).top());

#if defined(Q_OS_WIN)
        auto *launchSwitch = m_window->findChild<QQuickItem *>(QStringLiteral("launchAtStartupSwitch"));
        auto *launchText = findTextItem(m_window->contentItem(), QStringLiteral("Запускать вместе с Windows"));
        QVERIFY(launchSwitch && launchText);
        QVERIFY(sceneRectOf(launchSwitch).top() > sceneRectOf(closeSwitch).top());
        QVERIFY(sceneRectOf(launchSwitch).bottom() < sceneRectOf(appearanceHeader).top());
        QVERIFY(!m_adapter->launchAtStartup());

        const QPoint launchCenter = centerOf(launchSwitch);
        QTest::mouseClick(m_window, Qt::LeftButton, Qt::NoModifier, launchCenter);
        QTRY_VERIFY(m_adapter->launchAtStartup());
        QTRY_VERIFY(launchSwitch->property("checked").toBool());

        QTest::mouseClick(m_window, Qt::LeftButton, Qt::NoModifier, launchCenter);
        QTRY_VERIFY(!m_adapter->launchAtStartup());
        QTRY_VERIFY(!launchSwitch->property("checked").toBool());
#endif

        m_adapter->setCloseToTray(true);
        QTRY_VERIFY(closeSwitch->property("checked").toBool());
        m_window->close();
        QTRY_VERIFY(!m_window->isVisible());
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QVERIFY(m_adapter->closeToTray());
    }

    void deleteAllDataRequiresConfirmationAndResetsViews()
    {
        loadMain();
        m_window->setProperty("currentPage", QStringLiteral("settings"));
        QTest::qWait(50);
        auto *deleteButton = m_window->findChild<QQuickItem *>(QStringLiteral("deleteAllDataButton"));
        auto *dialog = m_window->findChild<QObject *>(QStringLiteral("deleteAllDataDialog"));
        auto *confirmButton = m_window->findChild<QQuickItem *>(QStringLiteral("confirmDeleteAllDataButton"));
        QVERIFY(deleteButton && dialog && confirmButton);
        QCOMPARE(deleteButton->property("variant").toString(), QStringLiteral("danger"));
        QCOMPARE(confirmButton->property("variant").toString(), QStringLiteral("danger"));
        auto *dataHeader = findTextItem(m_window->contentItem(), QStringLiteral("Данные"));
        auto *aboutText = findTextItem(m_window->contentItem(), QStringLiteral("ThatDoIt test"));
        auto *deletionWarning = findTextItemPrefix(m_window->contentItem(),
            QStringLiteral("Удаление затрагивает только это устройство."));
        QVERIFY(dataHeader && aboutText && deletionWarning);
        QVERIFY(sceneRectOf(dataHeader).bottom() <= sceneRectOf(aboutText).top());
        QVERIFY(sceneRectOf(aboutText).bottom() <= sceneRectOf(deletionWarning).top());
        QVERIFY(sceneRectOf(deletionWarning).bottom() <= sceneRectOf(deleteButton).top());
        QVERIFY(m_adapter->spaces().size() > 1);
        const int entryCount = m_adapter->search(QStringLiteral("макет")).size();
        QVERIFY(entryCount > 0);

        QVERIFY(QMetaObject::invokeMethod(deleteButton, "clicked", Qt::DirectConnection));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close", Qt::DirectConnection));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QCOMPARE(m_adapter->search(QStringLiteral("макет")).size(), entryCount);
        QVERIFY(m_adapter->spaces().size() > 1);

        QVERIFY(QMetaObject::invokeMethod(deleteButton, "clicked", Qt::DirectConnection));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection));
        QTRY_COMPARE(m_adapter->spaces().size(), 1);
        QCOMPARE(m_adapter->diarySpaceId(), MockAppRepository::builtInDiaryId());
        QVERIFY(m_adapter->search(QStringLiteral("макет")).isEmpty());
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));
        QCOMPARE(m_window->property("selectedSpaceId").toString(), MockAppRepository::builtInDiaryId());
    }

    void homeSummaryCardAndPaletteContrast()
    {
        loadMain();
        auto *card = m_window->findChild<QQuickItem *>(QStringLiteral("homeSummaryCard"));
        auto *diaryButton = m_window->findChild<QQuickItem *>(QStringLiteral("homeDiaryButton"));
        QVERIFY(card && diaryButton);
        QCOMPARE(diaryButton->property("variant").toString(), QStringLiteral("primary"));
        QCOMPARE(diaryButton->property("text").toString(), QStringLiteral("Ежедневник"));

        auto *theme = m_engine->singletonInstance<QObject *>(QStringLiteral("ThatDoIt"), QStringLiteral("Theme"));
        QVERIFY(theme != nullptr);
        const QColor windowColor = theme->property("window").value<QColor>();
        const QColor accentColor = theme->property("accent").value<QColor>();
        QCOMPARE(card->property("color").value<QColor>(), windowColor);
        QVERIFY(card->property("color").value<QColor>() != accentColor);

        // Слои «жидкого кристалла» повторяют скругление карточки и не перекрывают рамку.
        const qreal cardRadius = card->property("radius").toReal();
        int roundedOverlays = 0;
        for (QQuickItem *child : card->childItems()) {
            if (!child->property("radius").isValid())
                continue;
            ++roundedOverlays;
            QVERIFY(child->property("radius").toReal() >= cardRadius - 1.5);
            QVERIFY(child->x() >= 1.0 - 0.01 && child->y() >= 1.0 - 0.01);
            QVERIFY(child->x() + child->width() <= card->width() - 1.0 + 0.01);
            QVERIFY(child->y() + child->height() <= card->height() - 1.0 + 0.01);
        }
        QCOMPARE(roundedOverlays, 3);

        const QVariantList presets = m_adapter->accentPresets();
        for (bool dark : {false, true}) {
            theme->setProperty("dark", dark);
            for (const QVariant &presetValue : presets) {
                const QColor presetColor(presetValue.toMap().value(QStringLiteral("color")).toString());
                theme->setProperty("accentColor", presetColor);
                const auto luminance = [](const QColor &color) {
                    const auto channel = [](qreal value) {
                        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
                    };
                    return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF())
                        + 0.0722 * channel(color.blueF());
                };
                const auto contrast = [theme, luminance](const char *first, const char *second) {
                    const qreal firstLum = luminance(theme->property(first).value<QColor>());
                    const qreal secondLum = luminance(theme->property(second).value<QColor>());
                    return (std::max(firstLum, secondLum) + 0.05) / (std::min(firstLum, secondLum) + 0.05);
                };
                const qreal accentContrast = contrast("accent", "accentForeground");
                QVERIFY2(accentContrast >= 4.5,
                    qPrintable(QStringLiteral("dark=%1 accent=%2 fg=%3 contrast=%4")
                        .arg(dark).arg(presetColor.name(), theme->property("accentForeground").toString())
                        .arg(accentContrast)));
                QVERIFY(contrast("accentHover", "accentForeground") >= 4.5);
                QVERIFY(contrast("text", "surface") >= 4.5);
                QVERIFY(contrast("textMuted", "surfaceMuted") >= 4.5);
                QVERIFY(contrast("accentText", "accentSoft") >= 4.5);
                QVERIFY(contrast("dangerForeground", "danger") >= 4.5);
                QVERIFY(contrast("dangerText", "dangerSoft") >= 4.5);
                const QColor sheen = theme->property("crystalHighlight").value<QColor>();
                QVERIFY(sheen.redF() > 0.95 && sheen.alphaF() > 0.1 && sheen.alphaF() < 1.0);
                QVERIFY(theme->property("crystalGlow").value<QColor>().alphaF() > 0.05);
            }
        }
    }
};

QTEST_MAIN(UiInteractionTest)

#include "tst_ui_interaction.moc"
