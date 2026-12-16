#include "platform/ImagePicker.h"

#include "core/AttachmentPolicy.h"

#include <QFileDialog>
#include <QObject>

namespace ThatDoIt {

QUrl ImagePicker::pickImage(QWidget *parent)
{
    return QFileDialog::getOpenFileUrl(
        parent,
        QObject::tr("Choose an image"),
        QUrl(),
        AttachmentPolicy::imageFileDialogFilter(),
        nullptr,
        QFileDialog::ReadOnly);
}

} // namespace ThatDoIt
