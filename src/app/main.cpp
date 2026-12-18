#include "storage/SqliteRepository.h"
#include "sync/lan/LanSyncNode.h"
#include "platform/AndroidGestures.h"
#include "platform/DatePicker.h"
#include "platform/InputFocusFilter.h"
#include "platform/SystemBars.h"
#include "ui/RepositoryAdapter.h"

#include <QApplication>
#include <QLocale>
#include <QMessageBox>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>

int main(int argc, char *argv[])
{
#if defined(Q_OS_ANDROID)
    // Qt иначе вызывает exit() сразу после main(), пока HWUI ещё завершает задачи Activity.
    qputenv("QT_ANDROID_NO_EXIT_CALL", "1");
#endif
    QApplication app(argc, argv);
    // Интерфейс всегда на русском: фиксируем локаль форматирования дат,
    // чтобы Qt.formatDate() в QML не зависел от системной локали ОС.
    QLocale::setDefault(QLocale(QLocale::Russian, QLocale::Russia));
    QCoreApplication::setApplicationName(QStringLiteral("ThatDoIt"));
    QCoreApplication::setApplicationVersion(QStringLiteral(THATDOIT_VERSION));
    QCoreApplication::setOrganizationName(QStringLiteral("ThatDoIt"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    ThatDoIt::SqliteRepository repository;
    QString storageError;
    if (!repository.open(&storageError)) {
        QMessageBox::critical(nullptr, QStringLiteral("ThatDoIt"),
            QObject::tr("Не удалось открыть локальное хранилище.\n%1").arg(storageError));
        return 1;
    }

    ThatDoIt::LanSyncNode syncNode(repository);
    ThatDoIt::RepositoryAdapter repositoryAdapter(
        &repository, QStringLiteral(THATDOIT_VERSION), &syncNode);
    syncNode.setLocalDeviceName(repositoryAdapter.deviceName());
    repositoryAdapter.startNetwork();

    ThatDoIt::SystemBars systemBars;
    // Первичная окраска системных полос Android до загрузки QML,
    // чтобы не было белой вспышки; дальше цвета догоняет Main.qml.
    systemBars.apply(repositoryAdapter.accentColor(),
        repositoryAdapter.effectiveDark() ? QStringLiteral("#111318") : QStringLiteral("#f4f5f7"),
        false, !repositoryAdapter.effectiveDark());

    ThatDoIt::AndroidGestures androidGestures;
    app.installEventFilter(&androidGestures);
    ThatDoIt::InputFocusFilter inputFocusFilter;
    app.installEventFilter(&inputFocusFilter);
    ThatDoIt::DatePicker datePicker;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("appRepository"), &repositoryAdapter);
    engine.rootContext()->setContextProperty(QStringLiteral("systemBars"), &systemBars);
    engine.rootContext()->setContextProperty(QStringLiteral("androidGestures"), &androidGestures);
    engine.rootContext()->setContextProperty(QStringLiteral("datePicker"), &datePicker);
    QObject::connect(&app, &QCoreApplication::aboutToQuit,
        &repositoryAdapter, &ThatDoIt::RepositoryAdapter::shutdown);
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
