#include "platform/NetworkInfo.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QTimer>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wlanapi.h>
#endif

#if defined(Q_OS_ANDROID)
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace ThatDoIt {

namespace {

#if defined(Q_OS_WIN)
QString queryWifiSsid(bool /*requestPermission*/)
{
    DWORD negotiatedVersion = 0;
    HANDLE handle = nullptr;
    if (WlanOpenHandle(2, nullptr, &negotiatedVersion, &handle) != ERROR_SUCCESS || !handle)
        return {};

    QString result;
    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(handle, nullptr, &interfaces) == ERROR_SUCCESS && interfaces) {
        for (DWORD i = 0; i < interfaces->dwNumberOfItems && result.isEmpty(); ++i) {
            const WLAN_INTERFACE_INFO &iface = interfaces->InterfaceInfo[i];
            if (iface.isState != wlan_interface_state_connected)
                continue;

            DWORD dataSize = 0;
            WLAN_CONNECTION_ATTRIBUTES *attributes = nullptr;
            if (WlanQueryInterface(handle, &iface.InterfaceGuid,
                    wlan_intf_opcode_current_connection, nullptr, &dataSize,
                    reinterpret_cast<void **>(&attributes), nullptr) != ERROR_SUCCESS
                || !attributes) {
                continue;
            }
            if (dataSize >= sizeof(WLAN_CONNECTION_ATTRIBUTES)) {
                const DOT11_SSID &ssid = attributes->wlanAssociationAttributes.dot11Ssid;
                if (ssid.uSSIDLength > 0 && ssid.uSSIDLength <= DOT11_SSID_MAX_LENGTH) {
                    result = QString::fromUtf8(
                        reinterpret_cast<const char *>(ssid.ucSSID),
                        static_cast<int>(ssid.uSSIDLength));
                }
            }
            WlanFreeMemory(attributes);
        }
        WlanFreeMemory(interfaces);
    }
    WlanCloseHandle(handle, nullptr);
    return result;
}
#elif defined(Q_OS_ANDROID)
void clearJniException(QJniEnvironment &environment)
{
    if (environment->ExceptionCheck())
        environment->ExceptionClear();
}

QString queryWifiSsid(bool requestPermission)
{
    QJniEnvironment environment;
    const QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/ThatDoItActivity", "currentActivity",
        "()Landroid/app/Activity;");
    clearJniException(environment);
    if (!activity.isValid())
        return {};

    const QJniObject ssid = QJniObject::callStaticObjectMethod(
        "org/qtproject/example/ThatDoIt/WifiSsid", "getSsid",
        "(Landroid/app/Activity;Z)Ljava/lang/String;", activity.object(),
        static_cast<jboolean>(requestPermission ? JNI_TRUE : JNI_FALSE));
    clearJniException(environment);
    if (!ssid.isValid())
        return {};
    return ssid.toString().trimmed();
}
#else
QString queryWifiSsid(bool /*requestPermission*/)
{
    return {};
}
#endif

} // namespace

NetworkInfo::NetworkInfo(QObject *parent)
    : QObject(parent)
    , m_pollTimer(new QTimer(this))
{
    m_pollTimer->setInterval(2000);
    m_pollTimer->setSingleShot(false);
    connect(m_pollTimer, &QTimer::timeout, this, [this]() {
        if (!qGuiApp || qGuiApp->applicationState() == Qt::ApplicationActive)
            refresh(false);
    });
    m_pollTimer->start();
    if (qGuiApp) {
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this,
            [this](Qt::ApplicationState state) {
                if (state == Qt::ApplicationActive)
                    refresh(false);
            });
    }
    refresh(false);
}

void NetworkInfo::refresh(bool requestPermission)
{
    const QString ssid = queryWifiSsid(requestPermission);
    if (ssid == m_wifiSsid)
        return;
    m_wifiSsid = ssid;
    emit wifiSsidChanged();
}

} // namespace ThatDoIt
