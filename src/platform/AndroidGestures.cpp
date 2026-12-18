#include "platform/AndroidGestures.h"

#include <QCoreApplication>
#include <QEvent>
#include <QKeyEvent>

#if defined(Q_OS_ANDROID)
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace ThatDoIt {

void AndroidGestures::setBackEnabled(bool enabled)
{
    if (m_backEnabled == enabled)
        return;
    m_backEnabled = enabled;
    m_consumeBackRelease = false;
    emit backEnabledChanged();
}

void AndroidGestures::setEdgeSwipeZones(bool leftEnabled, bool rightEnabled, int edgeWidthDp)
{
#if defined(Q_OS_ANDROID)
    if (!QNativeInterface::QAndroidApplication::isActivityContext())
        return;

    QNativeInterface::QAndroidApplication::runOnAndroidMainThread(
        [leftEnabled, rightEnabled, edgeWidthDp]() {
            if (!QNativeInterface::QAndroidApplication::isActivityContext())
                return;

            QJniEnvironment environment;
            const QJniObject activity = QNativeInterface::QAndroidApplication::context();
            const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
            const QJniObject decorView = window.isValid()
                ? window.callObjectMethod("getDecorView", "()Landroid/view/View;") : QJniObject();
            if (!decorView.isValid()) {
                if (environment->ExceptionCheck())
                    environment->ExceptionClear();
                return;
            }

            const jint sdk = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");
            if (sdk < 29)
                return;

            const jint viewWidth = decorView.callMethod<jint>("getWidth", "()I");
            const jint viewHeight = decorView.callMethod<jint>("getHeight", "()I");
            if (viewWidth <= 0 || viewHeight <= 0)
                return;

            const QJniObject resources = decorView.callObjectMethod(
                "getResources", "()Landroid/content/res/Resources;");
            const QJniObject metrics = resources.callObjectMethod(
                "getDisplayMetrics", "()Landroid/util/DisplayMetrics;");
            if (!metrics.isValid()) {
                if (environment->ExceptionCheck())
                    environment->ExceptionClear();
                return;
            }
            const jfloat density = metrics.getField<jfloat>("density");
            const jint edgeWidth = qMax(1, qRound(edgeWidthDp * density));

            // Android ограничивает высоту исключения 200 dp на край: резервируем
            // центральную зону большого пальца, а верх и низ оставляем системному Back.
            const jint maxExclusionHeight = qRound(200.0f * density);
            const jint centerY = viewHeight / 2;
            const jint top = qMax(0, centerY - maxExclusionHeight / 2);
            const jint bottom = qMin(viewHeight, centerY + maxExclusionHeight / 2);

            const QJniObject list("java/util/ArrayList", "()V");
            auto addRect = [&](jint left, jint right) {
                const QJniObject rect("android/graphics/Rect", "(IIII)V",
                    left, top, right, bottom);
                list.callMethod<jboolean>("add", "(Ljava/lang/Object;)Z", rect.object());
            };
            if (leftEnabled)
                addRect(0, edgeWidth);
            if (rightEnabled)
                addRect(viewWidth - edgeWidth, viewWidth);

            decorView.callMethod<void>("setSystemGestureExclusionRects", "(Ljava/util/List;)V",
                list.object());

            if (environment->ExceptionCheck())
                environment->ExceptionClear();
        });
#else
    Q_UNUSED(leftEnabled)
    Q_UNUSED(rightEnabled)
    Q_UNUSED(edgeWidthDp)
#endif
}

void AndroidGestures::moveToBackground()
{
#if defined(Q_OS_ANDROID)
    if (!QNativeInterface::QAndroidApplication::isActivityContext())
        return;

    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() {
        if (!QNativeInterface::QAndroidApplication::isActivityContext())
            return;

        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid())
            activity.callMethod<jboolean>("moveTaskToBack", "(Z)Z", jboolean(true));

        QJniEnvironment environment;
        if (environment->ExceptionCheck())
            environment->ExceptionClear();
    });
#endif
}

bool AndroidGestures::eventFilter(QObject *watched, QEvent *event)
{
#if defined(Q_OS_ANDROID)
    if (m_backEnabled && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Back) {
            if (event->type() == QEvent::KeyPress) {
                if (!keyEvent->isAutoRepeat()) {
                    m_consumeBackRelease = true;
                    emit backPressed();
                }
            } else {
                const bool consume = m_consumeBackRelease;
                m_consumeBackRelease = false;
                if (!consume)
                    return false;
            }
            return true;
        }
    }
#endif
    return QObject::eventFilter(watched, event);
}

} // namespace ThatDoIt
