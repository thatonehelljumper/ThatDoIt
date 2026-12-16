#pragma once

#include "core/AttachmentMetadata.h"

#include <QByteArray>
#include <QUrl>
#include <optional>

namespace ThatDoIt {

// Content-addressed local image storage. Only validated SHA-256 identifiers are
// converted to blob paths; display names and source metadata are never paths.
class AttachmentStore
{
public:
    explicit AttachmentStore(QString dataDirectory);

    bool open(QString *errorMessage = nullptr);
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] QString blobDirectory() const;

    // Copies a local file or Android content URI without modifying the source.
    // The final blob becomes visible only after size, type and SHA-256 checks.
    [[nodiscard]] std::optional<AttachmentMetadata> importImage(
        const QUrl &source, QString *errorMessage = nullptr);

    [[nodiscard]] bool hasBlob(const QString &sha256) const;
    [[nodiscard]] QString blobPath(const QString &sha256) const;

    [[nodiscard]] qint64 incomingBlobSize(const QString &sha256) const;
    bool receiveBlobChunk(
        const QString &sha256, qint64 totalSize, qint64 offset, const QByteArray &data,
        QString *errorMessage = nullptr);

private:
    [[nodiscard]] bool verifyBlob(const QString &sha256, qint64 expectedSize = -1) const;
    [[nodiscard]] static QString safeDisplayName(const QString &sourceName);

    QString m_dataDirectory;
    QString m_blobDirectory;
    QString m_temporaryDirectory;
    bool m_open = false;
};

} // namespace ThatDoIt
