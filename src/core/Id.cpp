#include "core/Id.h"

#include <QUuid>

namespace ThatDoIt {

Id createId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool isValidId(const Id &id)
{
    return !id.isEmpty() && id == id.trimmed() && !QUuid::fromString(id).isNull();
}

} // namespace ThatDoIt
