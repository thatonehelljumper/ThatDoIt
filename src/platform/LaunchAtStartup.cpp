#include "platform/LaunchAtStartup.h"

#include <QCoreApplication>
#include <QDir>

#if defined(Q_OS_WIN)
#include <QSettings>
#endif

namespace ThatDoIt {

#if defined(Q_OS_WIN)
namespace {

QString runKeyPath()
{
    const QString overridePath = qEnvironmentVariable("THATDOIT_AUTOSTART_RUN_KEY").trimmed();
    if (!overridePath.isEmpty())
        return overridePath;
    return QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
}

QString valueName()
{
    return QStringLiteral("ThatDoIt");
}

QString launchCommand()
{
    return QStringLiteral("\"") + QDir::toNativeSeparators(QCoreApplication::applicationFilePath())
        + QStringLiteral("\"");
}

} // namespace
#endif

bool launchAtStartupEnabled()
{
#if defined(Q_OS_WIN)
    QSettings settings(runKeyPath(), QSettings::NativeFormat);
    return !settings.value(valueName()).toString().trimmed().isEmpty();
#else
    return false;
#endif
}

bool setLaunchAtStartupEnabled(bool enabled)
{
#if defined(Q_OS_WIN)
    QSettings settings(runKeyPath(), QSettings::NativeFormat);
    if (enabled)
        settings.setValue(valueName(), launchCommand());
    else
        settings.remove(valueName());
    settings.sync();
    return settings.status() == QSettings::NoError;
#else
    Q_UNUSED(enabled);
    return false;
#endif
}

} // namespace ThatDoIt
