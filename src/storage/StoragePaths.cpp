#include "storage/StoragePaths.h"

#include <QStandardPaths>

namespace ThatDoIt {

IStoragePaths::~IStoragePaths() = default;

QString StandardStoragePaths::dataDirectory() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

} // namespace ThatDoIt
