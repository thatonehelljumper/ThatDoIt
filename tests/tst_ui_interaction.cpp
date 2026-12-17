#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"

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

using namespace ThatDoIt;

class UiInteractionTest final : public QObject
{
    Q_OBJECT

    QTemporaryDir m_settingsDirectory;
    std::unique_ptr<MockAppRepository> m_repository;
    std::unique_ptr<RepositoryAdapter> m_adapter;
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
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_engine->rootContext()->setContextProperty(QStringLiteral("appRepository"), m_adapter.get());
        m_engine->load(QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/Main.qml")));
        QVERIFY(!m_engine->rootObjects().isEmpty());
        m_window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().constFirst());
        QVERIFY(m_window != nullptr);
        m_window->setProperty("minimumHeight", 240);
        m_window->resize(500, 650);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("ThatDoItTests"));
        QCoreApplication::setApplicationName(QStringLiteral("UiInteraction"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
    }

    void init()
    {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void cleanup()
    {
        m_window = nullptr;
        m_engine.reset();
        m_adapter.reset();
        m_repository.reset();
        QCoreApplication::processEvents();
    }

    void drawerDesktopMouseDisabled()
    {
        loadMain();
        auto *drawer = m_window->findChild<QObject *>(QStringLiteral("navigationDrawer"));
        auto *touchOpenArea = m_window->findChild<QQuickItem *>(QStringLiteral("navigationTouchOpenArea"));
        QVERIFY(drawer != nullptr);
        QVERIFY(touchOpenArea != nullptr);
        QVERIFY(!drawer->property("interactive").toBool());
        QCOMPARE(drawer->property("dragMargin").toReal(), 0.0);
        QCOMPARE(touchOpenArea->x(), 48.0);
        QCOMPARE(touchOpenArea->width(), 80.0);
        QCOMPARE(touchOpenArea->property("openFraction").toReal(), 0.24);
        QVERIFY(!touchOpenArea->isVisible());
        QCOMPARE(m_window->property("currentPage").toString(), QStringLiteral("home"));

        dragMouse(m_window, QPoint(20, 300), QPoint(260, 300));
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
        QCOMPARE(drawer->property("dragMargin").toReal(), 0.0);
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

        button->setFocus(true, Qt::TabFocusReason);
        QTRY_VERIFY(button->property("activeFocus").toBool());
        button->setFocus(false, Qt::TabFocusReason);
        QTRY_VERIFY(!button->property("activeFocus").toBool());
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
};

QTEST_MAIN(UiInteractionTest)

#include "tst_ui_interaction.moc"
