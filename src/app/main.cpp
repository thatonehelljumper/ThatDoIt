#include "storage/SqliteRepository.h"
#include "sync/lan/LanSyncNode.h"
#include "platform/AndroidGestures.h"
#include "platform/DatePicker.h"
#include "platform/InputFocusFilter.h"
#include "platform/NetworkInfo.h"
#include "platform/SystemBars.h"
#include "ui/RepositoryAdapter.h"

#include <QApplication>
#include <QAction>
#include <QDir>
#include <QIcon>
#include <QLocale>
#include <QMessageBox>
#include <QMenu>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <memory>

namespace {

class SmokeStoragePaths final : public ThatDoIt::IStoragePaths
{
public:
    explicit SmokeStoragePaths(QString path)
        : m_path(std::move(path))
    {
    }

    [[nodiscard]] QString dataDirectory() const override { return m_path; }

private:
    QString m_path;
};

} // namespace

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
    // Иконка окна/панели задач на десктопе (на Android используется лаунчерная).
    app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/ThatDoIt/icons/app.png")));

    const bool smokeTest = app.arguments().contains(QStringLiteral("--smoke-test"));
    std::unique_ptr<QTemporaryDir> smokeDirectory;
    std::unique_ptr<ThatDoIt::IStoragePaths> storagePaths;
    if (smokeTest) {
        smokeDirectory = std::make_unique<QTemporaryDir>();
        if (!smokeDirectory->isValid())
            return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
            QDir(smokeDirectory->path()).filePath(QStringLiteral("settings")));
        storagePaths = std::make_unique<SmokeStoragePaths>(smokeDirectory->path());
    } else {
        storagePaths = std::make_unique<ThatDoIt::StandardStoragePaths>();
    }

    ThatDoIt::SqliteRepository repository(std::move(storagePaths));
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
    if (!smokeTest)
        repositoryAdapter.startNetwork();

    ThatDoIt::SystemBars systemBars;
    // Первичная окраска нижней системной полосы Android до загрузки QML,
    // чтобы не было белой вспышки; дальше цвет догоняет Main.qml.
    systemBars.apply(
        repositoryAdapter.effectiveDark() ? QStringLiteral("#0f1116") : QStringLiteral("#eef0f4"));

    ThatDoIt::AndroidGestures androidGestures;
    app.installEventFilter(&androidGestures);
    ThatDoIt::InputFocusFilter inputFocusFilter;
    app.installEventFilter(&inputFocusFilter);
    ThatDoIt::DatePicker datePicker;
    ThatDoIt::NetworkInfo networkInfo;

#ifndef Q_OS_ANDROID
    QSystemTrayIcon trayIcon;
    QMenu trayMenu;
    QAction openAction(QObject::tr("Открыть"), &trayMenu);
    QAction hideAction(QObject::tr("Скрыть"), &trayMenu);
    QAction quitAction(QObject::tr("Выход"), &trayMenu);
    trayMenu.addAction(&openAction);
    trayMenu.addAction(&hideAction);
    trayMenu.addSeparator();
    trayMenu.addAction(&quitAction);
    trayIcon.setIcon(app.windowIcon());
    trayIcon.setToolTip(QStringLiteral("ThatDoIt"));
    trayIcon.setContextMenu(&trayMenu);
    const bool trayIconAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    if (trayIconAvailable)
        trayIcon.show();
#endif

    QQmlApplicationEngine engine;
#ifndef Q_OS_ANDROID
    engine.rootContext()->setContextProperty(QStringLiteral("trayIconAvailable"), trayIconAvailable);
#endif
    engine.rootContext()->setContextProperty(QStringLiteral("appRepository"), &repositoryAdapter);
    engine.rootContext()->setContextProperty(QStringLiteral("systemBars"), &systemBars);
    engine.rootContext()->setContextProperty(QStringLiteral("androidGestures"), &androidGestures);
    engine.rootContext()->setContextProperty(QStringLiteral("datePicker"), &datePicker);
    engine.rootContext()->setContextProperty(QStringLiteral("networkInfo"), &networkInfo);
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

#ifndef Q_OS_ANDROID
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    auto showWindow = [window] {
        if (window->visibility() == QWindow::Minimized)
            window->showNormal();
        else
            window->show();
        window->raise();
        window->requestActivate();
    };
    QObject::connect(&openAction, &QAction::triggered, &app, showWindow);
    QObject::connect(&hideAction, &QAction::triggered, &app, [window] { window->hide(); });
    QObject::connect(&trayIcon, &QSystemTrayIcon::activated, &app,
        [showWindow](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                showWindow();
        });
    QObject::connect(&quitAction, &QAction::triggered, &app, [&app, &repositoryAdapter, &trayIcon] {
        repositoryAdapter.shutdown();
        trayIcon.hide();
        app.quit();
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &trayIcon, &QSystemTrayIcon::hide);
#endif

    if (smokeTest)
        QTimer::singleShot(750, &app, &QCoreApplication::quit);

    return app.exec();
}
