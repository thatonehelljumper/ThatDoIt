#include "ui/MockAppRepository.h"
#include "ui/RepositoryAdapter.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("ThatDoIt"));
    QCoreApplication::setApplicationVersion(QStringLiteral(THATDOIT_VERSION));
    QCoreApplication::setOrganizationName(QStringLiteral("ThatDoIt"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    // The QML adapter depends only on IAppRepository. T04 can replace this mock
    // with persistent storage without changing the screens.
    ThatDoIt::MockAppRepository mockRepository;
    ThatDoIt::RepositoryAdapter repositoryAdapter(
        &mockRepository, QStringLiteral(THATDOIT_VERSION));

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("appRepository"), &repositoryAdapter);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
        &app, [](QObject *object, const QUrl &url) {
            if (!object && url == QUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/Main.qml")))
                QCoreApplication::exit(1);
        }, Qt::QueuedConnection);

    const QUrl mainUrl(QStringLiteral("qrc:/qt/qml/ThatDoIt/Main.qml"));
    engine.load(mainUrl);
    if (engine.rootObjects().isEmpty())
        return 1;

    if (app.arguments().contains(QStringLiteral("--smoke-test")))
        QTimer::singleShot(750, &app, &QCoreApplication::quit);

    return app.exec();
}
