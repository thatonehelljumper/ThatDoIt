#include "core/AttachmentPolicy.h"

namespace ThatDoIt::AttachmentPolicy {

const QStringList &supportedImageMimeTypes()
{
    static const QStringList types = {
        QStringLiteral("image/png"),
        QStringLiteral("image/jpeg"),
        QStringLiteral("image/gif"),
        QStringLiteral("image/webp"),
    };
    return types;
}

QString imageFileDialogFilter()
{
    return QStringLiteral("Images (*.png *.jpg *.jpeg *.gif *.webp)");
}

bool isValidSha256(const QString &value)
{
    if (value.size() != 64)
        return false;
    const QString hexDigits = QStringLiteral("0123456789abcdef");
    for (const QChar character : value) {
        if (!hexDigits.contains(character))
            return false;
    }
    return true;
}

} // namespace ThatDoIt::AttachmentPolicy
