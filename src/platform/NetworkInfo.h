#pragma once

#include <QObject>
#include <QString>

class QTimer;

namespace ThatDoIt {

class NetworkInfo final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString wifiSsid READ wifiSsid NOTIFY wifiSsidChanged)
    Q_DISABLE_COPY(NetworkInfo)

public:
    explicit NetworkInfo(QObject *parent = nullptr);
    ~NetworkInfo() override = default;

    [[nodiscard]] QString wifiSsid() const { return m_wifiSsid; }

    // requestPermission имеет смысл только на Android при открытии экрана устройств;
    // фоновые опросы и Windows никогда не запрашивают разрешения.
    Q_INVOKABLE void refresh(bool requestPermission = false);

signals:
    void wifiSsidChanged();

private:
    QString m_wifiSsid;
    QTimer *m_pollTimer = nullptr;
};

} // namespace ThatDoIt
