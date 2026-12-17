#include "platform/SystemTheme.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QStyleHints>

#if defined(Q_OS_ANDROID)
#include <QJniObject>
#endif

namespace ThatDoIt {

Qt::ColorScheme querySystemColorScheme()
{
    if (qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
        if (scheme != Qt::ColorScheme::Unknown)
            return scheme;
    }
#if defined(Q_OS_ANDROID)
    if (QNativeInterface::QAndroidApplication::isActivityContext()) {
        const QJniObject context(QNativeInterface::QAndroidApplication::context().object());
        const QJniObject serviceName = QJniObject::fromString(QStringLiteral("uimode"));
        const QJniObject uiModeManager = context.callObjectMethod(
            "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;", serviceName.object<jstring>());
        if (uiModeManager.isValid()) {
            const jint nightMode = uiModeManager.callMethod<jint>("getCurrentModeType");
            if (nightMode == 1)
                return Qt::ColorScheme::Light;
            if (nightMode == 2)
                return Qt::ColorScheme::Dark;
        }
    }
#endif
    return Qt::ColorScheme::Unknown;
}

} // namespace ThatDoIt
