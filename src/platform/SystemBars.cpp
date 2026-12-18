#include "platform/SystemBars.h"

#include <QColor>

#if defined(Q_OS_ANDROID)
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace ThatDoIt {

void SystemBars::apply(const QString &statusBarColor, const QString &navigationBarColor,
                       bool lightStatusBarIcons, bool lightNavigationBarIcons)
{
#if defined(Q_OS_ANDROID)
    if (!QNativeInterface::QAndroidApplication::isActivityContext())
        return;

    auto toArgb = [](const QString &hex) -> jint {
        const QColor color(hex);
        if (!color.isValid())
            return 0xff000000;
        return jint((0xffu << 24) | (uint(color.red()) << 16)
            | (uint(color.green()) << 8) | uint(color.blue()));
    };

    QJniEnvironment environment;
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
    if (!window.isValid()) {
        if (environment->ExceptionCheck())
            environment->ExceptionClear();
        return;
    }

    const jint sdk = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");

    if (sdk < 35) {
        // До Android 15 (без принудительного edge-to-edge) полосы красятся напрямую.
        window.callMethod<void>("setStatusBarColor", "(I)V", toArgb(statusBarColor));
        window.callMethod<void>("setNavigationBarColor", "(I)V", toArgb(navigationBarColor));
        if (sdk >= 27)
            window.callMethod<void>("setNavigationBarContrastEnforced", "(Z)V", false);
    } else {
        // Android 15+ игнорирует цвета полос и рисует под ними контрастный
        // скрим: отключаем его. Саму полосу статуса красит QML (Qt рисует
        // поверх фона окна); фон окна — цвет навигации, виден под нижней
        // полосой на устройствах без полного edge-to-edge.
        if (sdk >= 29) {
            window.callMethod<void>("setStatusBarContrastEnforced", "(Z)V", false);
            window.callMethod<void>("setNavigationBarContrastEnforced", "(Z)V", false);
        }
        const QJniObject background("android/graphics/drawable/ColorDrawable", "(I)V",
            toArgb(navigationBarColor));
        window.callMethod<void>("setBackgroundDrawable",
            "(Landroid/graphics/drawable/Drawable;)V", background.object());
    }

    // Контраст иконок: WindowInsetsController на API 30+, флаги раньше.
    if (sdk >= 30) {
        const QJniObject controller = window.callObjectMethod(
            "getInsetsController", "()Landroid/view/WindowInsetsController;");
        if (controller.isValid()) {
            controller.callMethod<void>("setAppearanceLightStatusBars", "(Z)V",
                lightStatusBarIcons);
            controller.callMethod<void>("setAppearanceLightNavigationBars", "(Z)V",
                lightNavigationBarIcons);
        }
    } else {
        const QJniObject decorView = window.callObjectMethod(
            "getDecorView", "()Landroid/view/View;");
        if (decorView.isValid()) {
            jint flags = 0;
            // Флаги означают «светлый фон → тёмные иконки».
            if (sdk >= 23 && lightStatusBarIcons)
                flags |= 0x00002000; // SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
            if (sdk >= 26 && lightNavigationBarIcons)
                flags |= 0x00000010; // SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR
            decorView.callMethod<void>("setSystemUiVisibility", "(I)V", flags);
        }
    }

    if (environment->ExceptionCheck())
        environment->ExceptionClear();
#endif
}

void SystemBars::hapticTick()
{
#if defined(Q_OS_ANDROID)
    if (!QNativeInterface::QAndroidApplication::isActivityContext())
        return;
    QJniEnvironment environment;
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
    const QJniObject decorView = window.isValid()
        ? window.callObjectMethod("getDecorView", "()Landroid/view/View;") : QJniObject();
    if (decorView.isValid()) {
        decorView.callMethod<jboolean>("performHapticFeedback", "(II)Z",
            jint(4), jint(0)); // HapticFeedbackConstants.CLOCK_TICK
    }
    if (environment->ExceptionCheck())
        environment->ExceptionClear();
#endif
}

} // namespace ThatDoIt