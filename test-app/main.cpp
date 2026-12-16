#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("ThatDoIt Test"));
    QGuiApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QGuiApplication::setOrganizationName(QStringLiteral("ThatDoIt"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("systemDescription"),
        QSysInfo::prettyProductName() + QStringLiteral(" · ") + QSysInfo::currentCpuArchitecture());
    engine.rootContext()->setContextProperty(QStringLiteral("qtVersion"), QStringLiteral(QT_VERSION_STR));

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
        &app, [](QObject *object, const QUrl &url) {
            if (!object)
                QCoreApplication::exit(1);
        }, Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/ThatDoItTest/Main.qml")));

    if (app.arguments().contains(QStringLiteral("--smoke-test")))
        QTimer::singleShot(1500, &app, &QCoreApplication::quit);

    return app.exec();
}
