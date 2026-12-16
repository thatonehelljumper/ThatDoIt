#include "platform/SelfSignedCertificate.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSslCertificate>
#include <QSslKey>
#include <QtGlobal>

#if defined(Q_OS_WIN)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ncrypt.h>
#elif defined(Q_OS_ANDROID)
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace ThatDoIt {
namespace {

QByteArray derLength(qsizetype length)
{
    if (length < 128)
        return QByteArray(1, static_cast<char>(length));
    QByteArray bytes;
    while (length > 0) {
        bytes.prepend(static_cast<char>(length & 0xff));
        length >>= 8;
    }
    return QByteArray(1, static_cast<char>(0x80 | bytes.size())) + bytes;
}

QByteArray der(char tag, const QByteArray &content)
{
    return QByteArray(1, tag) + derLength(content.size()) + content;
}

QByteArray derSequence(std::initializer_list<QByteArray> values)
{
    QByteArray content;
    for (const QByteArray &value : values)
        content += value;
    return der(0x30, content);
}

QByteArray derInteger(QByteArray value)
{
    while (value.size() > 1 && value.at(0) == '\0')
        value.remove(0, 1);
    if (value.isEmpty())
        value = QByteArray(1, '\0');
    if (static_cast<quint8>(value.at(0)) & 0x80)
        value.prepend('\0');
    return der(0x02, value);
}

QByteArray derInteger(quint64 value)
{
    QByteArray bytes;
    do {
        bytes.prepend(static_cast<char>(value & 0xff));
        value >>= 8;
    } while (value != 0);
    return derInteger(bytes);
}

QByteArray sha256RsaAlgorithm()
{
    return derSequence({QByteArray::fromHex("06092a864886f70d01010b"), der(0x05, {})});
}

QByteArray certificateName(const Id &deviceId)
{
    return derSequence({der(0x31, derSequence({
        QByteArray::fromHex("0603550403"), der(0x0c, deviceId.toUtf8())}))});
}

QByteArray certificateTbs(const Id &deviceId, const QByteArray &publicKeyInfo)
{
    QByteArray serial(16, Qt::Uninitialized);
    for (char &byte : serial)
        byte = static_cast<char>(QRandomGenerator::system()->generate() & 0xff);
    serial[0] = static_cast<char>(static_cast<quint8>(serial.at(0)) & 0x7f);
    if (serial.constData()[0] == '\0')
        serial[0] = '\x01';

    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QByteArray notBefore = now.addDays(-1).toString(QStringLiteral("yyMMddHHmmss'Z'")).toLatin1();
    const QByteArray notAfter = QDateTime(QDate(2035, 1, 1), QTime(0, 0), Qt::UTC)
        .toString(QStringLiteral("yyMMddHHmmss'Z'")).toLatin1();
    return derSequence({
        der(static_cast<char>(0xa0), derInteger(2)),
        derInteger(serial),
        sha256RsaAlgorithm(),
        certificateName(deviceId),
        derSequence({der(0x17, notBefore), der(0x17, notAfter)}),
        certificateName(deviceId),
        publicKeyInfo,
    });
}

bool validateResult(const GeneratedCertificate &result, QString *errorMessage)
{
    const QSslCertificate certificate(result.certificateDer, QSsl::Der);
    const QSslKey privateKey(result.privateKeyDer, QSsl::Rsa, QSsl::Der, QSsl::PrivateKey);
    if (certificate.isNull() || privateKey.isNull()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("The generated device certificate or private key is invalid.");
        return false;
    }
    return true;
}

#if defined(Q_OS_WIN)

QByteArray exportKey(NCRYPT_KEY_HANDLE key, LPCWSTR type, QString *errorMessage)
{
    DWORD size = 0;
    if (NCryptExportKey(key, 0, type, nullptr, nullptr, 0, &size, 0) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Cannot export the generated Windows device key.");
        return {};
    }
    QByteArray result(static_cast<qsizetype>(size), Qt::Uninitialized);
    if (NCryptExportKey(key, 0, type, nullptr,
            reinterpret_cast<PBYTE>(result.data()), size, &size, 0) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Cannot export the generated Windows device key.");
        return {};
    }
    result.resize(static_cast<qsizetype>(size));
    return result;
}

QByteArray blobPart(const QByteArray &blob, qsizetype &offset, qsizetype size)
{
    if (offset < 0 || size < 0 || offset + size > blob.size())
        return {};
    const QByteArray result = blob.mid(offset, size);
    offset += size;
    return result;
}

std::optional<GeneratedCertificate> generateWindows(const Id &deviceId, QString *errorMessage)
{
    NCRYPT_PROV_HANDLE provider = 0;
    NCRYPT_KEY_HANDLE key = 0;
    const auto cleanup = qScopeGuard([&] {
        if (key)
            NCryptDeleteKey(key, 0);
        if (provider)
            NCryptFreeObject(provider);
    });
    if (NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Cannot open Windows CNG key storage.");
        return std::nullopt;
    }
    const std::wstring keyName = (QStringLiteral("ThatDoIt-") + createId()).toStdWString();
    SECURITY_STATUS status = NCryptCreatePersistedKey(
        provider, &key, NCRYPT_RSA_ALGORITHM, keyName.c_str(), 0, 0);
    if (status != ERROR_SUCCESS) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Cannot create a Windows CNG device key (0x%1).")
                .arg(static_cast<quint32>(status), 8, 16, QLatin1Char('0'));
        }
        return std::nullopt;
    }
    const DWORD bits = 2048;
    const DWORD exportPolicy = NCRYPT_ALLOW_EXPORT_FLAG | NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG;
    if (NCryptSetProperty(key, NCRYPT_EXPORT_POLICY_PROPERTY,
            reinterpret_cast<PBYTE>(const_cast<DWORD *>(&exportPolicy)), sizeof(exportPolicy), 0) != ERROR_SUCCESS
        || NCryptSetProperty(key, NCRYPT_LENGTH_PROPERTY, reinterpret_cast<PBYTE>(const_cast<DWORD *>(&bits)),
            sizeof(bits), 0) != ERROR_SUCCESS
        || NCryptFinalizeKey(key, 0) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Cannot generate the Windows RSA device key.");
        return std::nullopt;
    }

    const QByteArray publicBlob = exportKey(key, BCRYPT_RSAPUBLIC_BLOB, errorMessage);
    const QByteArray privateBlob = exportKey(key, BCRYPT_RSAFULLPRIVATE_BLOB, errorMessage);
    if (publicBlob.size() < sizeof(BCRYPT_RSAKEY_BLOB) || privateBlob.size() < sizeof(BCRYPT_RSAKEY_BLOB))
        return std::nullopt;
    const auto *publicHeader = reinterpret_cast<const BCRYPT_RSAKEY_BLOB *>(publicBlob.constData());
    const auto *privateHeader = reinterpret_cast<const BCRYPT_RSAKEY_BLOB *>(privateBlob.constData());
    if (publicHeader->Magic != BCRYPT_RSAPUBLIC_MAGIC || privateHeader->Magic != BCRYPT_RSAFULLPRIVATE_MAGIC
        || publicHeader->BitLength != 2048 || privateHeader->BitLength != 2048) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Windows CNG returned an unexpected RSA key format.");
        return std::nullopt;
    }

    qsizetype publicOffset = sizeof(BCRYPT_RSAKEY_BLOB);
    const QByteArray exponent = blobPart(publicBlob, publicOffset, publicHeader->cbPublicExp);
    const QByteArray modulus = blobPart(publicBlob, publicOffset, publicHeader->cbModulus);
    const QByteArray rsaPublicKey = derSequence({derInteger(modulus), derInteger(exponent)});
    const QByteArray publicKeyInfo = derSequence({
        derSequence({QByteArray::fromHex("06092a864886f70d010101"), der(0x05, {})}),
        der(0x03, QByteArray(1, '\0') + rsaPublicKey),
    });

    qsizetype privateOffset = sizeof(BCRYPT_RSAKEY_BLOB);
    const QByteArray privateExponentBytes = blobPart(privateBlob, privateOffset, privateHeader->cbPublicExp);
    const QByteArray privateModulus = blobPart(privateBlob, privateOffset, privateHeader->cbModulus);
    const QByteArray prime1 = blobPart(privateBlob, privateOffset, privateHeader->cbPrime1);
    const QByteArray prime2 = blobPart(privateBlob, privateOffset, privateHeader->cbPrime2);
    const QByteArray exponent1 = blobPart(privateBlob, privateOffset, privateHeader->cbPrime1);
    const QByteArray exponent2 = blobPart(privateBlob, privateOffset, privateHeader->cbPrime2);
    const QByteArray coefficient = blobPart(privateBlob, privateOffset, privateHeader->cbPrime1);
    const QByteArray privateExponent = blobPart(privateBlob, privateOffset, privateHeader->cbModulus);
    if (privateExponentBytes.isEmpty() || privateModulus.isEmpty() || prime1.isEmpty() || prime2.isEmpty()
        || exponent1.isEmpty() || exponent2.isEmpty() || coefficient.isEmpty() || privateExponent.isEmpty()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Windows CNG returned an incomplete RSA private key.");
        return std::nullopt;
    }
    const QByteArray privateKeyDer = derSequence({
        derInteger(0), derInteger(privateModulus), derInteger(privateExponentBytes), derInteger(privateExponent),
        derInteger(prime1), derInteger(prime2), derInteger(exponent1), derInteger(exponent2), derInteger(coefficient),
    });
    const QByteArray tbs = certificateTbs(deviceId, publicKeyInfo);
    const QByteArray hash = QCryptographicHash::hash(tbs, QCryptographicHash::Sha256);
    BCRYPT_PKCS1_PADDING_INFO padding = {BCRYPT_SHA256_ALGORITHM};
    DWORD signatureSize = 0;
    if (NCryptSignHash(key, &padding, reinterpret_cast<PBYTE>(const_cast<char *>(hash.constData())), hash.size(),
            nullptr, 0, &signatureSize, BCRYPT_PAD_PKCS1) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Cannot sign the Windows device certificate.");
        return std::nullopt;
    }
    QByteArray signature(static_cast<qsizetype>(signatureSize), Qt::Uninitialized);
    if (NCryptSignHash(key, &padding, reinterpret_cast<PBYTE>(const_cast<char *>(hash.constData())), hash.size(),
            reinterpret_cast<PBYTE>(signature.data()), signatureSize, &signatureSize, BCRYPT_PAD_PKCS1) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Cannot sign the Windows device certificate.");
        return std::nullopt;
    }

    GeneratedCertificate result{
        derSequence({tbs, sha256RsaAlgorithm(), der(0x03, QByteArray(1, '\0') + signature)}),
        privateKeyDer,
    };
    if (!validateResult(result, errorMessage))
        return std::nullopt;
    return result;
}

#elif defined(Q_OS_ANDROID)

QByteArray jniBytes(const QJniObject &object)
{
    if (!object.isValid())
        return {};
    const auto array = object.object<jbyteArray>();
    QJniEnvironment environment;
    const jsize size = environment->GetArrayLength(array);
    QByteArray result(size, Qt::Uninitialized);
    environment->GetByteArrayRegion(array, 0, size, reinterpret_cast<jbyte *>(result.data()));
    return result;
}

std::optional<GeneratedCertificate> generateAndroid(const Id &deviceId, QString *errorMessage)
{
    QJniEnvironment environment;
    const QJniObject algorithm = QJniObject::fromString(QStringLiteral("RSA"));
    const QJniObject generator = QJniObject::callStaticObjectMethod(
        "java/security/KeyPairGenerator", "getInstance",
        "(Ljava/lang/String;)Ljava/security/KeyPairGenerator;", algorithm.object<jstring>());
    if (!generator.isValid()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Android RSA KeyPairGenerator is unavailable.");
        return std::nullopt;
    }
    generator.callMethod<void>("initialize", "(I)V", jint(2048));
    const QJniObject pair = generator.callObjectMethod("generateKeyPair", "()Ljava/security/KeyPair;");
    const QJniObject publicKey = pair.callObjectMethod("getPublic", "()Ljava/security/PublicKey;");
    const QJniObject privateKey = pair.callObjectMethod("getPrivate", "()Ljava/security/PrivateKey;");
    const QByteArray publicKeyInfo = jniBytes(publicKey.callObjectMethod("getEncoded", "()[B"));
    const QByteArray privateKeyDer = jniBytes(privateKey.callObjectMethod("getEncoded", "()[B"));
    const QByteArray tbs = certificateTbs(deviceId, publicKeyInfo);

    const QJniObject signatureName = QJniObject::fromString(QStringLiteral("SHA256withRSA"));
    const QJniObject signer = QJniObject::callStaticObjectMethod(
        "java/security/Signature", "getInstance", "(Ljava/lang/String;)Ljava/security/Signature;",
        signatureName.object<jstring>());
    signer.callMethod<void>("initSign", "(Ljava/security/PrivateKey;)V", privateKey.object<jobject>());
    auto *input = environment->NewByteArray(tbs.size());
    environment->SetByteArrayRegion(input, 0, tbs.size(), reinterpret_cast<const jbyte *>(tbs.constData()));
    signer.callMethod<void>("update", "([B)V", input);
    environment->DeleteLocalRef(input);
    const QByteArray signature = jniBytes(signer.callObjectMethod("sign", "()[B"));
    if (environment->ExceptionCheck() || publicKeyInfo.isEmpty() || privateKeyDer.isEmpty() || signature.isEmpty()) {
        environment->ExceptionClear();
        if (errorMessage)
            *errorMessage = QStringLiteral("Cannot generate an Android RSA device certificate.");
        return std::nullopt;
    }
    GeneratedCertificate result{
        derSequence({tbs, sha256RsaAlgorithm(), der(0x03, QByteArray(1, '\0') + signature)}),
        privateKeyDer,
    };
    if (!validateResult(result, errorMessage))
        return std::nullopt;
    return result;
}

#endif

} // namespace

std::optional<GeneratedCertificate> SelfSignedCertificate::generate(const Id &deviceId, QString *errorMessage)
{
    if (!isValidId(deviceId)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("A valid device identifier is required for its certificate.");
        return std::nullopt;
    }
#if defined(Q_OS_WIN)
    return generateWindows(deviceId, errorMessage);
#elif defined(Q_OS_ANDROID)
    return generateAndroid(deviceId, errorMessage);
#else
    Q_UNUSED(deviceId);
    if (errorMessage)
        *errorMessage = QStringLiteral("Device certificate generation is implemented for Windows and Android.");
    return std::nullopt;
#endif
}

} // namespace ThatDoIt
