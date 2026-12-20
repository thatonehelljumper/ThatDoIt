#include "platform/SystemBars.h"

#include <QColor>

#include <cmath>

#if defined(Q_OS_ANDROID)
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace ThatDoIt {

void SystemBars::apply(const QString &navigationBarColor)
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
    auto isLightBackground = [](const QString &hex) {
        const QColor color(hex);
        if (!color.isValid())
            return false;
        const auto channel = [](qreal value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        const qreal luminance = 0.2126 * channel(color.redF())
            + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
        return 1.05 / (luminance + 0.05) >= 4.5;
    };

    const bool darkNavigationBarIcons = isLightBackground(navigationBarColor);

    QJniEnvironment environment;
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
    if (!window.isValid()) {
        if (environment->ExceptionCheck())
            environment->ExceptionClear();
        return;
    }

    const jint sdk = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");

    window.callMethod<void>("setNavigationBarColor", "(I)V", toArgb(navigationBarColor));
    if (sdk >= 29)
        window.callMethod<void>("setNavigationBarContrastEnforced", "(Z)V", false);
    if (sdk >= 35) {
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
            controller.callMethod<void>("setAppearanceLightNavigationBars", "(Z)V",
                darkNavigationBarIcons);
        }
    } else {
        const QJniObject decorView = window.callObjectMethod(
            "getDecorView", "()Landroid/view/View;");
        if (decorView.isValid()) {
            jint flags = decorView.callMethod<jint>("getSystemUiVisibility", "()I");
            flags &= ~0x00000010; // SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR
            if (sdk >= 26 && darkNavigationBarIcons)
                flags |= 0x00000010;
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