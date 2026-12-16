#pragma once

#include <QString>

namespace ThatDoIt {

using Id = QString;

[[nodiscard]] Id createId();
[[nodiscard]] bool isValidId(const Id &id);

} // namespace ThatDoIt
