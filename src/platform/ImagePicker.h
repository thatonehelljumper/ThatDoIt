#pragma once

#include <QUrl>

class QWidget;

namespace ThatDoIt {

class ImagePicker
{
public:
    // Uses Qt's platform file-dialog implementation, including Android's native
    // picker where available. Imported content is validated by AttachmentStore.
    [[nodiscard]] static QUrl pickImage(QWidget *parent = nullptr);
};

} // namespace ThatDoIt
