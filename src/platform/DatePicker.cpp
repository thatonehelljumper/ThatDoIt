#include "platform/DatePicker.h"

#include <QDate>
#include <QPointer>

#if defined(Q_OS_ANDROID)
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#endif

namespace ThatDoIt {

#if defined(Q_OS_ANDROID)
QPointer<DatePicker> activeDatePicker;

void clearAndroidDatePickerException()
{
    QJniEnvironment environment;
    if (environment->ExceptionCheck())
        environment->ExceptionClear();
}

QJniObject currentAndroidActivity()
{
    const QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/ThatDoItActivity", "currentActivity",
        "()Landroid/app/Activity;");
    clearAndroidDatePickerException();
    return activity;
}
#endif

DatePicker::~DatePicker()
{
#if defined(Q_OS_ANDROID)
    if (activeDatePicker == this)
        activeDatePicker.clear();
    if (!QNativeInterface::QAndroidApplication::isActivityContext())
        return;
    const jlong owner = static_cast<jlong>(reinterpret_cast<qintptr>(this));
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([owner]() {
        QJniObject::callStaticMethod<void>("org/qtproject/example/ThatDoIt/DatePicker",
            "dismiss", "(J)V", owner);
        clearAndroidDatePickerException();
    });
#endif
}

bool DatePicker::pickDate(const QString &dateIso)
{
#if defined(Q_OS_ANDROID)
    if (!currentAndroidActivity().isValid())
        return false;
    QDate initialDate = QDate::fromString(dateIso, Qt::ISODate);
    if (!initialDate.isValid())
        initialDate = QDate::currentDate();
    activeDatePicker = this;
    QPointer<DatePicker> guard(this);
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([guard, initialDate]() {
        if (!guard || activeDatePicker != guard)
            return;
        const QJniObject activity = currentAndroidActivity();
        if (!activity.isValid())
            return;
        QJniObject::callStaticMethod<void>("org/qtproject/example/ThatDoIt/DatePicker",
            "show", "(Landroid/app/Activity;IIIJ)V", activity.object(),
            jint(initialDate.year()), jint(initialDate.month() - 1), jint(initialDate.day()),
            static_cast<jlong>(reinterpret_cast<qintptr>(guard.data())));
        clearAndroidDatePickerException();
    });
    return true;
#else
    Q_UNUSED(dateIso)
    return false;
#endif
}

} // namespace ThatDoIt

#if defined(Q_OS_ANDROID)
extern "C" JNIEXPORT void JNICALL
Java_org_qtproject_example_ThatDoIt_DatePicker_onDateSelected(
    JNIEnv *, jclass, jlong owner, jint year, jint month, jint day)
{
    auto *picker = reinterpret_cast<ThatDoIt::DatePicker *>(static_cast<qintptr>(owner));
    if (!picker || ThatDoIt::activeDatePicker != picker)
        return;
    ThatDoIt::activeDatePicker.clear();
    const QDate date(year, month, day);
    if (!date.isValid())
        return;
    const QString dateIso = date.toString(Qt::ISODate);
    QMetaObject::invokeMethod(picker, [picker, dateIso]() {
        emit picker->dateSelected(dateIso);
    }, Qt::QueuedConnection);
}
#endif
