#pragma once

#include <QString>
#include <QStringList>

namespace ThatDoIt::AttachmentPolicy {

// Deliberately small MVP allow-list. Content, not the source extension, decides
// whether an imported file belongs to one of these types.
inline constexpr qint64 MaximumImageBytes = 20LL * 1024LL * 1024LL;

[[nodiscard]] const QStringList &supportedImageMimeTypes();
[[nodiscard]] QString imageFileDialogFilter();
[[nodiscard]] bool isValidSha256(const QString &value);

} // namespace ThatDoIt::AttachmentPolicy
