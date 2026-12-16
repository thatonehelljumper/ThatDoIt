#pragma once

#include "core/Id.h"

#include <QByteArray>
#include <QSslCertificate>
#include <QSslKey>
#include <QString>

namespace ThatDoIt {

class DeviceIdentity
{
public:
    bool open(const QString &dataDirectory, const Id &deviceId, QString *errorMessage = nullptr);

    [[nodiscard]] const Id &deviceId() const { return m_deviceId; }
    [[nodiscard]] const QByteArray &certificateDer() const { return m_certificateDer; }
    [[nodiscard]] QSslCertificate certificate() const;
    [[nodiscard]] QSslKey privateKey() const;
    [[nodiscard]] QString fingerprint() const;

    [[nodiscard]] static QString fingerprintForCertificate(const QByteArray &certificateDer);

private:
    Id m_deviceId;
    QByteArray m_certificateDer;
    QByteArray m_privateKeyDer;
};

} // namespace ThatDoIt
