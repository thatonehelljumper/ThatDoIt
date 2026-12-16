#include "sync/lan/DeviceIdentity.h"

#include "platform/SelfSignedCertificate.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSaveFile>

namespace ThatDoIt {
namespace {

bool reject(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

} // namespace

bool DeviceIdentity::open(const QString &dataDirectory, const Id &deviceId, QString *errorMessage)
{
    if (!isValidId(deviceId) || dataDirectory.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("Cannot initialize the device synchronization identity."));
    if (!QDir().mkpath(dataDirectory))
        return reject(errorMessage, QStringLiteral("Cannot create the synchronization identity directory."));

    const QString path = QDir(dataDirectory).filePath(QStringLiteral("device-sync.key"));
    if (QFile::exists(path)) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return reject(errorMessage, QStringLiteral("Cannot read the device synchronization key."));
        const QList<QByteArray> lines = file.readAll().split('\n');
        const bool validLineCount = lines.size() == 4
            || (lines.size() == 5 && lines.constLast().isEmpty());
        if (!validLineCount || lines.at(0) != QByteArrayLiteral("TDIKEY2")
            || lines.at(1) != deviceId.toUtf8()) {
            return reject(errorMessage, QStringLiteral("The device synchronization key is invalid or belongs to another device."));
        }
        m_certificateDer = QByteArray::fromBase64(lines.at(2));
        m_privateKeyDer = QByteArray::fromBase64(lines.at(3));
        if (certificate().isNull() || privateKey().isNull())
            return reject(errorMessage, QStringLiteral("The stored device certificate or private key is invalid."));
    } else {
        const auto generated = SelfSignedCertificate::generate(deviceId, errorMessage);
        if (!generated)
            return false;
        m_certificateDer = generated->certificateDer;
        m_privateKeyDer = generated->privateKeyDer;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return reject(errorMessage, QStringLiteral("Cannot create the device synchronization key."));
        file.write("TDIKEY2\n");
        file.write(deviceId.toUtf8());
        file.write("\n");
        file.write(m_certificateDer.toBase64());
        file.write("\n");
        file.write(m_privateKeyDer.toBase64());
        file.write("\n");
        if (!file.commit())
            return reject(errorMessage, QStringLiteral("Cannot save the device synchronization key."));
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    m_deviceId = deviceId;
    if (errorMessage)
        errorMessage->clear();
    return true;
}

QSslCertificate DeviceIdentity::certificate() const
{
    return QSslCertificate(m_certificateDer, QSsl::Der);
}

QSslKey DeviceIdentity::privateKey() const
{
    return QSslKey(m_privateKeyDer, QSsl::Rsa, QSsl::Der, QSsl::PrivateKey);
}

QString DeviceIdentity::fingerprint() const
{
    return fingerprintForCertificate(m_certificateDer);
}

QString DeviceIdentity::fingerprintForCertificate(const QByteArray &certificateDer)
{
    if (certificateDer.isEmpty() || QSslCertificate(certificateDer, QSsl::Der).isNull())
        return {};
    return QString::fromLatin1(QCryptographicHash::hash(certificateDer, QCryptographicHash::Sha256).toHex());
}

} // namespace ThatDoIt
