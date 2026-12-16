#include "storage/AttachmentStore.h"

#include "core/AttachmentPolicy.h"
#include "core/Id.h"
#include "core/Validation.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QMimeType>

namespace ThatDoIt {
namespace {

bool accept(QString *errorMessage)
{
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool reject(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

class TemporaryFileCleanup
{
public:
    explicit TemporaryFileCleanup(QString path)
        : m_path(std::move(path))
    {
    }

    ~TemporaryFileCleanup()
    {
        if (!m_path.isEmpty())
            QFile::remove(m_path);
    }

private:
    QString m_path;
};

bool writeAll(QFile &target, const QByteArray &data)
{
    qint64 offset = 0;
    while (offset < data.size()) {
        const qint64 written = target.write(data.constData() + offset, data.size() - offset);
        if (written <= 0)
            return false;
        offset += written;
    }
    return true;
}

} // namespace

AttachmentStore::AttachmentStore(QString dataDirectory)
    : m_dataDirectory(std::move(dataDirectory))
{
}

bool AttachmentStore::open(QString *errorMessage)
{
    if (m_open)
        return accept(errorMessage);
    if (m_dataDirectory.trimmed().isEmpty())
        return reject(errorMessage, QStringLiteral("The attachment data directory is empty."));

    m_blobDirectory = QDir(m_dataDirectory).filePath(QStringLiteral("blobs"));
    m_temporaryDirectory = QDir(m_dataDirectory).filePath(QStringLiteral("blob-tmp"));
    if (!QDir().mkpath(m_blobDirectory) || !QDir().mkpath(m_temporaryDirectory))
        return reject(errorMessage, QStringLiteral("Cannot create attachment storage in %1.").arg(m_dataDirectory));

    m_open = true;
    return accept(errorMessage);
}

bool AttachmentStore::isOpen() const
{
    return m_open;
}

QString AttachmentStore::blobDirectory() const
{
    return m_blobDirectory;
}

QString AttachmentStore::safeDisplayName(const QString &sourceName)
{
    QString name = QFileInfo(sourceName).fileName();
    const QString forbidden = QStringLiteral("<>:\"/\\|?*");
    for (QChar &character : name) {
        if (!character.isPrint() || forbidden.contains(character))
            character = QLatin1Char('_');
    }
    name = name.trimmed();
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        name.chop(1);
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
        name = QStringLiteral("image");
    if (name.size() > 120) {
        name = name.left(120).trimmed();
        while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
            name.chop(1);
    }
    return name.isEmpty() ? QStringLiteral("image") : name;
}

std::optional<AttachmentMetadata> AttachmentStore::importImage(
    const QUrl &source, QString *errorMessage)
{
    if (!m_open)
        return reject(errorMessage, QStringLiteral("Attachment storage is not open.")), std::nullopt;

    QString sourcePath;
    if (source.isLocalFile()) {
        sourcePath = source.toLocalFile();
    } else if (source.scheme().compare(QStringLiteral("content"), Qt::CaseInsensitive) == 0) {
        // Qt's Android file backend understands content URIs returned by its picker.
        sourcePath = source.toString();
    } else if (source.scheme().isEmpty() && !source.toString().isEmpty()) {
        sourcePath = source.toString();
    } else {
        return reject(errorMessage, QStringLiteral("Choose a local image or an Android content URI.")), std::nullopt;
    }

    QFile sourceFile(sourcePath);
    if (!sourceFile.open(QIODevice::ReadOnly)) {
        return reject(errorMessage, QStringLiteral("Cannot open the selected image: %1").arg(sourceFile.errorString())),
            std::nullopt;
    }
    const qint64 announcedSize = sourceFile.size();
    if (announcedSize > AttachmentPolicy::MaximumImageBytes) {
        return reject(errorMessage, QStringLiteral("The image is too large. The limit is 20 MiB.")), std::nullopt;
    }

    const QString temporaryPath = QDir(m_temporaryDirectory).filePath(createId() + QStringLiteral(".part"));
    QFile temporaryFile(temporaryPath);
    if (!temporaryFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        return reject(errorMessage, QStringLiteral("Cannot create a temporary attachment file: %1")
                .arg(temporaryFile.errorString())), std::nullopt;
    }
    TemporaryFileCleanup cleanup(temporaryPath);

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray detectionBytes;
    qint64 totalSize = 0;
    while (!sourceFile.atEnd()) {
        const QByteArray chunk = sourceFile.read(64 * 1024);
        if (chunk.isEmpty() && sourceFile.error() != QFileDevice::NoError) {
            return reject(errorMessage, QStringLiteral("Cannot read the selected image: %1").arg(sourceFile.errorString())),
                std::nullopt;
        }
        totalSize += chunk.size();
        if (totalSize > AttachmentPolicy::MaximumImageBytes) {
            return reject(errorMessage, QStringLiteral("The image is too large. The limit is 20 MiB.")), std::nullopt;
        }
        if (detectionBytes.size() < 64 * 1024)
            detectionBytes.append(chunk.left(64 * 1024 - detectionBytes.size()));
        hash.addData(chunk);
        if (!writeAll(temporaryFile, chunk)) {
            return reject(errorMessage, QStringLiteral("Cannot copy the selected image: %1").arg(temporaryFile.errorString())),
                std::nullopt;
        }
    }
    if (totalSize == 0)
        return reject(errorMessage, QStringLiteral("The selected image is empty.")), std::nullopt;

    const QString mimeType = QMimeDatabase().mimeTypeForData(detectionBytes).name();
    if (!AttachmentPolicy::supportedImageMimeTypes().contains(mimeType)) {
        return reject(errorMessage,
            QStringLiteral("Unsupported image type '%1'. Supported formats: PNG, JPEG, GIF and WebP.")
                .arg(mimeType)), std::nullopt;
    }
    if (!temporaryFile.flush() || temporaryFile.error() != QFileDevice::NoError) {
        return reject(errorMessage, QStringLiteral("Cannot finish copying the selected image: %1")
                .arg(temporaryFile.errorString())), std::nullopt;
    }
    temporaryFile.close();
    sourceFile.close();

    AttachmentMetadata metadata;
    metadata.sha256 = QString::fromLatin1(hash.result().toHex());
    metadata.size = totalSize;
    metadata.mimeType = mimeType;
    metadata.displayName = safeDisplayName(source.isLocalFile() ? sourceFile.fileName() : source.fileName());
    if (!validate(metadata, errorMessage))
        return std::nullopt;

    const QString finalPath = QDir(m_blobDirectory).filePath(metadata.sha256);
    if (QFileInfo::exists(finalPath)) {
        if (!verifyBlob(metadata.sha256, metadata.size)) {
            return reject(errorMessage, QStringLiteral("An existing blob is damaged: %1").arg(metadata.sha256)),
                std::nullopt;
        }
        return accept(errorMessage), metadata;
    }

    // Source and destination are in the same data volume. rename(2)/MoveFileEx
    // publishes the fully verified file atomically; a stale .part is never a blob.
    if (!QFile::rename(temporaryPath, finalPath)) {
        if (QFileInfo::exists(finalPath) && verifyBlob(metadata.sha256, metadata.size))
            return accept(errorMessage), metadata;
        return reject(errorMessage, QStringLiteral("Cannot publish the verified image blob.")), std::nullopt;
    }
    return accept(errorMessage), metadata;
}

qint64 AttachmentStore::incomingBlobSize(const QString &sha256) const
{
    if (!m_open || !AttachmentPolicy::isValidSha256(sha256))
        return 0;
    const QFileInfo info(QDir(m_temporaryDirectory).filePath(sha256 + QStringLiteral(".part")));
    return info.exists() && info.isFile() ? info.size() : 0;
}

bool AttachmentStore::receiveBlobChunk(
    const QString &sha256, qint64 totalSize, qint64 offset, const QByteArray &data, QString *errorMessage)
{
    if (!m_open)
        return reject(errorMessage, QStringLiteral("Attachment storage is not open."));
    if (!AttachmentPolicy::isValidSha256(sha256))
        return reject(errorMessage, QStringLiteral("Attachment SHA-256 is invalid."));
    if (totalSize <= 0 || totalSize > AttachmentPolicy::MaximumImageBytes)
        return reject(errorMessage, QStringLiteral("Attachment size exceeds the 20 MiB image limit."));
    if (offset < 0 || offset > totalSize || data.size() > 64 * 1024
        || offset + data.size() > totalSize || (data.isEmpty() && offset != totalSize)) {
        return reject(errorMessage, QStringLiteral("Attachment chunk has an invalid offset or size."));
    }

    const QString finalPath = QDir(m_blobDirectory).filePath(sha256);
    if (QFileInfo::exists(finalPath)) {
        return verifyBlob(sha256, totalSize)
            ? accept(errorMessage)
            : reject(errorMessage, QStringLiteral("An existing attachment blob is damaged."));
    }

    const QString temporaryPath = QDir(m_temporaryDirectory).filePath(sha256 + QStringLiteral(".part"));
    if (incomingBlobSize(sha256) != offset) {
        return reject(errorMessage, QStringLiteral("Attachment chunk offset does not match the saved partial file; request the current offset."));
    }

    QFile temporaryFile(temporaryPath);
    if (!temporaryFile.open(QIODevice::WriteOnly | (offset == 0 ? QIODevice::Truncate : QIODevice::Append))) {
        return reject(errorMessage, QStringLiteral("Cannot open the partial attachment for writing."));
    }
    if (!data.isEmpty() && !writeAll(temporaryFile, data)) {
        temporaryFile.close();
        return reject(errorMessage, QStringLiteral("Cannot save an attachment chunk."));
    }
    if (!temporaryFile.flush()) {
        temporaryFile.close();
        return reject(errorMessage, QStringLiteral("Cannot flush an attachment chunk."));
    }
    temporaryFile.close();
    if (offset + data.size() < totalSize)
        return accept(errorMessage);

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QFile completedFile(temporaryPath);
    if (!completedFile.open(QIODevice::ReadOnly))
        return reject(errorMessage, QStringLiteral("Cannot verify the completed attachment."));
    QByteArray detectionBytes;
    while (!completedFile.atEnd()) {
        const QByteArray chunk = completedFile.read(64 * 1024);
        if (chunk.isEmpty() && completedFile.error() != QFileDevice::NoError)
            return reject(errorMessage, QStringLiteral("Cannot read the completed attachment."));
        if (detectionBytes.size() < 64 * 1024)
            detectionBytes.append(chunk.left(64 * 1024 - detectionBytes.size()));
        hash.addData(chunk);
    }
    completedFile.close();
    if (QString::fromLatin1(hash.result().toHex()) != sha256) {
        QFile::remove(temporaryPath);
        return reject(errorMessage, QStringLiteral("Attachment SHA-256 does not match the received content; retry the transfer."));
    }
    const QString mimeType = QMimeDatabase().mimeTypeForData(detectionBytes).name();
    if (!AttachmentPolicy::supportedImageMimeTypes().contains(mimeType)) {
        QFile::remove(temporaryPath);
        return reject(errorMessage, QStringLiteral("The received attachment is not a supported image."));
    }
    if (!QFile::rename(temporaryPath, finalPath))
        return reject(errorMessage, QStringLiteral("Cannot publish the verified attachment blob."));
    return accept(errorMessage);
}

bool AttachmentStore::verifyBlob(const QString &sha256, qint64 expectedSize) const
{
    if (!m_open || !AttachmentPolicy::isValidSha256(sha256))
        return false;
    const QString path = QDir(m_blobDirectory).filePath(sha256);
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || info.size() <= 0
        || info.size() > AttachmentPolicy::MaximumImageBytes
        || (expectedSize >= 0 && info.size() != expectedSize)) {
        return false;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(64 * 1024);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError)
            return false;
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex()) == sha256;
}

bool AttachmentStore::hasBlob(const QString &sha256) const
{
    return verifyBlob(sha256);
}

QString AttachmentStore::blobPath(const QString &sha256) const
{
    if (!verifyBlob(sha256))
        return {};
    return QDir(m_blobDirectory).filePath(sha256);
}

} // namespace ThatDoIt
