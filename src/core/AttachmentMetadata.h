#pragma once

#include <QObject>
#include <QString>

namespace ThatDoIt {

struct AttachmentMetadata
{
    Q_GADGET
    Q_PROPERTY(QString sha256 MEMBER sha256)
    Q_PROPERTY(qint64 size MEMBER size)
    Q_PROPERTY(QString mimeType MEMBER mimeType)
    Q_PROPERTY(QString displayName MEMBER displayName)

public:
    // Lowercase hexadecimal SHA-256 of the content; also the blob identifier.
    QString sha256;
    qint64 size = 0;
    QString mimeType;
    // Display-only safe file name, never a path to the original or stored blob.
    QString displayName;
};

} // namespace ThatDoIt
