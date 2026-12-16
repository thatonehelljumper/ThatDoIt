#pragma once

#include "core/AttachmentMetadata.h"
#include "core/Conflict.h"
#include "core/Device.h"
#include "core/Entry.h"
#include "core/Operation.h"
#include "core/Space.h"

namespace ThatDoIt {

// Field-level contracts. Repositories additionally enforce cross-entity rules,
// including the single parent level and atomic completion of an entry group.
[[nodiscard]] bool validate(const Space &space, QString *errorMessage = nullptr);
[[nodiscard]] bool validate(const Entry &entry, QString *errorMessage = nullptr);
[[nodiscard]] bool validate(const AttachmentMetadata &attachment, QString *errorMessage = nullptr);
[[nodiscard]] bool validate(const Operation &operation, QString *errorMessage = nullptr);
[[nodiscard]] bool validate(const Device &device, QString *errorMessage = nullptr);
[[nodiscard]] bool validate(const Conflict &conflict, QString *errorMessage = nullptr);

} // namespace ThatDoIt
