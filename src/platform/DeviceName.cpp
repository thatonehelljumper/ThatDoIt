#include "platform/DeviceName.h"

#include <QHostInfo>

#if defined(Q_OS_ANDROID)
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace ThatDoIt {

#if defined(Q_OS_ANDROID)
namespace {

QString androidDeviceModel()
{
    QJniEnvironment environment;
    const QJniObject model = QJniObject::getStaticObjectField<jstring>(
        "android/os/Build", "MODEL");
    if (environment->ExceptionCheck())
        environment->ExceptionClear();
    if (!model.isValid())
        return {};
    const QString value = model.toString().trimmed();
    return value == QLatin1String("unknown") ? QString() : value;
}

} // namespace
#endif

QString defaultDeviceName()
{
#if defined(Q_OS_ANDROID)
    const QString model = androidDeviceModel();
    if (!model.isEmpty())
        return model.left(120);
#endif
    const QString hostName = QHostInfo::localHostName().trimmed();
    return hostName.isEmpty() ? QStringLiteral("ThatDoIt") : hostName.left(120);
}

} // namespace ThatDoIt
